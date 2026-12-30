#include <RE/Fallout.h>

#include "fusionframework/scenery/Combiner.h"

#include "CombinerInternal.h"
#include "../GameIDs.h"
#include "GroupKey.h"
#include "MergeBuckets.h"
#include "fusionframework/PlayerUpdate.h"
#include "fusionframework/scenery/GeometryReadback.h"
#include "fusionframework/scenery/VertexMerge.h"

#include <spdlog/spdlog.h>

#include <RE/L/LOADED_CELL_DATA.h>

#include "RE/B/BSFadeNode.h"
#include "RE/B/BGSKeyword.h"
#include "RE/B/BSLightingShaderProperty.h"
#include "RE/B/BSMeshLODTriShape.h"
#include "RE/B/BSShaderMaterial.h"
#include "RE/B/BSShaderResourceManager.h"
#include "RE/B/BSTriShape.h"
#include "RE/B/BSVisit.h"
#include "RE/N/NiAlphaProperty.h"
#include "RE/N/NiCloningProcess.h"
#include "RE/N/NiUpdateData.h"
#include "RE/P/PlayerCharacter.h"
#include "RE/T/TESCellAttachDetachEvent.h"
#include "RE/E/ExtraLinkedRef.h"
#include "RE/G/GridCellArray.h"
#include "RE/T/TES.h"
#include "RE/T/TESCellFullyLoadedEvent.h"
#include "RE/T/TESObjectCELL.h"
#include "RE/T/TESObjectREFR.h"
#include "RE/W/Workshop.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fusionframework::scenery::combiner
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		// A cell whose group was reverted is snapshotted again only after this many frames, so a cell
		// that is unloading (every reference detaching) is gone before anything is rebuilt for it.
		constexpr std::uint32_t kResnapshotDelayFrames = 30;
		constexpr std::uint32_t kModelDelayFrames = 120;
		// References per snapshot step between budget checks.
		constexpr std::uint32_t kSnapshotBatch = 16;
		constexpr std::uint32_t kNonOccluderFormFlag = 0x10;
		constexpr std::uint32_t kPersistentFormFlag = 0x400;
		constexpr std::uint32_t kMarkerBaseFormFlag = 0x0080'0000;
		// The native maker's rules (previs group.rs): these leave a model loose, or a subtree out.
		constexpr std::array<std::string_view, 3> kUnsupportedNodeTypes{ "Particle", "Switch", "Billboard" };
		constexpr std::array<std::string_view, 4> kMarkerNameParts{ "EditorMarker", "LRTMarker", "AnimInteractionMarker",
			"FurnitureMarker" };

		struct SourceShape
		{
			RE::NiPointer<RE::BSTriShape> shape;
			std::uint64_t bucketKey = 0;
			std::uint64_t vertexDesc = 0;
			std::uint64_t combinedDesc = 0;
			std::uint32_t vertexCount = 0;
			std::uint32_t indexCount = 0;
			DetailTriangles triangles{};
			bool detailed = false;  // a BSMeshLODTriShape
			bool solid = false;     // no holes cut by its texture
			// The engine's GPU buffers, and the readback slots their bytes land in.
			RE::BSGraphics::VertexBuffer* gpuVertices = nullptr;
			RE::BSGraphics::IndexBuffer* gpuIndices = nullptr;
			std::uint32_t vertexSlot = 0;
			std::uint32_t indexSlot = 0;
			// Set from the readback, for the workers.
			const std::uint8_t* vertices = nullptr;
			const std::uint16_t* indices = nullptr;
			Affine toGroup;
			// Copied on the main thread with the readback, so the worker's bound check reads no engine object.
			// The name holds its own reference to the string pool entry.
			RE::NiBound modelBound{};
			RE::BSFixedString name;
			std::uint32_t gpuDataOffset = 0;
			std::uint32_t gpuDataSize = 0;
			bool gpuHeapAllocated = false;
			// Where the worker put this source: index into Group::built and its first vertex there.
			std::uint32_t builtShape = UINT32_MAX;
			std::uint32_t builtBase = 0;
			std::uint32_t refId = 0;
			// Its read-back vertices do not fit the engine's own bound for it: it stays loose.
			bool excluded = false;
		};

		struct Member
		{
			RE::NiPointer<RE::TESObjectREFR> ref;
			RE::NiPointer<RE::NiAVObject> root;
			RE::NiTransform placement;
		};

		struct BuiltShape
		{
			// The engine's resource creator copies out of these later, on its own thread, and the
			// buffers keep pointing at them: they live as long as the group.
			std::vector<std::uint8_t> vertices;
			std::vector<std::uint16_t> indices;
			std::uint64_t desc = 0;
			std::uint32_t vertexCount = 0;
			std::uint32_t triangleCount = 0;
			std::uint32_t representative = 0;
			DetailTriangles triangles{};
			bool detailed = false;
			RE::NiBound bound{};
			void* rendererData = nullptr;
		};

		struct Group
		{
			std::uint32_t settlementEpoch = 0;
			RE::TESObjectCELL* cell = nullptr;  // The engine deletes it without a word: only Loaded() may look at it.
			std::uint32_t cellId = 0;
			RE::NiPointer<RE::NiNode> parent;
			Affine origin;  // the group node's local transform in its parent
			Affine world;   // where the group node will stand, read with the readback
			std::shared_ptr<const void> digest;
			std::vector<Member> members;
			std::vector<SourceShape> sources;
			std::vector<BuiltShape> built;
			RE::NiPointer<RE::BSFadeNode> node;
			std::uint32_t shapeCount = 0;
			std::vector<RE::NiPointer<RE::BSGeometry>> hidden;
			std::vector<Member> rested;  // hidden as a whole, see RestOriginals
			readback::BatchPtr batch;
			bool failed = false;
			const char* failure = nullptr;

			~Group()
			{
				auto* resources = RE::BSShaderResourceManager::GetSingleton();
				for (auto& shape : built) {
					if (shape.rendererData && resources) {
						resources->DecRefTriShape(shape.rendererData);
					}
				}
			}
		};

		using GroupPtr = std::shared_ptr<Group>;

		struct PendingCell
		{
			RE::TESObjectCELL* cell = nullptr;
			std::uint32_t notBefore = 0;
		};

		// Snapshot in progress: one cell at a time, resumable across frames.
		struct Snapshot
		{
			RE::TESObjectCELL* cell = nullptr;
			std::uint32_t cellId = 0;
			std::vector<RE::NiPointer<RE::TESObjectREFR>> refs;
			std::size_t next = 0;
			std::optional<ExteriorSpace> exterior;
			std::uint32_t settlementEpoch = 0;
			std::map<std::tuple<RE::NiNode*, std::uint32_t, bool>, GroupPtr> groups;
			// Why references and shapes stayed loose, for the per-cell log line.
			std::uint32_t refsNo3D = 0;
			std::uint32_t refsModelRejected = 0;
			std::uint32_t refsNoShapes = 0;
			std::uint32_t shapesAccepted = 0;
			std::uint32_t shapesNotTriShape = 0;
			std::uint32_t shapesAnimatedOrCollision = 0;
			std::uint32_t shapesNoCpuData = 0;
			std::uint32_t shapesVertexFormat = 0;
			std::uint32_t shapesProperties = 0;
		};

		// ------------------------------------------------------------------ shared state

		std::atomic<bool> g_enabled{ false };
		std::atomic<std::uint32_t> g_frame{ 0 };

		std::mutex g_queueLock;
		std::condition_variable g_queueSignal;
		std::deque<GroupPtr> g_work;
		std::deque<GroupPtr> g_ready;
		std::atomic<std::uint32_t> g_inFlight{ 0 };
		bool g_stopWorkers = false;
		auto& g_workers = *new std::vector<std::thread>;

		Host g_host;
		std::map<std::string, Wish, std::less<>> g_wishes;
		// Everything any mod wants.
		Wish g_wish;
		Listener g_listener = nullptr;
		std::atomic<Digest> g_digest{ nullptr };
		bool g_dataReady = false;
		bool g_editing = false;

		bool Staying(RE::TESObjectCELL& a_cell) { return !g_host.staying || g_host.staying(a_cell); }

		// Main thread only. A Workshop edit invalidates earlier work still in the readback/merge queues.
		bool g_settlements = false;
		std::uint32_t g_settlementEpoch = 0;
		std::deque<PendingCell> g_pendingCells;
		std::unordered_set<RE::TESObjectCELL*> g_pendingSet;
		Snapshot g_snapshot;
		std::unordered_map<RE::TESObjectREFR*, GroupPtr> g_refGroups;
		std::unordered_map<Group*, GroupPtr> g_published;
		std::deque<std::weak_ptr<Group>> g_checkGroups;
		std::unordered_map<RE::TESObjectCELL*, std::uint32_t> g_cellGroups;
		// Members that detached, were scrapped or moved; reverted at the next tick, outside the engine's
		// own detach call.
		std::vector<RE::TESObjectREFR*> g_pendingReverts;

		// Event sinks can run on the cell loader's thread; they only post here, Tick drains it.
		std::mutex g_inboxLock;
		std::vector<RE::TESObjectCELL*> g_inboxCells;
		std::vector<RE::TESObjectREFR*> g_inboxRefs;
		std::atomic<bool> g_anyPublished{ false };

		constexpr std::uint32_t kMaxCellRetries = 3;
		constexpr std::uint32_t kMaxFailureLogs = 200;
		std::unordered_map<RE::TESObjectCELL*, std::uint32_t> g_cellRetries;
		std::unordered_map<std::uint32_t, std::uint32_t> g_cellPublished;
		std::uint32_t g_failureLogs = 0;
		constexpr std::uint32_t kMaxBoundRejectLogs = 80;
		// Counted by the workers' bound check; a group DropPendingWork discards before a worker takes it
		// is neither checked nor counted.
		std::atomic<std::uint32_t> g_boundRejectLogs{ 0 };
		std::atomic<std::uint32_t> g_boundRejects{ 0 };
		constexpr std::uint32_t kMaxPlacementLogs = 60;
		std::uint32_t g_placementLogs = 0;

		std::atomic<std::uint32_t> g_cacheHits{ 0 }, g_builds{ 0 };
		std::atomic<std::uint32_t> g_statGroups{ 0 };
		std::atomic<std::uint32_t> g_statSources{ 0 };
		std::atomic<std::uint32_t> g_statCombined{ 0 };
		std::atomic<std::uint32_t> g_statCells{ 0 };
		std::atomic<std::uint32_t> g_statRested{ 0 };
		std::atomic<std::uint64_t> g_statReverted{ 0 };
		std::atomic<std::uint64_t> g_statSkipped{ 0 };

		// ------------------------------------------------------------------ helpers

		// The engine applies NiMatrix3 transposed against CommonLib's operator*: a capture of the same
		// reference shows world = transpose(entry) * local in its per-object constants. Taking entry as is
		// turned every 90-degree reference the wrong way (identity and 180-degree turns hid it).
		Affine ToAffine(const RE::NiTransform& a_transform) noexcept
		{
			Affine result;
			for (int row = 0; row < 3; ++row) {
				for (int column = 0; column < 3; ++column) {
					result.rotation[row][column] = a_transform.rotate.entry[column][row];
				}
			}
			result.translation = { a_transform.translate.x, a_transform.translate.y, a_transform.translate.z };
			result.scale = a_transform.scale;
			return result;
		}

		std::uint64_t Mix(std::uint64_t a_hash, std::uint64_t a_value) noexcept
		{
			for (int byte = 0; byte < 8; ++byte) {
				a_hash ^= (a_value >> (byte * 8)) & 0xFF;
				a_hash *= 0x100000001B3ull;
			}
			return a_hash;
		}

		std::uint64_t Checksum(const void* a_data, std::size_t a_bytes) noexcept
		{
			return std::hash<std::string_view>{}({ static_cast<const char*>(a_data), a_bytes });
		}

		bool IsPlainTriShape(RE::BSGeometry* a_geometry)
		{
			static REL::Relocation<const RE::NiRTTI*> triShapeRtti{ RE::BSTriShape::Ni_RTTI };
			return a_geometry->GetRTTI() == triShapeRtti.get();
		}

		bool IsDetailedTriShape(RE::BSGeometry* a_geometry)
		{
			const auto* rtti = a_geometry->GetRTTI();
			return rtti && rtti->GetName() && std::string_view{ rtti->GetName() } == "BSMeshLODTriShape";
		}

		// The Creation Kit combines references that only name the building standing in for them far away: nothing asks
		// for that link while they are loaded.
		bool OnlyDistantLinks(const RE::ExtraDataList& a_extra)
		{
			const auto* links = a_extra.GetByType<RE::ExtraLinkedRef>();
			return !links || std::ranges::all_of(links->linkedRefs, [](const auto& link) {
				// The game shares strings without regard to case, so the letters are those of whoever used the name first.
				return link.keyword && _stricmp(link.keyword->formEditorID.c_str(), "MultirefLOD") == 0;
			});
		}

		// What a player placed. The scenery of the generated country is created as well, but no save holds it.
		bool Built(const RE::TESObjectREFR& a_ref)
		{
			constexpr std::uint32_t unsaved = 0x4000;
			return a_ref.IsCreated() && (a_ref.GetFormFlags() & unsaved) == 0;
		}

		// Placed as scenery too, and a static in all but name when its model declares no moving part.
		bool StillScenery(RE::ENUM_FORM_ID a_type, RE::TESObjectREFR& a_ref)
		{
			using F = RE::ENUM_FORM_ID;
			constexpr std::array types{ F::kACTI, F::kTACT, F::kFURN, F::kTERM, F::kCONT, F::kDOOR, F::kMSTT };
			auto* root = std::ranges::contains(types, a_type) ? a_ref.Get3D() : nullptr;
			if (!root) {
				return false;
			}
			static const RE::BSFixedString behaviorGraph{ "BGED" };
			constexpr std::uint32_t moving = 0x1 | 0x4 | 0x40 | 0x1000;  // animated, ragdoll, dynamic, breakable
			const auto* flags = RE::BSXFlags::Find(root);
			return !root->GetExtraData(behaviorGraph) && (!flags || (static_cast<std::uint32_t>(flags->GetFlags().underlying()) & moving) == 0);
		}

		bool IsCandidateReference(RE::TESObjectREFR* a_ref, bool repair)
		{
			if (!a_ref || (Built(*a_ref) ? !g_settlements : !repair) || a_ref->IsDeleted() || a_ref->IsDisabled()) {
				return false;
			}
			const bool built = Built(*a_ref);
			if (!built && (a_ref->GetFormFlags() & kPersistentFormFlag) != 0) {
				return false;
			}
			auto* base = a_ref->GetObjectReference();
			if (!base) {
				return false;
			}
			const auto type = base->GetFormType();
			if (type != RE::ENUM_FORM_ID::kSTAT && type != RE::ENUM_FORM_ID::kSCOL && (!g_wish.more || !StillScenery(type, *a_ref))) {
				return false;
			}
			if ((base->GetFormFlags() & kMarkerBaseFormFlag) != 0) {
				return false;
			}
			if (built && (type != RE::ENUM_FORM_ID::kSTAT || !a_ref->extraList || !RE::Workshop::IsWorkshopItem(*a_ref))) {
				return false;
			}
			if (const auto& extra = a_ref->extraList) {
				using T = RE::EXTRA_DATA_TYPE;
				if (!built && (g_wish.more ? !OnlyDistantLinks(*extra) : extra->HasType(T::kLinkedRef))) return false;
				for (const auto blocking : { T::kEnableStateParent, T::kEnableStateChildren,
						 T::kLinkedRefChildren, T::kActivateRef, T::kAttachRef, T::kEmittanceSource, T::kLocationRefType,
						 T::kPrimitive }) {
					if (extra->HasType(blocking)) {
						return false;
					}
				}
			}
			return true;
		}

		// The shape's merge key, or nothing when the shape stays loose.
		std::optional<SourceShape> InspectShape(RE::BSGeometry* a_geometry)
		{
			const bool detailed = g_wish.more && a_geometry && IsDetailedTriShape(a_geometry);
			if (!a_geometry || a_geometry->GetAppCulled() || (!detailed && !IsPlainTriShape(a_geometry))) {
				++g_snapshot.shapesNotTriShape;
				return std::nullopt;
			}
			if (a_geometry->skinInstance || a_geometry->controllers || a_geometry->collisionObject) {
				++g_snapshot.shapesAnimatedOrCollision;
				return std::nullopt;
			}
			auto* triShape = static_cast<RE::BSTriShape*>(a_geometry);
			DetailTriangles triangles{ triShape->numTriangles, 0, 0 };
			if (detailed) {
				std::ranges::copy(static_cast<RE::BSMeshLODTriShape*>(triShape)->lodTriangleCounts, triangles.begin());
				if (!CoversShape(triangles, triShape->numTriangles) || a_geometry->GetCustomIndexBuffer()) {
					++g_snapshot.shapesNoCpuData;
					return std::nullopt;
				}
			}
			auto* rendererData = static_cast<RE::BSGraphics::TriShape*>(a_geometry->rendererData);
			if (!rendererData || !rendererData->vertexBuffer || !rendererData->indexBuffer) {
				++g_snapshot.shapesNoCpuData;
				return std::nullopt;
			}
			const std::uint64_t desc = rendererData->vertexDesc.desc;
			const auto combined = CombinedVertexDesc(desc);
			const std::uint32_t stride = vertex::Stride(desc);
			const std::uint32_t vertexCount = triShape->numVertices;
			const std::uint32_t indexCount = triShape->numTriangles * 3;
			auto* vertexBuffer = rendererData->vertexBuffer;
			auto* indexBuffer = rendererData->indexBuffer;
			if (!combined || stride == 0) {
				++g_snapshot.shapesVertexFormat;
				return std::nullopt;
			}
			// A buffer whose positions the creator split into a stream of their own holds less than
			// vertexCount * stride and is not an interleaved layout we can read.
			if (vertexCount == 0 || indexCount == 0 || !vertexBuffer->buffer || !indexBuffer->buffer ||
				vertexBuffer->pendingCopy || indexBuffer->pendingCopy || vertexBuffer->dataSize < vertexCount * stride ||
				indexBuffer->dataSize < indexCount * sizeof(std::uint16_t)) {
				++g_snapshot.shapesNoCpuData;
				return std::nullopt;
			}

			RE::BSLightingShaderProperty* shader = nullptr;
			RE::NiAlphaProperty* alpha = nullptr;
			for (const auto& property : a_geometry->properties) {
				if (!property) {
					continue;
				}
				if (auto* lighting = netimmerse_cast<RE::BSLightingShaderProperty*>(property.get())) {
					shader = lighting;
				} else if (auto* alphaProperty = netimmerse_cast<RE::NiAlphaProperty*>(property.get())) {
					alpha = alphaProperty;
				} else {
					++g_snapshot.shapesProperties;
					return std::nullopt;
				}
			}
			using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
			if (!shader || !shader->material || shader->controllers || shader->alpha < 1.f || (alpha && alpha->GetAlphaBlending()) ||
				shader->flags.any(Flag::kSkinned, Flag::kTreeAnim, Flag::kRefraction, Flag::kTempRefraction) ||
				(!g_wish.decals && shader->flags.any(Flag::kDecal, Flag::kDynamicDecal))) {
				++g_snapshot.shapesProperties;
				return std::nullopt;
			}
			++g_snapshot.shapesAccepted;

			SourceShape source;
			source.shape.reset(triShape);
			source.vertexDesc = desc;
			source.combinedDesc = *combined;
			source.vertexCount = vertexCount;
			source.indexCount = indexCount;
			source.triangles = triangles;
			source.detailed = detailed;
			source.solid = !alpha || !alpha->GetAlphaTesting();
			source.gpuVertices = vertexBuffer;
			source.gpuIndices = indexBuffer;

			std::uint64_t key = 0xCBF29CE484222325ull;
			// The merged vertices share one layout, whatever the precision of their source.
			key = Mix(key, g_wish.more ? *combined : desc);
			// With true, the colour row of a palette would not count, and houses of two paints would merge into one.
			key = Mix(key, shader->material->ComputeCRC32(0, false));
			key = Mix(key, shader->flags.underlying());
			key = Mix(key, reinterpret_cast<std::uintptr_t>(shader->GetRTTI()));
			key = Mix(key, alpha ? (static_cast<std::uint64_t>(alpha->flags.flags) << 8 |
										 static_cast<std::uint8_t>(alpha->alphaTestRef)) :
								   0xFFFF'FFFFull);
			key = Mix(key, a_geometry->ShadowCaster() ? 1 : 0);
			source.bucketKey = key;
			return source;
		}

		// False leaves the whole model loose.
		bool CollectShapes(RE::NiAVObject* a_object, std::vector<SourceShape>& a_out)
		{
			const auto* rtti = a_object->GetRTTI();
			const std::string_view type = rtti && rtti->GetName() ? rtti->GetName() : "";
			for (const auto part : kUnsupportedNodeTypes) {
				if (type.find(part) != std::string_view::npos) {
					return false;
				}
			}
			if (a_object->controllers) {
				return false;
			}
			const std::string_view name = a_object->name.c_str();
			for (const auto part : kMarkerNameParts) {
				if (name.find(part) != std::string_view::npos) {
					return true;
				}
			}
			if (a_object->GetAppCulled()) {
				return true;
			}
			if (auto* geometry = a_object->IsGeometry()) {
				for (const auto& property : geometry->properties) {
					if (property && property->controllers) {
						return false;
					}
				}
				if (auto source = InspectShape(geometry)) {
					a_out.push_back(std::move(*source));
				}
				return true;
			}
			if (auto* node = a_object->IsNode()) {
				for (const auto& child : node->children) {
					if (child && !CollectShapes(child.get(), a_out)) {
						return false;
					}
				}
			}
			return true;
		}

		// Under a reference's root, without its markers.
		std::uint32_t CountMeshes(RE::NiAVObject& a_object, bool a_hiddenToo)
		{
			if (!a_hiddenToo && a_object.GetAppCulled()) {
				return 0;
			}
			const std::string_view name = a_object.name.c_str();
			if (std::ranges::any_of(kMarkerNameParts, [&](auto part) { return name.contains(part); })) {
				return 0;
			}
			if (a_object.IsGeometry()) {
				return 1;
			}
			std::uint32_t count = 0;
			if (auto* node = a_object.IsNode()) {
				for (const auto& child : node->children) {
					if (child) {
						count += CountMeshes(*child, a_hiddenToo);
					}
				}
			}
			return count;
		}

		// Lights and effects that the engine hangs under a model stay loose when its meshes are merged, and hiding the root
		// would switch them off.
		bool HoldsEffects(RE::NiAVObject& a_object)
		{
			if (a_object.IsGeometry()) {
				return false;
			}
			auto* node = a_object.IsNode();
			const auto* rtti = a_object.GetRTTI();
			if (!node || (rtti && rtti->GetName() && std::string_view{ rtti->GetName() } == "BSValueNode")) {
				return true;
			}
			return std::ranges::any_of(node->children, [](const auto& child) { return child && HoldsEffects(*child); });
		}

		RE::BSFadeNode* CreateFadeNode()
		{
			using ctor_t = RE::BSFadeNode*(RE::BSFadeNode*);
			static REL::Relocation<ctor_t> ctor{ fusionframework::ids::MergedScenery::FadeNodeCtor };
			void* memory = RE::BSFadeNode::operator new(sizeof(RE::BSFadeNode));
			return ctor(static_cast<RE::BSFadeNode*>(memory));
		}

		RE::NiPointer<RE::BSTriShape> CloneShell(RE::BSTriShape& a_source)
		{
			RE::NiCloningProcess process{};
			process.scale = { 1.0f, 1.0f, 1.0f };
			RE::NiPointer<RE::BSTriShape> clone{ static_cast<RE::BSTriShape*>(a_source.CreateClone(process)) };
			if (!clone) {
				return nullptr;
			}
			a_source.ProcessClone(process);
			// A shared shader property would tie the merged shape's fade and light state to one source.
			for (std::size_t index = 0; index < std::size(a_source.properties); ++index) {
				auto* sourceProperty = a_source.properties[index].get();
				if (sourceProperty && netimmerse_cast<RE::BSShaderProperty*>(sourceProperty) &&
					clone->properties[index].get() == sourceProperty) {
					return nullptr;
				}
			}
			if (clone->rendererData) {
				if (auto* resources = RE::BSShaderResourceManager::GetSingleton()) {
					resources->DecRefTriShape(clone->rendererData);
				}
				clone->rendererData = nullptr;
			}
			clone->collisionObject.reset();
			clone->local.rotate.MakeIdentity();
			clone->local.translate = {};
			clone->local.scale = 1.0f;
			clone->SetAppCulled(false);
			return clone;
		}

		std::uint32_t CurrentFrame() noexcept
		{
			return g_frame.load(std::memory_order_relaxed);
		}

		// ------------------------------------------------------------------ workers

		// The engine computed the shape's model bound from its real vertices; read-back bytes that fall
		// outside it are not this shape's vertices, whatever the reason, and must not be merged.
		void CheckAgainstModelBound(SourceShape& a_source)
		{
			const auto& bound = a_source.modelBound;
			const std::uint32_t stride = vertex::Stride(a_source.vertexDesc);
			float excess = 0.0f;
			for (std::uint32_t index = 0; index < a_source.vertexCount; ++index) {
				const auto local = ReadPosition(a_source.vertices + static_cast<std::size_t>(index) * stride, a_source.vertexDesc);
				const float dx = local[0] - bound.center.x;
				const float dy = local[1] - bound.center.y;
				const float dz = local[2] - bound.center.z;
				excess = std::max(excess, std::sqrt(dx * dx + dy * dy + dz * dz) - bound.fRadius);
			}
			if (excess <= std::max(1.0f, bound.fRadius * 0.01f)) {
				return;
			}
			a_source.excluded = true;
			g_boundRejects.fetch_add(1, std::memory_order_relaxed);
			if (g_boundRejectLogs.load(std::memory_order_relaxed) < kMaxBoundRejectLogs &&
				g_boundRejectLogs.fetch_add(1, std::memory_order_relaxed) < kMaxBoundRejectLogs) {
				spdlog::warn(
					"[Precombines] ref {:08X} shape '{}': read-back vertices leave its model bound by {:.1f} (radius {:.1f}, "
					"{} verts, desc {:016X}, vb offset {} size {} heap {}): left loose",
					a_source.refId, a_source.name.c_str(), excess, bound.fRadius, a_source.vertexCount,
					a_source.vertexDesc, a_source.gpuDataOffset, a_source.gpuDataSize, a_source.gpuHeapAllocated);
			}
		}

		void BuildGroup(Group& a_group)
		{
			std::vector<BucketRow> rows;
			rows.reserve(a_group.sources.size());
			for (auto& source : a_group.sources) {
				CheckAgainstModelBound(source);
				rows.push_back({ source.bucketKey, source.excluded ? 0u : source.vertexCount, 1 });
			}
			auto* resources = RE::BSShaderResourceManager::GetSingleton();
			if (!resources) {
				a_group.failed = true;
				a_group.failure = "no shader resource manager";
				return;
			}
			auto buckets = PlanBuckets(rows);
			std::uint64_t key = 0x46574702;  // FWG 2 stores the vertex sphere instead of the box diagonal.
			std::size_t bytes = 0;
			for (const auto& bucket : buckets) {
				if (bucket.slices.size() < 2) continue;
				key = Mix(key, bucket.slices.size());
				bytes += sizeof(RE::NiBound);
				for (const auto& slice : bucket.slices) {
					const auto& src = a_group.sources[slice.row];
					key = Mix(Mix(key, src.vertexDesc), src.combinedDesc);
					key = Mix(Mix(key, src.vertexCount), src.indexCount);
					if (src.detailed) key = Mix(Mix(key, src.triangles[0]), src.triangles[1]);
					if (g_host.read) {
						key = Mix(key, Checksum(&src.toGroup, sizeof(Affine)));
						key = Mix(key, Checksum(src.vertices, std::size_t(src.vertexCount) * vertex::Stride(src.vertexDesc)));
						key = Mix(key, Checksum(src.indices, std::size_t(src.indexCount) * 2));
					}
					bytes += std::size_t(src.vertexCount) * vertex::Stride(src.combinedDesc) + std::size_t(src.indexCount) * 2;
				}
			}
			if (!bytes) return;
			const auto file = std::format("{:016X}.fwg", key);
			std::vector<std::uint8_t> blob(g_host.read ? bytes : 0);
			const bool cached = g_host.read && g_host.read(file.c_str(), blob.data(), blob.size());
			std::size_t offset = 0;
			const auto transfer = [&](void* data, std::size_t length) {
				if (blob.empty()) return;
				if (cached) std::memcpy(data, blob.data() + offset, length);
				else std::memcpy(blob.data() + offset, data, length);
				offset += length;
			};
			for (const auto& bucket : buckets) {
				if (bucket.slices.size() < 2) {
					continue;
				}
				const auto& first = a_group.sources[bucket.slices.front().row];
				BuiltShape shape;
				shape.desc = first.combinedDesc;
				shape.representative = bucket.slices.front().row;
				for (const auto& slice : bucket.slices) {
					if (a_group.sources[slice.row].detailed) {
						shape.representative = slice.row;
						shape.detailed = true;
						break;
					}
				}
				const std::uint32_t stride = vertex::Stride(shape.desc);
				shape.vertices.resize(static_cast<std::size_t>(bucket.vertexCount) * stride);
				Aabb bounds;
				std::uint32_t base = 0;
				std::size_t indices = 0;
				std::vector<IndexSource> ranges;
				for (const auto& slice : bucket.slices) {
					auto& source = a_group.sources[slice.row];
					source.builtShape = static_cast<std::uint32_t>(a_group.built.size());
					source.builtBase = base;
					indices += source.indexCount;
					for (std::size_t range = 0; range < shape.triangles.size(); ++range) {
						shape.triangles[range] += source.triangles[range];
					}
					if (cached) {
						base += source.vertexCount;
						continue;
					}
					TransformVertices(source.vertices, source.vertexDesc, source.vertexCount, source.toGroup,
						shape.vertices.data() + static_cast<std::size_t>(base) * stride, shape.desc, bounds);
					ranges.push_back({ source.indices, source.triangles, source.vertexCount, base });
					base += source.vertexCount;
				}
				shape.vertexCount = base;
				shape.triangleCount = static_cast<std::uint32_t>(indices / 3);
				if (cached) {
					shape.indices.resize(indices);
				} else {
					auto merged = MergeIndices(ranges);
					if (!merged) {
						a_group.failed = true;
						a_group.failure = "a source index points past its vertices";
						return;
					}
					shape.indices = std::move(*merged);
					const RE::NiPoint3 center{ (bounds.min[0] + bounds.max[0]) * 0.5f, (bounds.min[1] + bounds.max[1]) * 0.5f,
						(bounds.min[2] + bounds.max[2]) * 0.5f };
					shape.bound.center = center;
					shape.bound.fRadius = VertexRadius(shape.vertices.data(), stride, base, {center.x, center.y, center.z});
				}
				transfer(&shape.bound, sizeof(shape.bound));
				transfer(shape.vertices.data(), shape.vertices.size());
				transfer(shape.indices.data(), indices * 2);
				if (cached && (!std::isfinite(shape.bound.fRadius) || shape.bound.fRadius <= 0 ||
					std::ranges::any_of(shape.indices, [base](auto i) { return i >= base; }))) {
					a_group.failed = true;
					a_group.failure = "invalid cached geometry";
					return;
				}

				std::uint32_t dataSize = static_cast<std::uint32_t>(shape.vertices.size());
				void* vertexBuffer = resources->CreateVertexBuffer(&dataSize, shape.vertices.data(), stride, shape.desc);
				if (!vertexBuffer) {
					a_group.failed = true;
					a_group.failure = "CreateVertexBuffer returned null";
					return;
				}
				if (dataSize != 0) {
					// The creator split the positions into a stream of their own: not a layout we draw.
					resources->DecRefVertexBuffer(vertexBuffer);
					a_group.failed = true;
					a_group.failure = "vertex buffer split into a position stream";
					return;
				}
				shape.rendererData = resources->CreateTriShapeRendererData(vertexBuffer, shape.desc, shape.indices.data(),
					static_cast<std::uint32_t>(shape.indices.size()));
				resources->DecRefVertexBuffer(vertexBuffer);
				if (!shape.rendererData) {
					a_group.failed = true;
					a_group.failure = "CreateTriShapeRendererData returned null";
					return;
				}
				a_group.built.push_back(std::move(shape));
			}
			if (cached) ++g_cacheHits;
			else {
				++g_builds;
				if (g_host.write && !blob.empty()) g_host.write(file.c_str(), blob.data(), blob.size());
			}
		}

		void DigestGroup(Group& a_group)
		{
			const auto digest = g_digest.load(std::memory_order_acquire);
			if (!digest || a_group.failed) {
				return;
			}
			std::vector<std::vector<std::array<float, 3>>> points;
			std::vector<Solid> solids;
			points.reserve(a_group.built.size());
			for (const auto& shape : a_group.built) {
				if (!a_group.sources[shape.representative].solid) {
					continue;
				}
				auto& moved = points.emplace_back(shape.vertexCount);
				const std::size_t stride = vertex::Stride(shape.desc);
				for (std::uint32_t index = 0; index < shape.vertexCount; ++index) {
					moved[index] = Apply(a_group.world, ReadPosition(shape.vertices.data() + index * stride, shape.desc));
				}
				std::span<const std::uint16_t> indices(shape.indices);
				if (shape.detailed) {
					indices = indices.first(std::min<std::size_t>(indices.size(), std::size_t(shape.triangles[0]) * 3));
				}
				solids.push_back({ moved, indices });
			}
			if (!solids.empty()) {
				a_group.digest = digest(solids);
			}
		}

		// The digest was made for a_group.world; a group that lands elsewhere must not keep it.
		bool LandedWhereDigested(const Group& a_group, const RE::NiAVObject& a_node)
		{
			const auto landed = ToAffine(a_node.world);
			for (std::size_t row = 0; row < 3; ++row) {
				if (std::abs(landed.translation[row] - a_group.world.translation[row]) > 1.f) return false;
				for (std::size_t column = 0; column < 3; ++column) {
					if (std::abs(landed.rotation[row][column] - a_group.world.rotation[row][column]) > 1e-4f) return false;
				}
			}
			return std::abs(landed.scale - a_group.world.scale) <= 1e-4f;
		}

		void WorkerLoop()
		{
			for (;;) {
				GroupPtr group;
				{
					std::unique_lock lock(g_queueLock);
					g_queueSignal.wait(lock, [] { return g_stopWorkers || !g_work.empty(); });
					if (g_stopWorkers) {
						return;
					}
					group = std::move(g_work.front());
					g_work.pop_front();
				}
				BuildGroup(*group);
				DigestGroup(*group);
				{
					std::scoped_lock lock(g_queueLock);
					g_ready.push_back(std::move(group));
				}
				g_inFlight.fetch_sub(1, std::memory_order_relaxed);
				g_queueSignal.notify_all();
			}
		}

		void StopWorkers()
		{
			{
				std::scoped_lock lock(g_queueLock);
				g_stopWorkers = true;
			}
			g_queueSignal.notify_all();
			for (auto& worker : g_workers) {
				worker.join();
			}
			g_workers.clear();
			std::scoped_lock lock(g_queueLock);
			g_stopWorkers = false;
		}

		void EnsureWorkers()
		{
			if (!g_workers.empty()) {
				return;
			}
			const int count = 2;
			for (int index = 0; index < count; ++index) {
				g_workers.emplace_back(WorkerLoop);
			}
		}

		// ------------------------------------------------------------------ main thread

		// Groups whose source bytes are still on their way back from the GPU.
		std::vector<GroupPtr> g_awaitingReadback;

		void PollReadbacks()
		{
			std::erase_if(g_awaitingReadback, [](const GroupPtr& a_group) {
				const auto state = a_group->batch->GetState();
				if (state == readback::State::kPending) {
					return false;
				}
				if (state == readback::State::kFailed) {
					spdlog::warn("[Precombines] cell {:08X}: GPU readback of a group's {} shapes failed",
						a_group->cellId, a_group->sources.size());
					return true;
				}
				// The engine's world matrices, read now -- seconds after the cell loaded, when they are certainly
				// current. The local chain disagrees with them for some models (SCOL parts by 11..128 units).
				a_group->world = Compose(ToAffine(a_group->parent->world), a_group->origin);
				const Affine fromWorld = Inverse(a_group->world);
				const auto& results = a_group->batch->results;
				for (auto& source : a_group->sources) {
					source.toGroup = Compose(fromWorld, ToAffine(source.shape->world));
					source.vertices = results[source.vertexSlot].data();
					source.indices = reinterpret_cast<const std::uint16_t*>(results[source.indexSlot].data());
					// The bound check itself runs on the worker, before BuildGroup plans its buckets.
					source.modelBound = source.shape->modelBound;
					source.name = source.shape->name;
					source.gpuDataOffset = source.gpuVertices->dataOffset;
					source.gpuDataSize = source.gpuVertices->dataSize;
					source.gpuHeapAllocated = source.gpuVertices->heapAllocated;
				}
				g_inFlight.fetch_add(1, std::memory_order_relaxed);
				{
					std::scoped_lock lock(g_queueLock);
					g_work.push_back(a_group);
				}
				g_queueSignal.notify_one();
				return true;
			});
		}

		bool InGrid(const RE::TESObjectCELL* cell)
		{
			const auto* tes = RE::TES::GetSingleton();
			if (!tes) return false;
			if (tes->interiorCell == cell) return true;
			const auto* grid = tes->gridCells;
			return grid && grid->gridCell && std::any_of(grid->gridCell, grid->gridCell + grid->dimension * grid->dimension,
				[cell](const auto& slot) { return slot.cell == cell; });
		}

		bool Loaded(RE::TESObjectCELL* cell)
		{
			return cell && InGrid(cell) && cell->IsAttached() && cell->loadedData && cell->loadedData->refsFullyLoaded;
		}

		bool NeedsRepair(RE::TESObjectCELL* cell)
		{
			// The engine clears the date of a cell whose merged scenery a mod broke.
			return g_wish.cells && (g_wish.everywhere || cell->preCombineDate == 0) && cell->loadedData->preCombined.empty();
		}

		void QueueCell(RE::TESObjectCELL* a_cell, std::uint32_t a_delayFrames)
		{
			if (!Loaded(a_cell) || (!g_settlements && !NeedsRepair(a_cell)) || !g_pendingSet.insert(a_cell).second) {
				return;
			}
			g_pendingCells.push_back({ a_cell, CurrentFrame() + a_delayFrames });
		}

		void* VisibilityData()
		{
			static REL::Relocation<void**> singleton{ ids::MergedScenery::MultiCellVisibilityData };
			return *singleton;
		}

		using VisibilityChange = void (*)(void*, RE::NiAVObject*);

		// A reference with nothing left to draw needs no visibility check, and hiding it alone would leave it on the list
		// that the engine walks for the camera and for the sun. A mesh hidden by somebody else counts as left: whoever
		// shows it again does not know about the root.
		void RestOriginals(Group& a_group, void* a_visibility)
		{
			std::unordered_map<std::uint32_t, std::uint32_t> merged;
			for (const auto& source : a_group.sources) {
				if (source.builtShape != UINT32_MAX) {
					++merged[source.refId];
				}
			}
			static REL::Relocation<VisibilityChange> remove{ ids::MergedScenery::UnregisterDynamicObject };
			for (const auto& member : a_group.members) {
				const auto found = merged.find(member.ref->GetFormID());
				if (found == merged.end() || member.root->GetAppCulled() || CountMeshes(*member.root, true) != found->second ||
					HoldsEffects(*member.root)) {
					continue;
				}
				member.root->SetAppCulled(true);
				remove(a_visibility, member.root.get());
				a_group.rested.push_back(member);
			}
			g_statRested.fetch_add(static_cast<std::uint32_t>(a_group.rested.size()), std::memory_order_relaxed);
		}

		void WakeOriginals(Group& a_group)
		{
			static REL::Relocation<void (*)(const RE::TESObjectREFR*)> check{ ids::MergedScenery::RegisterForVisibility };
			for (const auto& member : a_group.rested) {
				if (!member.ref->IsDisabled()) {
					member.root->SetAppCulled(false);
				}
				// The engine forgets a model when it detaches; one put back after that would stay on its list for good.
				if (Loaded(a_group.cell) && member.ref->Get3D() == member.root.get()) {
					check(member.ref.get());
				}
			}
			g_statRested.fetch_sub(static_cast<std::uint32_t>(a_group.rested.size()), std::memory_order_relaxed);
			a_group.rested.clear();
		}

		void Revert(const GroupPtr& a_group, bool a_resnapshot)
		{
			if (a_group->node) {
				if (g_listener) g_listener(a_group.get(), a_group->node.get(), a_group->cellId, false, a_group->digest);
				static REL::Relocation<VisibilityChange> remove{ ids::MergedScenery::UnregisterDynamicObject };
				auto* visibility = VisibilityData();
				a_group->node->SetAppCulled(true);
				if (visibility) remove(visibility, a_group->node.get());
				a_group->parent->DetachChild(a_group->node.get());
			}
			for (auto& geometry : a_group->hidden) {
				geometry->SetAppCulled(false);
			}
			WakeOriginals(*a_group);
			for (const auto& member : a_group->members) {
				const auto found = g_refGroups.find(member.ref.get());
				if (found != g_refGroups.end() && found->second == a_group) {
					g_refGroups.erase(found);
				}
			}
			g_anyPublished.store(!g_refGroups.empty(), std::memory_order_relaxed);
			if (g_published.erase(a_group.get())) {
				g_statGroups.fetch_sub(1, std::memory_order_relaxed);
				g_statSources.fetch_sub(static_cast<std::uint32_t>(a_group->hidden.size()), std::memory_order_relaxed);
				g_statCombined.fetch_sub(a_group->shapeCount, std::memory_order_relaxed);
				g_statReverted.fetch_add(1, std::memory_order_relaxed);
				if (--g_cellGroups[a_group->cell] == 0) {
					g_cellGroups.erase(a_group->cell);
					g_statCells.store(static_cast<std::uint32_t>(g_cellGroups.size()), std::memory_order_relaxed);
				}
			}
			a_group->hidden.clear();
			a_group->node.reset();
			if (a_resnapshot) {
				QueueCell(a_group->cell, kResnapshotDelayFrames);
			}
		}

		void NoteRevert(RE::TESObjectREFR* a_ref)
		{
			if (a_ref && g_refGroups.contains(a_ref)) {
				g_pendingReverts.push_back(a_ref);
			}
		}

		void ProcessReverts()
		{
			for (auto* ref : g_pendingReverts) {
				const auto found = g_refGroups.find(ref);
				if (found != g_refGroups.end()) {
					const GroupPtr group = found->second;
					Revert(group, true);
				}
			}
			g_pendingReverts.clear();
		}

		// Why a built group can no longer be published, or nothing when it still can.
		const char* Stale(const Group& a_group)
		{
			if (!Loaded(a_group.cell) || (!a_group.settlementEpoch && !NeedsRepair(a_group.cell))) {
				return "cell detached";
			}
			for (const auto& member : a_group.members) {
				auto* ref = member.ref.get();
				if (a_group.settlementEpoch && !IsCandidateReference(ref, false)) return "workshop link changed";
				if (ref->IsDisabled() || ref->IsDeleted()) {
					return "member disabled or deleted";
				}
				if (ref->Get3D() != member.root.get() || member.root->parent != a_group.parent.get() || member.root->world != member.placement) {
					return "member 3D replaced or moved";
				}
				if (!a_group.node && g_refGroups.contains(ref)) {
					return "member already combined";
				}
			}
			for (const auto& source : a_group.sources) {
				if ((!a_group.node && source.shape->GetAppCulled()) || !source.shape->parent) {
					return "source shape hidden or detached";
				}
			}
			return nullptr;
		}

		RE::NiPoint3 ToNi(const std::array<float, 3>& a_point) noexcept { return { a_point[0], a_point[1], a_point[2] }; }

		float Distance(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right) noexcept
		{
			const auto delta = a_left - a_right;
			return std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
		}

		// Every merged vertex against where the engine draws its source (the source's world matrix), on the
		// bytes the workers used. Logs a group only when something is off by more than a tenth of a unit.
		void LogPlacementCheck(const Group& a_group, const std::vector<RE::NiPointer<RE::BSTriShape>>& a_shapes)
		{
			if (g_placementLogs >= kMaxPlacementLogs) {
				return;
			}
			float worst = 0.0f;
			const SourceShape* worstSource = nullptr;
			RE::NiPoint3 worstEngine{};
			RE::NiPoint3 worstActual{};
			for (const auto& source : a_group.sources) {
				if (source.builtShape >= a_shapes.size() || !source.vertices) {
					continue;
				}
				const auto& built = a_group.built[source.builtShape];
				const std::uint32_t sourceStride = vertex::Stride(source.vertexDesc);
				const std::uint32_t builtStride = vertex::Stride(built.desc);
				const Affine shapeWorld = ToAffine(a_shapes[source.builtShape]->world);
				const Affine sourceWorld = ToAffine(source.shape->world);
				for (std::uint32_t index = 0; index < source.vertexCount; ++index) {
					const auto local = ToNi(ReadPosition(source.vertices + static_cast<std::size_t>(index) * sourceStride,
						source.vertexDesc));
					const auto engine = ToNi(Apply(sourceWorld, { local.x, local.y, local.z }));
					const auto* merged =
						built.vertices.data() + static_cast<std::size_t>(source.builtBase + index) * builtStride;
					const auto actual = ToNi(Apply(shapeWorld, ReadPosition(merged, built.desc)));
					if (const float error = Distance(engine, actual); error > worst) {
						worst = error;
						worstSource = &source;
						worstEngine = engine;
						worstActual = actual;
					}
				}
			}
			if (worst <= 0.1f) {
				return;
			}
			++g_placementLogs;
			const auto* shape = worstSource->shape.get();
			spdlog::warn(
				"[Precombines] placement check cell {:08X}: group of {} sources off by {:.2f} at shape '{}' (desc {:016X}): "
				"engine ({:.1f},{:.1f},{:.1f}) merged ({:.1f},{:.1f},{:.1f})",
				a_group.cellId, a_group.sources.size(), worst, shape->name.c_str(),
				worstSource->vertexDesc, worstEngine.x, worstEngine.y, worstEngine.z, worstActual.x, worstActual.y,
				worstActual.z);
		}

		bool Publish(const GroupPtr& a_group)
		{
			if (a_group->failed) {
				return false;
			}
			auto* visibility = VisibilityData();
			if (!visibility) {
				a_group->failure = "visibility manager unavailable";
				return false;
			}
			if (a_group->built.empty()) {
				a_group->failed = true;
				a_group->failure = "no buckets built";
				return false;
			}
			if (const char* stale = Stale(*a_group)) {
				a_group->failure = stale;
				return false;
			}
			// Materials split draw calls, but the spatial group can share one dynamic visibility query.
			RE::NiPointer<RE::BSFadeNode> node{ CreateFadeNode() };
			if (!node) {
				a_group->failed = true;
				a_group->failure = "BSFadeNode construction failed";
				return false;
			}
			node->name = "Fusion_Precombined";
			node->local.translate = { a_group->origin.translation[0], a_group->origin.translation[1],
				a_group->origin.translation[2] };
			std::vector<RE::NiPointer<RE::BSTriShape>> shapes;
			for (auto& built : a_group->built) {
				auto shell = CloneShell(*a_group->sources[built.representative].shape);
				if (!shell) {
					a_group->failed = true;
					a_group->failure = "clone shares its shader property";
					return false;
				}
				shell->rendererData = built.rendererData;
				built.rendererData = nullptr;
				shell->vertexDesc.desc = built.desc;
				shell->numVertices = static_cast<std::uint16_t>(built.vertexCount);
				shell->numTriangles = built.triangleCount;
				shell->modelBound = built.bound;
				if (built.detailed) {
					std::ranges::copy(built.triangles, static_cast<RE::BSMeshLODTriShape*>(shell.get())->lodTriangleCounts);
					// Without the flag the node keeps its first level, the coarsest.
					node->flags.flags |= std::to_underlying(RE::NiAVObject::Flag::kMeshLOD);
				}
				for (const auto& property : shell->properties) {
					if (auto* shade = netimmerse_cast<RE::NiShadeProperty*>(property.get())) {
						shade->SetupGeometry(shell.get());
					}
				}
				node->AttachChild(shell.get(), true);
				shapes.push_back(std::move(shell));
			}

			// Runtime nodes have no ID in the baked visibility list. Use the same dynamic query as loose Workshop pieces.
			static REL::Relocation<VisibilityChange> add{ ids::MergedScenery::RegisterDynamicObject };
			RE::NiUpdateData update{};
			a_group->parent->AttachChild(node.get(), true);
			node->Update(update);
			node->previousWorld = node->world;
			add(visibility, node.get());
			// Static nodes are updated once, so previousWorld would keep its zero default. TAA reads it
			// as last frame's transform and smears the mesh by the whole world offset.
			for (const auto& shape : shapes) {
				shape->previousWorld = shape->world;
			}
			// A diagnostic only, and a full pass over every merged vertex: armed by sLogLevel Debug or finer.
			if (spdlog::should_log(spdlog::level::debug)) {
				LogPlacementCheck(*a_group, shapes);
			}

			for (auto& source : a_group->sources) {
				if (source.builtShape == UINT32_MAX) {
					continue;  // too large for a 16-bit bucket: it keeps drawing itself
				}
				source.shape->SetAppCulled(true);
				a_group->hidden.emplace_back(source.shape.get());
			}
			if (g_wish.rest) {
				RestOriginals(*a_group, visibility);
			}
			a_group->node = std::move(node);
			a_group->shapeCount = static_cast<std::uint32_t>(shapes.size());
			a_group->built.clear();
			a_group->batch.reset();  // the source bytes are in the combined buffers now
			for (auto& source : a_group->sources) {
				source.vertices = nullptr;
				source.indices = nullptr;
			}
			for (const auto& member : a_group->members) {
				g_refGroups[member.ref.get()] = a_group;
			}
			g_anyPublished.store(true, std::memory_order_relaxed);
			g_published.emplace(a_group.get(), a_group);
			if (!LandedWhereDigested(*a_group, *a_group->node)) a_group->digest.reset();
			if (g_listener) g_listener(a_group.get(), a_group->node.get(), a_group->cellId, true, a_group->digest);
			g_checkGroups.push_back(a_group);
			if (g_cellGroups[a_group->cell]++ == 0) {
				g_statCells.store(static_cast<std::uint32_t>(g_cellGroups.size()), std::memory_order_relaxed);
			}
			g_statGroups.fetch_add(1, std::memory_order_relaxed);
			g_statSources.fetch_add(static_cast<std::uint32_t>(a_group->hidden.size()), std::memory_order_relaxed);
			g_statCombined.fetch_add(a_group->shapeCount, std::memory_order_relaxed);
			return true;
		}

		bool BeginSnapshot(RE::TESObjectCELL* a_cell)
		{
			g_snapshot = {};
			if (!Loaded(a_cell)) return false;
			const bool repair = NeedsRepair(a_cell);
			if (!repair && !g_settlements) return false;
			g_snapshot.cell = a_cell;
			g_snapshot.cellId = a_cell->GetFormID();
			g_snapshot.settlementEpoch = g_settlementEpoch;
			a_cell->ForEachReference([repair](RE::TESObjectREFR* a_ref) {
				if (IsCandidateReference(a_ref, repair) && !g_refGroups.contains(a_ref)) {
					g_snapshot.refs.emplace_back(a_ref);
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			if (g_snapshot.refs.empty()) {
				g_snapshot = {};
				return false;
			}
			std::ranges::sort(g_snapshot.refs, {}, [](const auto& ref) { return ref->GetFormID(); });
			if (a_cell->IsExterior()) {
				if (const auto* coordinates = a_cell->GetCoordinates()) {
					ExteriorSpace space{ coordinates->cellX, coordinates->cellY, std::nullopt };
					// CK measures levels from the LAND's lowest vertex; the lowest reference bound is the
					// runtime's stand-in, which only shifts where the 1024-unit levels split.
					for (const auto& ref : g_snapshot.refs) {
						if (const auto* root = ref->Get3D()) {
							const float bottom = root->worldBound.center.z - root->worldBound.fRadius;
							space.floorZ = space.floorZ ? std::min(*space.floorZ, bottom) : bottom;
						}
					}
					g_snapshot.exterior = space;
				}
			}
			return true;
		}

		void SnapshotReference(RE::TESObjectREFR* a_ref)
		{
			RE::NiAVObject* root = a_ref->Get3D();
			if (!root || !root->parent || root->GetAppCulled()) {
				++g_snapshot.refsNo3D;
				g_statSkipped.fetch_add(1, std::memory_order_relaxed);
				return;
			}
			std::vector<SourceShape> shapes;
			if (!CollectShapes(root, shapes)) {
				++g_snapshot.refsModelRejected;
				g_statSkipped.fetch_add(1, std::memory_order_relaxed);
				return;
			}
			if (shapes.empty()) {
				++g_snapshot.refsNoShapes;
				g_statSkipped.fetch_add(1, std::memory_order_relaxed);
				return;
			}
			const auto& bound = root->worldBound;
			const bool nonOccluder = (a_ref->GetObjectReference()->GetFormFlags() & kNonOccluderFormFlag) != 0;
			const std::uint32_t key = GroupKey({ bound.center.x, bound.center.y, bound.center.z }, bound.fRadius,
				nonOccluder, g_snapshot.exterior);
			auto& group = g_snapshot.groups[{ root->parent, key, Built(*a_ref) }];
			if (!group) {
				group = std::make_shared<Group>();
				if (Built(*a_ref)) group->settlementEpoch = g_snapshot.settlementEpoch;
				group->cell = g_snapshot.cell;
				group->cellId = g_snapshot.cellId;
				group->parent.reset(root->parent);
			}
			group->members.push_back({ RE::NiPointer<RE::TESObjectREFR>{ a_ref }, RE::NiPointer<RE::NiAVObject>{ root }, root->world });
			for (auto& shape : shapes) {
				shape.refId = a_ref->GetFormID();
				group->sources.push_back(std::move(shape));
			}
		}

		void FinishSnapshot()
		{
			std::uint32_t queued = 0;
			std::uint32_t singles = 0;
			std::uint32_t members = 0;
			std::size_t skipped = 0;
			for (auto& [key, group] : g_snapshot.groups) {
				const auto countBefore = group->sources.size();
				KeepMergeable(group->sources);
				skipped += countBefore - group->sources.size();
				if ((group->settlementEpoch && group->members.size() < 2) || group->sources.empty()) {
					++singles;
					continue;
				}
				++queued;
				members += static_cast<std::uint32_t>(group->members.size());
				std::array<double, 3> center{};
				for (const auto& member : group->members) {
					center[0] += member.root->local.translate.x;
					center[1] += member.root->local.translate.y;
					center[2] += member.root->local.translate.z;
				}
				const double count = static_cast<double>(group->members.size());
				group->origin.translation = { static_cast<float>(center[0] / count), static_cast<float>(center[1] / count),
					static_cast<float>(center[2] / count) };
				group->batch = std::make_shared<readback::Batch>();
				for (auto& source : group->sources) {
					source.vertexSlot = group->batch->Add(reinterpret_cast<ID3D11Buffer*>(source.gpuVertices->buffer),
						source.gpuVertices->dataOffset, source.vertexCount * vertex::Stride(source.vertexDesc));
					source.indexSlot = group->batch->Add(reinterpret_cast<ID3D11Buffer*>(source.gpuIndices->buffer),
						source.gpuIndices->dataOffset, source.indexCount * static_cast<std::uint32_t>(sizeof(std::uint16_t)));
				}
				readback::Submit(group->batch);
				g_awaitingReadback.push_back(group);
			}
			const auto& s = g_snapshot;
			spdlog::info(
				"[Precombines] cell {:08X} snapshot: candidates={} groups queued={} (refs {}) unmergeable left={} | "
				"refs loose: no3D={} modelRejected={} noShapes={} | shapes accepted={} notTriShape={} "
				"animatedOrCollision={} noCpuData={} vertexFormat={} properties={} skippedReadbacks={}",
				s.cellId, s.refs.size(), queued, members, singles, s.refsNo3D, s.refsModelRejected,
				s.refsNoShapes, s.shapesAccepted, s.shapesNotTriShape, s.shapesAnimatedOrCollision, s.shapesNoCpuData,
				s.shapesVertexFormat, s.shapesProperties, skipped);
			auto* unfinished = s.refsNo3D && g_cellRetries[s.cell] < kMaxCellRetries ? s.cell : nullptr;
			g_snapshot = {};
			if (unfinished) {
				++g_cellRetries[unfinished];
				QueueCell(unfinished, kModelDelayFrames);
			}
		}

		// True when the snapshot finished within the deadline.
		bool AdvanceSnapshot(Clock::time_point a_deadline, bool a_unbounded)
		{
			for (;;) {
				if (!g_snapshot.cell) {
					auto it = g_pendingCells.begin();
					while (it != g_pendingCells.end() && !a_unbounded &&
						   (static_cast<std::int32_t>(it->notBefore - CurrentFrame()) > 0 ||
							   (Loaded(it->cell) && !Staying(*it->cell)))) {
						++it;
					}
					if (it == g_pendingCells.end()) {
						return true;
					}
					RE::TESObjectCELL* cell = it->cell;
					g_pendingSet.erase(cell);
					g_pendingCells.erase(it);
					if (!BeginSnapshot(cell)) {
						if (!a_unbounded && Clock::now() >= a_deadline) return false;
						continue;
					}
				}
				while (g_snapshot.next < g_snapshot.refs.size()) {
					const std::size_t end = std::min(g_snapshot.refs.size(), g_snapshot.next + kSnapshotBatch);
					for (; g_snapshot.next < end; ++g_snapshot.next) {
						SnapshotReference(g_snapshot.refs[g_snapshot.next].get());
					}
					if (!a_unbounded && Clock::now() >= a_deadline) {
						return false;
					}
				}
				FinishSnapshot();
				if (!a_unbounded && Clock::now() >= a_deadline) {
					return false;
				}
			}
		}

		void PublishReady(Clock::time_point a_deadline, bool a_unbounded)
		{
			for (;;) {
				GroupPtr group;
				{
					std::scoped_lock lock(g_queueLock);
					if (g_ready.empty()) {
						if (g_inFlight.load(std::memory_order_relaxed) == 0 && !g_cellPublished.empty()) {
							for (const auto& [cell, count] : g_cellPublished) {
								spdlog::info("[Precombines] cell {:08X}: {} groups published, {} live in total ({} shapes into {}, {} "
											 "references out of the visibility check), {} shapes left loose by the bound check so far",
									cell, count, g_published.size(), g_statSources.load(std::memory_order_relaxed),
									g_statCombined.load(std::memory_order_relaxed), g_statRested.load(std::memory_order_relaxed),
									g_boundRejects.load(std::memory_order_relaxed));
							}
							g_cellPublished.clear();
						}
						return;
					}
					group = std::move(g_ready.front());
					g_ready.pop_front();
				}
				if (group->settlementEpoch && (!g_settlements || group->settlementEpoch != g_settlementEpoch)) continue;
				if (Publish(group)) {
					++g_cellPublished[group->cellId];
				} else {
					g_statSkipped.fetch_add(group->members.size(), std::memory_order_relaxed);
					// A stale group is rebuilt from a fresh snapshot; a group that cannot be built never will be,
					// and retrying it would rebuild the cell every half second for nothing.
					const bool stale = !group->failed && !group->built.empty();
					auto& retries = g_cellRetries[group->cell];
					const bool requeue = stale && retries < kMaxCellRetries && Loaded(group->cell);
					if (requeue) {
						++retries;
						QueueCell(group->cell, kResnapshotDelayFrames);
					}
					if (g_failureLogs < kMaxFailureLogs) {
						++g_failureLogs;
						spdlog::warn("[Precombines] cell {:08X}: group of {} refs / {} shapes not published: {}{}", group->cellId,
							group->members.size(), group->sources.size(), group->failure ? group->failure : "unknown",
							requeue ? " (cell re-queued)" : "");
					}
				}
				if (!a_unbounded && Clock::now() >= a_deadline) {
					return;
				}
			}
		}

		void DropPendingWork()
		{
			g_awaitingReadback.clear();
			readback::CancelAll();
			{
				std::scoped_lock lock(g_queueLock);
				g_inFlight.fetch_sub(static_cast<std::uint32_t>(g_work.size()), std::memory_order_relaxed);
				g_work.clear();
				g_ready.clear();
			}
			g_pendingCells.clear();
			g_pendingSet.clear();
			g_pendingReverts.clear();
			{
				std::scoped_lock lock(g_inboxLock);
				g_inboxCells.clear();
				g_inboxRefs.clear();
			}
			g_snapshot = {};
		}

		// ------------------------------------------------------------------ events

		class EventSink final :
			public RE::BSTEventSink<RE::TESCellFullyLoadedEvent>,
			public RE::BSTEventSink<RE::TESCellAttachDetachEvent>,
			public RE::BSTEventSink<RE::Workshop::ItemDestroyedEvent>,
			public RE::BSTEventSink<RE::Workshop::ItemMovedEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESCellFullyLoadedEvent& a_event,
				RE::BSTEventSource<RE::TESCellFullyLoadedEvent>*) override
			{
				if (a_event.cell) {
					std::scoped_lock lock(g_inboxLock);
					g_inboxCells.push_back(a_event.cell);
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESCellAttachDetachEvent& a_event,
				RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override
			{
				if (!a_event.isAttaching) {
					PostRef(a_event.refr.get());
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::ItemDestroyedEvent& a_event,
				RE::BSTEventSource<RE::Workshop::ItemDestroyedEvent>*) override
			{
				PostRef(a_event.objectDestroyed.get());
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::ItemMovedEvent& a_event,
				RE::BSTEventSource<RE::Workshop::ItemMovedEvent>*) override
			{
				PostRef(a_event.movedItem.get());
				return RE::BSEventNotifyControl::kContinue;
			}

		private:
			static void PostRef(RE::TESObjectREFR* a_ref)
			{
				if (a_ref && g_anyPublished.load(std::memory_order_relaxed)) {
					std::scoped_lock lock(g_inboxLock);
					g_inboxRefs.push_back(a_ref);
				}
			}
		};

		// Cells already attached when combining goes live -- a save loaded straight into them, or the
		// toggle turned on in game -- sent their fully-loaded event to nobody.
		void QueueLoadedCells()
		{
			auto* tes = RE::TES::GetSingleton();
			if (!tes) {
				return;
			}
			std::vector<RE::TESObjectCELL*> cells;
			if (tes->interiorCell) {
				cells.push_back(tes->interiorCell);
			}
			if (const auto* grid = tes->gridCells; grid && grid->gridCell) {
				for (std::uint32_t index = 0; index < grid->dimension * grid->dimension; ++index) {
					if (auto* cell = grid->gridCell[index].cell) {
						cells.push_back(cell);
					}
				}
			}
			spdlog::info("[Precombines] combining live; {} loaded cells to look at", cells.size());
			for (auto* cell : cells) {
				QueueCell(cell, 0);
			}
		}

		void DrainInbox()
		{
			std::vector<RE::TESObjectCELL*> cells;
			std::vector<RE::TESObjectREFR*> refs;
			{
				std::scoped_lock lock(g_inboxLock);
				cells.swap(g_inboxCells);
				refs.swap(g_inboxRefs);
			}
			for (auto* cell : cells) {
				g_cellRetries.erase(cell);
				QueueCell(cell, 0);
			}
			for (auto* ref : refs) {
				NoteRevert(ref);
			}
		}

		EventSink g_sink;

		void SetSettlements(bool active)
		{
			if (active == g_settlements) return;
			g_settlements = active;
			if (g_host.settlementsChanged) g_host.settlementsChanged();
			if (active) {
				++g_settlementEpoch;
				g_enabled.store(false, std::memory_order_relaxed);
				return;
			}
			std::vector<GroupPtr> built;
			for (const auto& [_, group] : g_published) {
				if (group->settlementEpoch) built.push_back(group);
			}
			for (const auto& group : built) Revert(group, false);
		}

		void Tick(RE::PlayerCharacter*, float)
		{
			if (g_editing || (!g_wish.cells && !g_settlements)) {
				return;
			}
			const bool wasEnabled = g_enabled.exchange(true, std::memory_order_relaxed);
			g_frame.fetch_add(1, std::memory_order_relaxed);
			if (!wasEnabled) {
				QueueLoadedCells();
			}
			DrainInbox();
			if (!g_pendingReverts.empty()) {
				ProcessReverts();
			}
			// Scripted transforms and Disable do not always send a workshop or detach event.
			if (!g_checkGroups.empty()) {
				auto group = g_checkGroups.front().lock();
				g_checkGroups.pop_front();
				if (group && g_published.contains(group.get())) {
					if (Stale(*group)) {
						Revert(group, true);
						if (g_host.changed && Loaded(group->cell)) g_host.changed(group->cell);
					} else g_checkGroups.push_back(group);
				}
			}
			if (!g_awaitingReadback.empty()) PollReadbacks();
			if (g_pendingCells.empty() && !g_snapshot.cell && g_inFlight.load(std::memory_order_relaxed) == 0) {
				std::scoped_lock lock(g_queueLock);
				if (g_ready.empty() && g_cellPublished.empty()) {
					return;
				}
			}
			EnsureWorkers();
			const float budgetMs = 0.5f;
			const auto deadline =
				Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float, std::milli>(budgetMs));
			PublishReady(deadline, false);
			if (Clock::now() < deadline) {
				AdvanceSnapshot(deadline, false);
			}
		}

		class ModeSink final : public RE::BSTEventSink<RE::Workshop::WorkshopModeEvent>
		{
			RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::WorkshopModeEvent& a_event,
				RE::BSTEventSource<RE::Workshop::WorkshopModeEvent>*) override
			{
				g_editing = a_event.start;
				SetSettlements(!g_editing && g_wish.settlements);
				// The game lights up what the player points at by its own model, which a merged piece hides.
				if (g_editing) {
					RevertAll();
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		} g_modeSink;

		void Install()
		{
			static bool installed = false;
			if (!g_dataReady || std::exchange(installed, true)) {
				return;
			}
			if (auto* source = RE::TESCellFullyLoadedEvent::GetEventSource()) {
				source->RegisterSink(&g_sink);
			}
			if (auto* source = RE::TESCellAttachDetachEvent::GetEventSource()) {
				source->RegisterSink(&g_sink);
			}
			RE::Workshop::RegisterForItemDestroyed(&g_sink);
			RE::Workshop::RegisterForItemMoved(&g_sink);
			RE::Workshop::RegisterForWorkshopModeEvent(&g_modeSink);
			readback::Install();
			player::OnUpdate(0, Tick);
		}
	}

	void Start()
	{
		g_dataReady = true;
		if (g_wish.cells || g_wish.settlements) {
			Install();
		}
	}

	void Attach(const Host& host) { g_host = host; }

	void Listen(Listener listener) { g_listener = listener; }

	void Digests(Digest digest) { g_digest.store(digest, std::memory_order_release); }

	void Replay(Listener listener)
	{
		for (const auto& [key, group] : g_published) {
			listener(key, group->node.get(), group->cellId, true, group->digest);
		}
	}

	void Want(std::string_view mod, const Wish& wish)
	{
		const auto found = g_wishes.find(mod);
		if (found != g_wishes.end() && found->second == wish) {
			return;
		}
		g_wishes.insert_or_assign(std::string(mod), wish);
		Wish all;
		for (const auto& [_, one] : g_wishes) {
			all.cells |= one.cells;
			all.everywhere |= one.cells && one.everywhere;
			all.settlements |= one.settlements;
			all.more |= one.more;
			all.decals |= one.decals;
			all.rest |= one.rest;
		}
		const auto before = std::exchange(g_wish, all);
		if (before == all) {
			return;
		}
		spdlog::info("scenery: {} changed what is combined: broken cells {}, all cells {}, settlements {}, detailed models {}, decals {}, originals rest {}",
			mod, all.cells, all.everywhere, all.settlements, all.more, all.decals, all.rest);
		if (all.cells || all.settlements) {
			Install();
		}
		SetSettlements(!g_editing && all.settlements);
		if (before.cells != all.cells || before.everywhere != all.everywhere || before.more != all.more || before.decals != all.decals || before.rest != all.rest) {
			RevertAll();
		}
	}

	void Look(RE::TESObjectCELL* cell) { QueueCell(cell, kModelDelayFrames); }

	bool SettlementStatic(RE::TESObjectREFR* ref)
	{
		return g_settlements && IsCandidateReference(ref, false);
	}

	void RevertAll()
	{
		g_enabled.store(false, std::memory_order_relaxed);
		StopWorkers();
		DropPendingWork();
		g_cellRetries.clear();
		g_cellPublished.clear();
		g_checkGroups.clear();
		std::vector<GroupPtr> groups;
		groups.reserve(g_published.size());
		for (auto& [raw, group] : g_published) {
			groups.push_back(group);
		}
		for (auto& group : groups) {
			Revert(group, false);
		}
	}

	void GatherBounds(std::vector<RE::NiBound>& bounds)
	{
		for (const auto& [_, group] : g_published)
			bounds.push_back(group->node->worldBound);
	}

	Pieces CountPieces()
	{
		Pieces pieces{ .merged = g_statCombined.load(std::memory_order_relaxed) };
		for (const auto& [cell, _] : g_cellGroups) {
			if (!Loaded(cell)) {
				continue;
			}
			cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				if (auto* root = a_ref ? a_ref->Get3D() : nullptr) {
					pieces.loose += CountMeshes(*root, false);
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
		}
		return pieces;
	}

	void FillStats(Stats& a_stats) noexcept
	{
		a_stats.cacheHits = g_cacheHits.load();
		a_stats.builds = g_builds.load();
		a_stats.settlementPieces = 0;
		for (const auto& [_, group] : g_published) {
			if (group->settlementEpoch) a_stats.settlementPieces += static_cast<std::uint32_t>(group->members.size());
		}
		a_stats.cells = g_statCells.load(std::memory_order_relaxed);
		a_stats.groups = g_statGroups.load(std::memory_order_relaxed);
		a_stats.sourceShapes = g_statSources.load(std::memory_order_relaxed);
		a_stats.combinedShapes = g_statCombined.load(std::memory_order_relaxed);
		a_stats.restedReferences = g_statRested.load(std::memory_order_relaxed);
		a_stats.jobsInFlight = g_inFlight.load(std::memory_order_relaxed);
		{
			std::scoped_lock lock(g_queueLock);
			a_stats.readyToPublish = static_cast<std::uint32_t>(g_ready.size());
		}
		a_stats.reverted = g_statReverted.load(std::memory_order_relaxed);
		a_stats.skippedReferences = g_statSkipped.load(std::memory_order_relaxed);
	}
}
