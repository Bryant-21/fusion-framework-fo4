#include "fusionframework/Game.h"

#include "BrokenFiles.h"
#include "BrokenFilesRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

#include <atomic>
#include <mutex>
#include <set>
#include <string>

// Files a mod names but does not ship, and files that are damaged or made for another game. docs/fixes/broken-files.md
namespace fusionfixes::brokenfiles {
    namespace {
        namespace ids = fusionframework::ids::BrokenFiles;

        REL::Trampoline g_trampoline{ "FusionFixes_BrokenFiles" };
        std::atomic_bool g_thunder{};

        constexpr std::size_t kMaxReports = 100;

        // True once for each text, on any thread.
        bool FirstReport(std::string a_text)
        {
            static std::mutex lock;
            static std::set<std::string, std::less<>> reported;
            const std::scoped_lock guard{ lock };
            return reported.size() < kMaxReports && reported.insert(std::move(a_text)).second;
        }

        const char* Text(const char* a_text) { return a_text ? a_text : ""; }

        std::uintptr_t Address(const REL::VariantID& a_id) { return REL::Relocation<std::uintptr_t>{ a_id }.address(); }

        bool Calls(std::uintptr_t a_site, std::uintptr_t a_target)
        {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(a_site);
            std::int32_t displacement = 0;
            std::memcpy(&displacement, bytes + 1, sizeof(displacement));
            if (bytes[0] == 0xE8 && a_site + 5 + displacement == a_target)
                return true;
            spdlog::warn("broken files: a call at {:X} is not the game's own; that part stays as it is", a_site);
            return false;
        }

        // ---- Models a mod names but does not ship ----

        using DemandModel_t = std::uint32_t (*)(const char*, RE::NiPointer<RE::NiNode>*, void*);
        using CloneWith_t = RE::NiObject* (*)(RE::NiObject*, void*);
        using Clone_t = RE::NiObject* (*)(RE::NiObject*);
        DemandModel_t g_demandModel = nullptr;
        CloneWith_t g_cloneWith = nullptr;
        Clone_t g_clone = nullptr;

        std::uint32_t DemandModel(const char* a_path, RE::NiPointer<RE::NiNode>* a_out, void* a_args)
        {
            const auto error = g_demandModel(a_path, a_out, a_args);
            if (!*a_out && FirstReport(std::string{ "model " } + Text(a_path)))
                spdlog::warn("broken files: the model '{}' is missing or cannot be read; it is left out", Text(a_path));
            return error;
        }

        // The model the game itself shows for a note without one.
        std::uint32_t DemandNote(const char* a_path, RE::NiPointer<RE::NiNode>* a_out, void* a_args)
        {
            const auto error = DemandModel(a_path, a_out, a_args);
            return *a_out ? error : g_demandModel("Note01/Note01.nif", a_out, a_args);
        }

        // The callers accept "no copy": the debris stops, and a node takes no child.
        RE::NiObject* CloneWith(RE::NiObject* a_model, void* a_process) { return a_model ? g_cloneWith(a_model, a_process) : nullptr; }
        RE::NiObject* Clone(RE::NiObject* a_model) { return a_model ? g_clone(a_model) : nullptr; }

        void InstallModels(bool a_og)
        {
            const auto demand = Address(RE::ID::BSModelDB::Demand2);
            const auto clone = Address(RE::ID::NiObject::Clone);
            const auto cloneWith = Address(ids::CloneWithProcess);
            g_demandModel = reinterpret_cast<DemandModel_t>(demand);
            g_clone = reinterpret_cast<Clone_t>(clone);
            g_cloneWith = reinterpret_cast<CloneWith_t>(cloneWith);
            const auto patch = [&](const REL::VariantID& a_function, const ids::ModelCalls& a_calls, auto* a_demandHook, std::uintptr_t a_clone,
                                   auto* a_cloneHook) {
                const auto demandSite = Address(a_function) + a_calls.demand;
                const auto cloneSite = Address(a_function) + a_calls.clone;
                if (!Calls(demandSite, demand) || !Calls(cloneSite, a_clone))
                    return;
                g_trampoline.write_call<5>(cloneSite, a_cloneHook);
                g_trampoline.write_call<5>(demandSite, a_demandHook);
            };
            patch(ids::TempEffectDebris, a_og ? ids::kDebrisOg : ids::kDebrisAe, &DemandModel, cloneWith, &CloneWith);
            patch(ids::AddAddonNodes, a_og ? ids::kAddonLightOg : ids::kAddonLightAe, &DemandModel, clone, &Clone);
            patch(ids::LoadBook, a_og ? ids::kBookOg : ids::kBookAe, &DemandNote, clone, &Clone);
        }

