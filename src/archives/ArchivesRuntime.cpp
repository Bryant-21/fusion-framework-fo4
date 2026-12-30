#include "fusionframework/Game.h"
#include "fusionframework/Archives.h"
#include "fusionframework/Hooks.h"
#include "ArchiveSettings.h"
#include "Lz4Inflate.h"
#include "../fixes/PatchRuntime.h"
#include "../GameIDs.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <new>
#include <shared_mutex>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Starfield-format (v3, LZ4) BA2 and Skyrim SE (v105, LZ4) BSA archives. Derivations (redb, OG 1.10.163 /
// AE 1.11.221 + 1.11.240):
// - BSResource::Archive2::Register reads the magic. For "BTDX" it reads the 24-byte header with a DataLoader and
//   notifies BSTEventSource<RegisteredEvent>; OG rejects version > 1 there, AE accepts <= 8 and reads the v2/v3
//   extension as records. The sinks (Archive2::Index for GNRL, BSTextureStreamer::Manager for DX10) read the records
//   from the same loader and keep event.Reader.spStream as the data file.
// - For "BSA\0" it calls Manager::RegisterBSA, which builds a BSALoader from the stream (v104 layout: 16-byte folder
//   records), inserts one index entry per file (packed = size when the archive is compressed, else unpacked = size;
//   per-file compression bit 30 is ignored) and adds the stream as the data file.
// - Archive entries open as Archive2::ReaderStream; a packed entry gets the "standard" flag and streams through zlib
//   in DoRead (a BSA entry reads its u32 size first, and skips an embedded name). Ours are decoded whole at DoOpen
//   and served from memory.
// - Every DX10 chunk decode (async preload and sync load) goes through BSTextureStreamer::ReadMipsToTexture. The sink
//   reads the chunk table raw, but the index stores and copies entries without their padding (see ChunkCodecIndex),
//   so our chunks are recognised by their fields.
namespace fusionframework::archives
{
	namespace
	{
		namespace gid = fusionframework::ids::Archives;

		using ErrorCode = std::uint32_t;
		constexpr ErrorCode kNone = 0;
		constexpr ErrorCode kFileError = 3;
		constexpr ErrorCode kMemoryError = 5;

		// BSResource::Stream vtable slots, the same on every runtime.
		constexpr std::size_t kSlotDoClose = 2;
		constexpr std::size_t kSlotDoRead = 6;
		constexpr std::size_t kSlotDoReadAt = 7;
		constexpr std::size_t kSlotDoSeek = 9;
		constexpr std::size_t kStreamSlots = 20;
		// BSResource::StreamBase::uiTotalSize: a u32 on OG, a u64 on NG/AE (redb DoOpen's BSA size lambda).
		constexpr std::size_t kStreamTotalSize = 0x08;

		// Archive2::ReaderStream fields after spSource (same order on every runtime).
		constexpr std::size_t kReaderContext = 0x08;
		constexpr std::size_t kReaderStartOffset = 0x10;
		constexpr std::size_t kReaderCurrent = 0x20;
		constexpr std::size_t kReaderCompressed = 0x24;
		constexpr std::size_t kReaderUncompressed = 0x28;
		constexpr std::size_t kReaderFlags = 0x2C;

		// RegisteredEvent and DataReader::DataLoader, the same on OG and AE.
		constexpr std::size_t kEventLoader = 0x08;
		constexpr std::size_t kLoaderBuffer = 0x00;
		constexpr std::size_t kLoaderPosition = 0x18;
		constexpr std::size_t kLoaderBufferPos = 0x20;
		constexpr std::size_t kLoaderBufferEnd = 0x28;
		constexpr std::size_t kLoaderBufferCapacity = 0x100000;

		// Archive2::BSALoader (0x68 bytes: BSArchiveHeader, pDirectories, two AutoScrapBuffers, the parsed arrays and the
		// error), the same on OG and AE (the AE ctor stores at the same offsets).
		constexpr std::size_t kBsaLoaderDirectories = 0x28;
		constexpr std::size_t kBsaLoaderEntryBuffer = 0x30;
		constexpr std::size_t kBsaLoaderDataBuffer = 0x38;
		constexpr std::size_t kBsaLoaderFolders = 0x40;
		constexpr std::size_t kBsaLoaderFolderNames = 0x48;
		constexpr std::size_t kBsaLoaderFileNames = 0x50;
		constexpr std::size_t kBsaLoaderFiles = 0x58;
		constexpr std::size_t kBsaLoaderError = 0x60;
		// An index bigger than this is refused rather than read (a v105 index is ~40 bytes per file).
		constexpr std::uint64_t kMaxBsaIndexBytes = 256ull << 20;

		// BSTextureStreamer::Stream / ReadState / PreloadState, the same on OG and AE.
		constexpr std::size_t kTexChunks = 0x08;
		constexpr std::size_t kTexPreload = 0x18;
		constexpr std::size_t kTexRead = 0x20;
		constexpr std::size_t kTexCurrentChunk = 0x44;
		constexpr std::size_t kTexFirstChunk = 0x4C;
		constexpr std::size_t kTexLastChunk = 0x50;
		constexpr std::size_t kPreloadInput = 0x00;
		constexpr std::size_t kPreloadCursor = 0x08;
		constexpr std::size_t kReadStateStream = 0x10;
		constexpr std::size_t kChunkSize = 24;
		constexpr std::size_t kChunkOffset = 0;
		constexpr std::size_t kChunkPacked = 8;
		constexpr std::size_t kChunkUnpacked = 12;

		template <class T>
		T& At(void* a_base, std::size_t a_offset) noexcept
		{
			return *reinterpret_cast<T*>(static_cast<std::byte*>(a_base) + a_offset);
		}

		// Per-thread decode scratch is reused, but a buffer one big file or chunk grew past this is freed when the decode
		// ends, so each loader thread does not keep its largest decode allocated for the rest of the session.
		constexpr std::size_t kScratchKeepBytes = std::size_t{ 4 } << 20;

		struct ScratchTrim
		{
			std::vector<std::byte>& buffer;

			~ScratchTrim()
			{
				if (buffer.capacity() > kScratchKeepBytes) {
					std::vector<std::byte>{}.swap(buffer);
				}
			}
		};

		struct Layout
		{
			bool og = false;
			std::size_t source = 0;
			std::uint32_t standardFlag = 0;
			std::uint32_t platformFlag = 0;
			std::uint32_t embeddedNameFlag = 0;
		};
		Layout g_layout;

		using Notify_t = void (*)(void*, void*);
		using GetData_t = ErrorCode (*)(void*, void*, void*, std::size_t);
		using DoOpen_t = ErrorCode (*)(void*);
		using DoReadAt_t = ErrorCode (*)(void*, void*, std::uint64_t, std::uint64_t, std::uint64_t*);
		using ReadMips_t = bool (*)(void*, std::byte*);
		using BsaLoader_t = void* (*)(void*, void* const*, bool);
		using ScrapBuffer_t = void* (*)(void*, std::uint64_t, std::uint64_t);

		Notify_t g_notify = nullptr;
		GetData_t g_getData = nullptr;
		DoOpen_t g_doOpen = nullptr;
		ReadMips_t g_readMips = nullptr;
		BsaLoader_t g_bsaLoader = nullptr;
		ScrapBuffer_t g_scrapBuffer = nullptr;
		std::uintptr_t g_doOpenAddress = 0;

		struct BsaArchive
		{
			bool compressed = false;
			bool embeddedNames = false;
			std::vector<std::pair<std::uint32_t, std::uint32_t>> files;  // (data offset, size field), by offset
		};
		struct BsaFile
		{
			bool compressed = false;
			bool embeddedName = false;
			std::uint32_t stored = 0;
		};

		std::shared_mutex g_lock;
		// Our archives' data file streams, kept for the session. Unbounded: the game's own archive limit was raised.
		std::unordered_set<void*> g_lz4Sources;
		std::unordered_map<void*, BsaArchive> g_bsaSources;
		ChunkCodecIndex g_lz4Chunks;
		std::atomic<bool> g_anyLz4{ false };
		std::atomic<bool> g_anyBsa{ false };

		std::atomic<std::uint32_t> g_warnings{ 0 };
		bool Warn() noexcept { return g_warnings.fetch_add(1, std::memory_order_relaxed) < 32; }

		bool IsLz4Source(void* a_stream) noexcept
		{
			if (!g_anyLz4.load(std::memory_order_acquire)) {
				return false;
			}
			std::shared_lock lock(g_lock);
			return g_lz4Sources.contains(a_stream);
		}

		std::optional<BsaFile> FindBsaFile(void* a_stream, std::uint64_t a_offset) noexcept
		{
			if (!g_anyBsa.load(std::memory_order_acquire) || a_offset > 0xFFFFFFFF) {
				return std::nullopt;
			}
			std::shared_lock lock(g_lock);
			const auto archive = g_bsaSources.find(a_stream);
			if (archive == g_bsaSources.end()) {
				return std::nullopt;
			}
			const auto& files = archive->second.files;
			const auto offset = static_cast<std::uint32_t>(a_offset);
			const auto it = std::lower_bound(files.begin(), files.end(), offset, [](const auto& f, std::uint32_t o) { return f.first < o; });
			if (it == files.end() || it->first != offset) {
				return std::nullopt;
			}
			const bool toggled = it->second & kBsaToggleCompression;
			return BsaFile{ archive->second.compressed != toggled, archive->second.embeddedNames, it->second & kBsaSizeMask };
		}