        // ---- Names in a mesh ----

        constexpr std::array<std::uint8_t, 24> kLoadNameEntry{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x48, 0x83,
            0xEC, 0x20, 0x48, 0x8B, 0x99, 0x98, 0x03, 0x00, 0x00, 0x48, 0x8B };
        constexpr std::ptrdiff_t kNames = 0x380;
        constexpr std::ptrdiff_t kNameCount = 0x38C;
        void* g_loadName = nullptr;

        // All of NiStream::LoadFixedString: a name in a mesh is a number into the file's name table, and the game reads
        // whatever lies behind the table for a number that is too high.
        void LoadName(RE::NiStream* a_stream, RE::BSFixedString& a_name)
        {
            auto index = kNoName;
            auto* file = a_stream->istr;
            file->absoluteCurrentPos += file->DoRead(&index, sizeof(index));
            const auto* stream = reinterpret_cast<const std::byte*>(a_stream);
            const auto count = *reinterpret_cast<const std::uint32_t*>(stream + kNameCount);
            switch (CheckName(index, count)) {
            case NameIndex::kValid:
                a_name = (*reinterpret_cast<const RE::BSFixedString* const*>(stream + kNames))[index];
                return;
            case NameIndex::kOutside:
                if (FirstReport(std::string{ "mesh " } + a_stream->fileName))
                    spdlog::warn("broken files: the mesh '{}' asks for name {} of {}; that name stays empty", a_stream->fileName, index, count);
                [[fallthrough]];
            case NameIndex::kNone:
                a_name = RE::BSFixedString{};
            }
        }

        void InstallNames()
        {
            const auto load = Address(ids::LoadFixedString);
            if (VerifySite("broken files, mesh names", load, kLoadNameEntry))
                fusionframework::hooks::Install({ load, reinterpret_cast<void*>(&LoadName), &g_loadName }, "broken files, mesh names");
        }

        // ---- Bones of a skinned mesh ----

        constexpr std::ptrdiff_t kRoots = 0x360;
        constexpr std::ptrdiff_t kRootCount = 0x36C;

        using SkinLinked_t = void (*)(RE::BSSkin::Instance*, RE::NiStream&);
        SkinLinked_t g_skinLinked = nullptr;

        // Runs when all blocks of a mesh are linked, before the file lets go of them. A skin points at its bones without holding
        // them: a node that is no root of the file is freed with every bone under it, and the game crashes when somebody
        // puts the clothes on. Such a bone moves under the root.
        void SkinLinked(RE::BSSkin::Instance* a_skin, RE::NiStream& a_stream)
        {
            g_skinLinked(a_skin, a_stream);
            const auto* stream = reinterpret_cast<const std::byte*>(&a_stream);
            const std::span roots{ *reinterpret_cast<RE::NiObject* const* const*>(stream + kRoots),
                *reinterpret_cast<const std::uint32_t*>(stream + kRootCount) };
            auto* root = !roots.empty() && roots[0] ? roots[0]->IsNode() : nullptr;
            if (!root)
                return;
            for (auto* bone : a_skin->bones) {
                if (!bone)
                    continue;
                auto* branch = bone;
                while (branch->parent && branch->parent->parent)
                    branch = branch->parent;
                const RE::NiObject* top = branch->parent ? branch->parent : branch;
                if (std::ranges::find(roots, top) != roots.end())
                    continue;
                root->AttachChild(branch, true);
                if (FirstReport(std::string{ "bones " } + root->name.c_str()))
                    spdlog::info("broken files: the mesh '{}' has bones the game would free while its skin uses them; they stay loaded", root->name.c_str());
            }
        }

        void InstallBones()
        {
            REL::Relocation<std::uintptr_t> table{ RE::VTABLE::BSSkin__Instance[0] };
            g_skinLinked = reinterpret_cast<SkinLinked_t>(table.write_vfunc(0x21, SkinLinked));
        }

        // ---- Materials ----