		ErrorCode ReadAt(void* a_stream, void* a_buffer, std::uint64_t a_bytes, std::uint64_t a_pos)
		{
			const auto readAt = reinterpret_cast<DoReadAt_t>((*static_cast<void***>(a_stream))[kSlotDoReadAt]);
			std::uint64_t read = 0;
			const auto result = readAt(a_stream, a_buffer, a_bytes, a_pos, &read);
			return result != kNone ? result : read == a_bytes ? kNone : kFileError;
		}

		void NotifyHook(void* a_source, void* a_event)
		{
			void* loader = At<void*>(a_event, kEventLoader);
			auto*& buffer = At<std::byte*>(loader, kLoaderBuffer);
			auto& bufferPos = At<std::uint64_t>(loader, kLoaderBufferPos);
			auto& bufferEnd = At<std::uint64_t>(loader, kLoaderBufferEnd);
			// Register has read exactly the 24-byte header from a buffer filled at file offset 0.
			if (!buffer || bufferPos != kBaseHeaderSize || At<std::uint64_t>(loader, kLoaderPosition) != bufferEnd) {
				return g_notify(a_source, a_event);
			}
			const std::span<const std::byte> head(buffer, static_cast<std::size_t>(bufferEnd));
			const auto plan = PlanRegistration(head);
			if (!plan) {
				return g_notify(a_source, a_event);
			}
			const auto header = *ParseHeader(head);
			std::array<std::byte, 16> skipped{};
			if (g_getData(loader, a_event, skipped.data(), plan->skip) != kNone) {
				spdlog::warn("[Archives] cannot read a v{} archive header; it is left to the game", header.version);
				return g_notify(a_source, a_event);
			}
			if (!plan->lz4) {
				return g_notify(a_source, a_event);
			}
			{
				std::unique_lock lock(g_lock);
				g_lz4Sources.insert(At<void*>(a_event, 0));
			}
			g_anyLz4.store(true, std::memory_order_release);
			if (header.format != kFormatDx10) {
				return g_notify(a_source, a_event);
			}

			// The texture sink copies the chunk table raw; hand it records whose chunks carry our tag.
			std::vector<std::byte> records;
			for (std::uint32_t i = 0; i < header.fileCount; ++i) {
				const auto start = records.size();
				records.resize(start + 24);
				if (g_getData(loader, a_event, records.data() + start, 24) != kNone) {
					break;
				}
				const std::size_t chunks = static_cast<std::size_t>(records[start + 13]) * kChunkSize;
				records.resize(start + 24 + chunks);
				if (chunks && g_getData(loader, a_event, records.data() + start + 24, chunks) != kNone) {
					break;
				}
			}
			const auto size = Dx10RecordsSize(records, header.fileCount);
			if (!size || *size != records.size() || !TagDx10Records(records, header.fileCount)) {
				// The loader is past part of the records now; the sinks would misread the rest.
				spdlog::warn("[Archives] a DX10 LZ4 archive's records are truncated; it is not registered");
				return;
			}
			{
				std::unique_lock lock(g_lock);
				g_lz4Chunks.Add(records, header.fileCount);
			}
			// The loader refills its buffer in 1 MB reads, so ours must hold one too.
			records.resize(std::max(records.size(), kLoaderBufferCapacity));
			const auto saved = std::tuple{ buffer, bufferPos, bufferEnd };
			buffer = records.data();
			bufferPos = 0;
			bufferEnd = *size;
			g_notify(a_source, a_event);
			std::tie(buffer, bufferPos, bufferEnd) = saved;
		}

		// BSA registration: a v105 index laid out as BSALoader's v104 one.
		void* ScrapCopy(void* a_buffer, std::initializer_list<std::span<const std::byte>> a_parts)
		{
			std::size_t size = 0;
			for (const auto& part : a_parts) {
				size += part.size();
			}
			g_scrapBuffer(a_buffer, size, 8);
			auto* out = *static_cast<std::byte**>(a_buffer);
			for (const auto& part : a_parts) {
				std::memcpy(out, part.data(), part.size());
				out += part.size();
			}
			return *static_cast<void**>(a_buffer);
		}

		template <class T>
		std::span<const std::byte> Bytes(const std::vector<T>& a_values) noexcept
		{
			return std::as_bytes(std::span(a_values));
		}

		void* BsaLoaderHook(void* a_this, void* const* a_stream, bool a_stringsOnly)
		{
			void* stream = a_stream ? *a_stream : nullptr;
			std::array<std::byte, kBsaHeaderSize> head{};
			if (!stream || ReadAt(stream, head.data(), head.size(), 0) != kNone) {
				return g_bsaLoader(a_this, a_stream, a_stringsOnly);
			}
			const auto header = ParseBsaHeader(head);
			if (!header) {
				return g_bsaLoader(a_this, a_stream, a_stringsOnly);
			}
			// v105 from here: the game's reader would take its 24-byte folder records for 16-byte ones, so it never runs.
			std::optional<BsaIndex> index;
			if (header->indexSize <= kMaxBsaIndexBytes) {
				std::vector<std::byte> bytes(static_cast<std::size_t>(header->indexSize));
				if (ReadAt(stream, bytes.data(), bytes.size(), 0) == kNone) {
					index = ParseBsaIndex(bytes);
				}
			}
			std::memset(a_this, 0, kBsaLoaderError + 4);
			if (!index) {
				new (&At<std::byte>(a_this, kBsaLoaderEntryBuffer)) RE::MemoryManager::AutoScrapBuffer();
				new (&At<std::byte>(a_this, kBsaLoaderDataBuffer)) RE::MemoryManager::AutoScrapBuffer();
				At<ErrorCode>(a_this, kBsaLoaderError) = kFileError;
				spdlog::warn("[Archives] a v105 BSA ({} folders, {} files) has no readable name index; it is not registered",
					header->folderCount, header->fileCount);
				return a_this;
			}
			std::memcpy(a_this, index->header.data(), kBsaHeaderSize);
			At<void*>(a_this, kBsaLoaderDirectories) = nullptr;
			At<void*>(a_this, kBsaLoaderFolders) = ScrapCopy(&At<std::byte>(a_this, kBsaLoaderEntryBuffer), { Bytes(index->folders) });
			auto* data = static_cast<char*>(ScrapCopy(&At<std::byte>(a_this, kBsaLoaderDataBuffer),
				{ Bytes(index->folderNames), Bytes(index->fileNames), Bytes(index->files) }));
			At<char*>(a_this, kBsaLoaderFolderNames) = data;
			At<char*>(a_this, kBsaLoaderFileNames) = data + index->folderNames.size();
			At<char*>(a_this, kBsaLoaderFiles) = data + index->folderNames.size() + index->fileNames.size();
			At<ErrorCode>(a_this, kBsaLoaderError) = kNone;
			if (a_stringsOnly) {
				return a_this;
			}

			BsaArchive archive{ (header->flags & kBsaCompressed) != 0, (header->flags & kBsaEmbeddedNames) != 0, {} };
			archive.files.reserve(index->fileCount);
			for (std::size_t i = 0; i < index->fileCount; ++i) {
				std::uint32_t size = 0;
				std::uint32_t offset = 0;
				std::memcpy(&size, index->files.data() + i * 16 + 8, 4);
				std::memcpy(&offset, index->files.data() + i * 16 + 12, 4);
				archive.files.emplace_back(offset & 0x7FFFFFFF, size);  // RegisterBSA masks the offset the same way
			}
			std::ranges::sort(archive.files);
			{
				std::unique_lock lock(g_lock);
				g_bsaSources[stream] = std::move(archive);
			}
			g_anyBsa.store(true, std::memory_order_release);
			return a_this;
		}

		std::array<void*, kStreamSlots + 1> g_memoryVtable{};
		void** g_vanillaVtable = nullptr;
		std::once_flag g_vtableOnce;

		void* Fields(void* a_reader) noexcept { return static_cast<std::byte*>(a_reader) + g_layout.source; }

		ErrorCode MemoryDoRead(void* a_this, void* a_buffer, std::uint64_t a_bytes, std::uint64_t* a_read)
		{
			auto* f = Fields(a_this);
			const auto current = At<std::uint32_t>(f, kReaderCurrent);
			const auto size = At<std::uint32_t>(f, kReaderUncompressed);
			const auto count = current >= size ? 0 : static_cast<std::uint32_t>(std::min<std::uint64_t>(a_bytes, size - current));
			if (count) {
				std::memcpy(a_buffer, At<std::byte*>(f, kReaderContext) + current, count);
			}
			At<std::uint32_t>(f, kReaderCurrent) = current + count;
			*a_read = count;
			return kNone;
		}