        constexpr std::array<std::uint8_t, 20> kLoadBinaryEntry{ 0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x56, 0x48, 0x8D, 0x6C, 0x24, 0xC9, 0x48,
            0x81, 0xEC, 0xD0, 0x00, 0x00, 0x00, 0x4C };
        constexpr std::array<std::uint8_t, 14> kCreateEntryOg{ 0x40, 0x53, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x65, 0x48 };
        constexpr std::array<std::uint8_t, 14> kCreateEntryAe{ 0x40, 0x53, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x78, 0x65, 0x48 };
        constexpr std::array<std::uint8_t, 13> kDemandEntryOg{ 0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x20, 0x57, 0x48, 0x81, 0xEC, 0x50, 0x01 };
        constexpr std::array<std::uint8_t, 13> kDemandEntryAe{ 0x48, 0x8B, 0xC4, 0x53, 0x41, 0x56, 0x48, 0x81, 0xEC, 0x68, 0x01, 0x00, 0x00 };

        using CreateMaterial_t = void (*)(void*, const char*, const void*, RE::BSShaderData*&);
        using DestroyMaterial_t = void (*)(RE::BSShaderData*&);
        using LoadBinary_t = void (*)(RE::BSShaderData*, RE::BSStreamer::ScrapStreamer&, std::uint32_t);
        struct MaterialEntry {
            std::byte base[0x20];
            RE::BSShaderData* data;
        };
        static_assert(offsetof(MaterialEntry, data) == 0x20);
        using DemandMaterial_t = std::uint32_t (*)(const char*, MaterialEntry**, bool);
        CreateMaterial_t g_createMaterial = nullptr;
        DestroyMaterial_t g_destroyMaterial = nullptr;
        LoadBinary_t g_loadBinary = nullptr;
        DemandMaterial_t g_demandMaterial = nullptr;
        thread_local bool t_refused = false;

        void LoadBinary(RE::BSShaderData* a_data, RE::BSStreamer::ScrapStreamer& a_file, std::uint32_t a_shader)
        {
            const std::span bytes{ reinterpret_cast<const std::uint8_t*>(a_file.buffer), a_file.length };
            // Fusion Shaders reads newer and JSON materials from a jump at the reader's entry.
            const bool otherReader = !SameBytes(reinterpret_cast<const std::uint8_t*>(g_loadBinary), kLoadBinaryEntry);
            if (IsGameMaterial(bytes) ? FitsMaterialLayout(bytes, a_shader == 0) : otherReader)
                g_loadBinary(a_data, a_file, a_shader);
            else
                t_refused = true;
        }

        void CreateMaterial(void* a_stream, const char* a_path, const void* a_args, RE::BSShaderData*& a_result)
        {
            t_refused = false;
            g_createMaterial(a_stream, a_path, a_args, a_result);
            if (!t_refused)
                return;
            g_destroyMaterial(a_result);
            if (FirstReport(std::string{ "material " } + Text(a_path)))
                spdlog::warn("broken files: the material '{}' is cut off or not made for Fallout 4; it counts as missing", Text(a_path));
        }

        // The game answers "loaded" for a file that gave no material. One caller then puts blank settings and no textures on the
        // model, another reads the material without a look. All three let go of the entry and keep the model's own look on
        // "missing".
        std::uint32_t DemandMaterial(const char* a_path, MaterialEntry** a_entry, bool a_reload)
        {
            constexpr std::uint32_t kMissing = 1;
            const auto error = g_demandMaterial(a_path, a_entry, a_reload);
            return !error && *a_entry && !(*a_entry)->data ? kMissing : error;
        }

        void InstallMaterials(bool a_og)
        {
            const auto create = Address(RE::ID::BSMaterialDB::DBTraits::Create);
            const auto demand = Address(ids::DemandMaterialEntry);
            const auto load = Address(RE::ID::BSShaderData::LoadBinary);
            const auto site = create + (a_og ? ids::kLoadBinaryCallOg : ids::kLoadBinaryCallAe);
            if (!VerifySite("broken files, materials", create, a_og ? kCreateEntryOg : kCreateEntryAe) ||
                !VerifySite("broken files, materials", demand, a_og ? kDemandEntryOg : kDemandEntryAe) || !Calls(site, load))
                return;
            g_loadBinary = reinterpret_cast<LoadBinary_t>(load);
            g_destroyMaterial = reinterpret_cast<DestroyMaterial_t>(Address(ids::DestroyMaterial));
            const std::array hooks{
                fusionframework::hooks::Hook{ create, reinterpret_cast<void*>(&CreateMaterial), reinterpret_cast<void**>(&g_createMaterial) },
                fusionframework::hooks::Hook{ demand, reinterpret_cast<void*>(&DemandMaterial), reinterpret_cast<void**>(&g_demandMaterial) },
            };
            if (fusionframework::hooks::Install(hooks, "broken files, materials"))
                g_trampoline.write_call<5>(site, &LoadBinary);
        }