		ErrorCode MemoryDoSeek(void* a_this, std::int64_t a_offset, std::uint32_t a_mode, std::uint64_t* a_pos)
		{
			auto* f = Fields(a_this);
			const std::int64_t size = At<std::uint32_t>(f, kReaderUncompressed);
			const std::int64_t current = At<std::uint32_t>(f, kReaderCurrent);
			const std::int64_t target = a_mode == 0 ? a_offset : a_mode == 1 ? current + a_offset : size + a_offset;
			const auto clamped = static_cast<std::uint32_t>(std::clamp<std::int64_t>(target, 0, size));
			At<std::uint32_t>(f, kReaderCurrent) = clamped;
			*a_pos = clamped;
			return kNone;
		}

		void Release(void* a_this) noexcept
		{
			auto* f = Fields(a_this);
			delete[] At<std::byte*>(f, kReaderContext);
			At<std::byte*>(f, kReaderContext) = nullptr;
		}

		// As the game's close: the context goes and the stream is left unflagged.
		void MemoryDoClose(void* a_this)
		{
			Release(a_this);
			At<std::uint32_t>(Fields(a_this), kReaderFlags) &= ~(g_layout.standardFlag | g_layout.platformFlag);
			*static_cast<void***>(a_this) = g_vanillaVtable;
		}

		// One BTDX LZ4 file: a raw block of `packed` bytes that fills `unpacked`.
		ErrorCode DecodeLz4File(void* a_source, std::uint64_t a_start, std::uint32_t a_packed, std::uint32_t a_unpacked,
			std::vector<std::byte>& a_input, std::byte*& a_output)
		{
			a_input.resize(a_packed);
			if (const auto result = ReadAt(a_source, a_input.data(), a_packed, a_start); result != kNone) {
				return result;
			}
			a_output = new (std::nothrow) std::byte[a_unpacked];
			if (!a_output) {
				return kMemoryError;
			}
			if (!Lz4DecompressBlock(a_input, { a_output, a_unpacked })) {
				delete[] a_output;
				spdlog::warn("[Archives] an LZ4 file ({} -> {} bytes) does not decode; the read fails", a_packed, a_unpacked);
				return kFileError;
			}
			return kNone;
		}

		// One BSA v105 file: its stored bytes past an embedded name, and for a compressed file its size and LZ4 frame.
		ErrorCode DecodeBsaFile(void* a_source, std::uint64_t a_start, const BsaFile& a_file, std::vector<std::byte>& a_input,
			std::byte*& a_output, std::uint32_t& a_size)
		{
			a_input.resize(a_file.stored);
			if (const auto result = ReadAt(a_source, a_input.data(), a_file.stored, a_start); result != kNone) {
				return result;
			}
			const auto payload = LocateBsaPayload(a_input, a_file.embeddedName, a_file.compressed);
			if (!payload) {
				if (Warn()) {
					spdlog::warn("[Archives] a BSA file ({} bytes at {}) is shorter than its header; the read fails", a_file.stored, a_start);
				}
				return kFileError;
			}
			a_output = new (std::nothrow) std::byte[payload->unpacked];
			if (!a_output) {
				return kMemoryError;
			}
			const auto src = std::span<const std::byte>(a_input).subspan(payload->offset, payload->size);
			if (!a_file.compressed) {
				std::memcpy(a_output, src.data(), src.size());
			} else if (!Lz4DecompressFrame(src, { a_output, payload->unpacked })) {
				delete[] a_output;
				if (Warn()) {
					spdlog::warn("[Archives] a BSA LZ4 file ({} -> {} bytes) does not decode; the read fails", payload->size, payload->unpacked);
				}
				return kFileError;
			}
			a_size = payload->unpacked;
			return kNone;
		}