        // ---- Meshes marked as skinned without a skin ----

        constexpr std::array<std::uint8_t, 24> kRecordEntry{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56,
            0x41, 0x57, 0x48, 0x83, 0xEC, 0x60, 0x48, 0x8B, 0x02, 0x48 };

        using RecordDraw_t = void* (*)(RE::BSShader*, const RE::BSShader::BuildCommandBufferParam*);
        RecordDraw_t g_recordDraw = nullptr;

        void ReportSkin(const RE::BSGeometry& a_geometry)
        {
            const auto* ref = RE::TESObjectREFR::FindReferenceFor3D(&a_geometry);
            const auto* base = ref ? ref->GetObjectReference() : nullptr;
            const auto* file = base ? base->GetFile() : nullptr;
            const auto id = base ? base->GetFormID() : 0;
            if (FirstReport(std::format("skin {} {:08X}", a_geometry.name.c_str(), id)))
                spdlog::warn("broken files: the shape '{}' (object {:08X} of {}) is marked as skinned but has no skin; it is drawn without a "
                             "recorded draw", a_geometry.name.c_str(), id, file ? file->filename : "no plugin");
        }

        // Runs when a shape's draw is recorded, not every frame. Null is the game's own answer for a draw it does not record,
        // and it then draws the shape the ordinary way, also right when the skin comes later.
        void* RecordDraw(RE::BSShader* a_shader, const RE::BSShader::BuildCommandBufferParam* a_draw)
        {
            const auto& geometry = *a_draw->geometry;
            const auto bones = geometry.skinInstance ? geometry.skinInstance->rawBones.size() : 0;
            const auto* property = static_cast<const RE::BSShaderProperty*>(geometry.properties[1].get());
            const bool skinned = property && property->flags.any(RE::BSShaderProperty::EShaderPropertyFlag::kSkinned);
            if (CanRecordDraw(skinned, bones, a_draw->vertexRegisters, a_shader->shaderType))
                return g_recordDraw(a_shader, a_draw);
            ReportSkin(geometry);
            return nullptr;
        }

        void InstallSkins()
        {
            const auto record = Address(RE::ID::BSShader::BuildCommandBuffer);
            if (VerifySite("broken files, skins", record, kRecordEntry))
                fusionframework::hooks::Install(
                    { record, reinterpret_cast<void*>(&RecordDraw), reinterpret_cast<void**>(&g_recordDraw) }, "broken files, skins");
        }

        // ---- Thunder with a frequency of zero ----

        void InstallThunder(bool a_og)
        {
            const auto site = Address(ids::UpdateSkySound) + (a_og ? ids::kThunderChanceOg : ids::kThunderChanceAe);
            if (!VerifySite("broken files, thunder", site, kThunderChance))
                return;
            const auto code = ThunderStub(site + kThunderPatch);
            auto* stub = static_cast<std::uint8_t*>(g_trampoline.allocate(code.size()));
            std::memcpy(stub, code.data(), code.size());
            g_trampoline.write_jmp<5>(site, reinterpret_cast<std::uintptr_t>(stub));
            g_thunder = true;
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("broken files");
        if (!og)
            return;
        g_trampoline.create(256);
        InstallModels(*og);
        InstallNames();
        InstallMaterials(*og);
        InstallSkins();
        InstallBones();
        InstallThunder(*og);
        spdlog::info("broken files installed: missing models, damaged meshes and materials, and thunder set to zero no longer crash the game");
    }

    void LogSilentThunder()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!g_thunder || !data)
            return;
        for (auto* weather : data->GetFormArray<RE::TESWeather>()) {
            if (!weather || weather->weatherData[std::to_underlying(RE::TESWeather::WeatherData::kThunderFreq)])
                continue;
            for (const auto* sound : weather->soundList) {
                if (!sound || sound->type != RE::TESWeather::SoundType::kThunder)
                    continue;
                // The last plugin that changes the weather, whose data the game uses.
                const auto* file = weather->GetFile();
                spdlog::warn("broken files: weather {:08X} of {} has thunder sounds but a lightning frequency of zero; its thunder stays silent",
                    weather->GetFormID(), file ? file->filename : "no plugin");
                break;
            }
        }
    }
}