		ErrorCode DoOpenHook(void* a_this)
		{
			if (!g_anyLz4.load(std::memory_order_acquire) && !g_anyBsa.load(std::memory_order_acquire)) {
				return g_doOpen(a_this);
			}
			auto* f = Fields(a_this);
			const auto flags = At<std::uint32_t>(f, kReaderFlags);
			void* source = At<void*>(f, 0);
			const auto start = At<std::uint64_t>(f, kReaderStartOffset);
			const auto packed = At<std::uint32_t>(f, kReaderCompressed);
			const auto unpacked = At<std::uint32_t>(f, kReaderUncompressed);
			const bool standard = flags & g_layout.standardFlag;
			const auto bsa = source ? FindBsaFile(source, start) : std::nullopt;
			// A BSA file the game reads right (stored, as the archive flag says) stays the game's.
			const bool ours = bsa ? bsa->compressed || standard :
			                        standard && !(flags & g_layout.embeddedNameFlag) && packed && unpacked && source && IsLz4Source(source);
			if (!ours) {
				return g_doOpen(a_this);
			}
			auto** vtable = *static_cast<void***>(a_this);
			if (vtable == g_memoryVtable.data() + 1) {
				// A reopen: back to the game's vtable until the new buffer exists, so a failed decode below does not
				// leave MemoryDoRead reading from the freed (null) context.
				Release(a_this);
				*static_cast<void***>(a_this) = g_vanillaVtable;
			} else if (reinterpret_cast<std::uintptr_t>(vtable[1]) != g_doOpenAddress) {
				return g_doOpen(a_this);
			}
			std::call_once(g_vtableOnce, [vtable] {
				g_vanillaVtable = vtable;
				std::copy_n(vtable - 1, g_memoryVtable.size(), g_memoryVtable.begin());  // [0] = RTTI locator
				g_memoryVtable[1 + kSlotDoClose] = reinterpret_cast<void*>(&MemoryDoClose);
				g_memoryVtable[1 + kSlotDoRead] = reinterpret_cast<void*>(&MemoryDoRead);
				g_memoryVtable[1 + kSlotDoSeek] = reinterpret_cast<void*>(&MemoryDoSeek);
			});

			At<std::uint32_t>(f, kReaderCurrent) = 0;
			thread_local std::vector<std::byte> input;
			const ScratchTrim trimInput{ input };
			std::byte* output = nullptr;
			std::uint32_t size = unpacked;
			const auto result = bsa ? DecodeBsaFile(source, start, *bsa, input, output, size) :
			                          DecodeLz4File(source, start, packed, unpacked, input, output);
			if (result != kNone) {
				return result;
			}
			At<std::byte*>(f, kReaderContext) = output;
			At<std::uint32_t>(f, kReaderUncompressed) = size;
			if (g_layout.og) {
				At<std::uint32_t>(a_this, kStreamTotalSize) = size;
			} else {
				At<std::uint64_t>(a_this, kStreamTotalSize) = size;
			}
			*static_cast<void***>(a_this) = g_memoryVtable.data() + 1;
			return kNone;
		}

		// ---- DX10: LZ4-archive chunks decoded by us -------------------------------------

		bool ReadMipsHook(void* a_stream, std::byte* a_dest)
		{
			auto* chunks = At<std::byte*>(a_stream, kTexChunks);
			const auto first = At<std::uint32_t>(a_stream, kTexFirstChunk);
			const auto last = At<std::uint32_t>(a_stream, kTexLastChunk);
			if (!chunks || first > last || last > 0xFF || !g_anyLz4.load(std::memory_order_acquire)) {
				return g_readMips(a_stream, a_dest);
			}
			void* preload = At<void*>(a_stream, kTexPreload);
			void* readState = At<void*>(a_stream, kTexRead);
			// The sync path names its data file; the preload path only has the chunk entries.
			void* source = !preload && readState ? At<void*>(readState, kReadStateStream) : nullptr;
			const bool lz4Source = source && IsLz4Source(source);
			std::array<ChunkCodec, 0x100> codecs{};
			std::uint32_t found = 0;
			{
				std::shared_lock lock(g_lock);
				for (std::uint32_t c = first; c <= last; ++c) {
					auto* chunk = chunks + c * kChunkSize;
					const auto codec = g_lz4Chunks.Find(At<std::uint64_t>(chunk, kChunkOffset), At<std::uint32_t>(chunk, kChunkPacked),
						At<std::uint32_t>(chunk, kChunkUnpacked));
					codecs[c] = codec.value_or(ChunkCodec::Engine);
					found += codec.has_value();
				}
			}
			if (found != last - first + 1 || (source && !lz4Source)) {
				if ((found || lz4Source) && Warn()) {
					spdlog::warn("[Archives] a texture's chunks {}..{} are {} of {} known LZ4 chunks{}; the game decodes it",
						first, last, found, last - first + 1, lz4Source ? " in an LZ4 archive" : "");
				}
				return g_readMips(a_stream, a_dest);
			}
			if (!preload && !readState) {
				if (Warn()) {
					spdlog::warn("[Archives] an LZ4 texture read has neither preloaded input nor a read state; it fails");
				}
				return false;
			}
			for (std::uint32_t c = 0; c < first; ++c) {
				a_dest += At<std::uint32_t>(chunks + c * kChunkSize, kChunkUnpacked);
			}
			// The destination can be write-combined upload memory: decode elsewhere, then copy once.
			thread_local std::vector<std::byte> input;
			thread_local std::vector<std::byte> output;
			const ScratchTrim trimInput{ input };
			const ScratchTrim trimOutput{ output };
			const std::byte* preloaded = preload ? At<const std::byte*>(preload, kPreloadInput) : nullptr;
			for (std::uint32_t c = first; c <= last; ++c) {
				auto* chunk = chunks + c * kChunkSize;
				const auto packed = At<std::uint32_t>(chunk, kChunkPacked);
				const auto unpacked = At<std::uint32_t>(chunk, kChunkUnpacked);
				std::span<const std::byte> src;
				if (preloaded) {
					src = { preloaded, packed };
					preloaded += packed;
				} else {
					input.resize(packed);
					if (const auto result = ReadAt(source, input.data(), packed, At<std::uint64_t>(chunk, kChunkOffset)); result != kNone) {
						if (Warn()) {
							spdlog::warn("[Archives] an LZ4 texture chunk ({} bytes) cannot be read (error {}); it fails", packed, result);
						}
						return false;
					}
					src = input;
				}
				output.resize(unpacked);
				if (!DecodeChunk(codecs[c], src, output)) {
					if (Warn()) {
						spdlog::warn("[Archives] an LZ4 texture chunk ({} -> {} bytes) does not decode; it fails", packed, unpacked);
					}
					return false;
				}
				std::memcpy(a_dest, output.data(), unpacked);
				a_dest += unpacked;
				At<std::uint32_t>(a_stream, kTexCurrentChunk) = c;
			}
			// The game's preload loop ends one past the last chunk, its read loop on it.
			if (preload) {
				At<std::uint32_t>(a_stream, kTexCurrentChunk) = last + 1;
				At<const std::byte*>(preload, kPreloadCursor) = preloaded;
			}
			return true;
		}

		using Inflate_t = int (*)(InflateStream*, int);
		Inflate_t g_inflate = nullptr;

		int InflateHook(InflateStream* a_stream, int a_flush)
		{
			// Never destroyed: loader threads still inflate while the game shuts down.
			static auto& lz4 = *new Lz4Inflate;
			const auto next = [=] { return g_inflate(a_stream, a_flush); };
			return a_stream ? lz4(*a_stream, next) : next();
		}

		std::uintptr_t Address(const REL::VariantID& a_id) { return REL::Relocation<std::uintptr_t>{ a_id }.address(); }
	}

	void Install(const Settings& a_settings)
	{
		const bool starfield = a_settings.starfieldArchives;
		const bool skyrim = a_settings.skyrimArchives;
		if (!starfield && !skyrim) {
			return;
		}
		const bool og = REX::FModule::IsRuntimeOG();
		g_layout = !REX::FModule::IsRuntimeAE() ?
		               Layout{ true, gid::kReaderSourceOg, gid::kReaderStandardFlagOg, gid::kReaderPlatformFlagOg, gid::kReaderEmbeddedNameFlagOg } :
		               Layout{ false, gid::kReaderSourceAe, gid::kReaderStandardFlagAe, gid::kReaderPlatformFlagAe, gid::kReaderEmbeddedNameFlagAe };
		g_doOpenAddress = RE::ID::BSResource_Archive2_ReaderStream::DoOpen.address();

		constexpr std::array<std::uint8_t, 8> doOpenOg{ 0x40, 0x53, 0x55, 0x57, 0x48, 0x83, 0xEC, 0x30 };
		constexpr std::array<std::uint8_t, 8> doOpenNgAe{ 0x40, 0x53, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x30 };
		using fusionfixes::VerifySite;
		bool known = VerifySite("[Archives] ReaderStream::DoOpen", g_doOpenAddress, og ? std::span<const std::uint8_t>(doOpenOg) : doOpenNgAe);
		std::vector<hooks::Hook> list{ { g_doOpenAddress, reinterpret_cast<void*>(&DoOpenHook), reinterpret_cast<void**>(&g_doOpen) } };

		constexpr std::uint8_t kVersion3 = 3;
		std::uintptr_t gate = 0;
		if (starfield) {
			const auto notify = Address(gid::Notify);
			const auto readMips = Address(gid::ReadMipsToTexture);
			g_getData = reinterpret_cast<GetData_t>(Address(gid::DataLoaderGetData));
			constexpr std::array<std::uint8_t, 8> notifyOg{ 0x48, 0x89, 0x54, 0x24, 0x10, 0x57, 0x41, 0x54 };
			constexpr std::array<std::uint8_t, 10> notifyNgAe{ 0x48, 0x8B, 0xC4, 0x57, 0x41, 0x54, 0x48, 0x83, 0xEC, 0x58 };
			constexpr std::array<std::uint8_t, 9> readMipsOg{ 0x48, 0x8B, 0x41, 0x18, 0x48, 0x85, 0xC0, 0x74, 0x0E };
			constexpr std::array<std::uint8_t, 9> readMipsNgAe{ 0x40, 0x53, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x20 };
			// OG Register: `cmp dword [rsp+0x74], 1; ja reject` on the header version; the immediate becomes 3.
			std::array<std::uint8_t, 7> versionGateOg{ 0x83, 0x7C, 0x24, 0x74, 0x01, 0x0F, 0x87 };
			known = VerifySite("[Archives] RegisteredEvent notify", notify, og ? std::span<const std::uint8_t>(notifyOg) : notifyNgAe) && known;
			known = VerifySite("[Archives] ReadMipsToTexture", readMips, og ? std::span<const std::uint8_t>(readMipsOg) : readMipsNgAe) && known;
			if (og) {
				gate = Address(gid::Register) + gid::kRegisterVersionGateOg;
				// Plugins that read next-gen archives on OG (BackportedBA2Support) raise the immediate themselves.
				const auto newest = reinterpret_cast<const std::uint8_t*>(gate)[4];
				const bool raised = newest >= kVersion3;
				if (raised) {
					versionGateOg[4] = newest;
				}
				known = VerifySite("[Archives] Register version check", gate, versionGateOg) && known;
				if (raised) {
					gate = 0;
				}
			}
			list.emplace_back(notify, reinterpret_cast<void*>(&NotifyHook), reinterpret_cast<void**>(&g_notify));
			list.emplace_back(readMips, reinterpret_cast<void*>(&ReadMipsHook), reinterpret_cast<void**>(&g_readMips));
		}
		if (skyrim) {
			const auto loader = Address(gid::BsaLoaderCtor);
			g_scrapBuffer = reinterpret_cast<ScrapBuffer_t>(Address(RE::ID::MemoryManager::AutoScrapBuffer::ctor2));
			// `mov [rsp+18h], r8b; push rbp, rsi, rdi, r14, r15; mov rbp, rsp; sub rsp, 50h`: OG 163, AE 221 and 240.
			constexpr std::array<std::uint8_t, 19> loaderBytes{ 0x44, 0x88, 0x44, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x56,
				0x41, 0x57, 0x48, 0x8B, 0xEC, 0x48, 0x83, 0xEC, 0x50 };
			known = VerifySite("[Archives] BSALoader", loader, loaderBytes) && known;
			list.emplace_back(loader, reinterpret_cast<void*>(&BsaLoaderHook), reinterpret_cast<void**>(&g_bsaLoader));
		}
		if (!known) {
			spdlog::warn("[Archives] unexpected game code; Starfield and Skyrim archives stay unsupported");
			return;
		}
		if (!hooks::Install(list, "[Archives]")) {
			return;
		}
		if (gate) {
			if (!REL::WriteSafe(gate + 4, &kVersion3, 1)) {
				spdlog::warn("[Archives] cannot patch the archive version check; Starfield v2/v3 archives stay rejected");
			}
		}
		spdlog::info("[Archives] enabled:{}{}", starfield ? " Starfield BA2 (v2/v3, LZ4)" : "", skyrim ? " Skyrim SE BSA (v105, LZ4)" : "");
	}

	void InstallLz4Frames()
	{
		if (::GetModuleHandleW(L"FasterArchives.dll")) {
			spdlog::info("[Archives] Faster Archives is loaded; it reads the LZ4 archives");
			return;
		}
		const auto entry = RE::ID::inflate.address();
		constexpr std::array<std::uint8_t, 16> vanilla{ 0x89, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4C, 0x24, 0x08, 0x55, 0x41, 0x54,
			0x41, 0x55, 0x48, 0x8B };
		// Another plugin's inflate (Addictol's) stays in place and gets everything that is not LZ4.
		const auto owner = fusionfixes::JumpOwner(entry);
		if (owner == "none" && !fusionfixes::VerifySite("[Archives] inflate", entry, vanilla)) {
			return;
		}
		if (hooks::Install({ entry, reinterpret_cast<void*>(&InflateHook), reinterpret_cast<void**>(&g_inflate) }, "[Archives] inflate")) {
			spdlog::info("[Archives] LZ4 archives (Faster Archives) can be read; inflate was hooked before by: {}", owner);
		}
	}
}
