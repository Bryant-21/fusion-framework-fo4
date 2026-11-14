#pragma once

// ===========================================================================
// Other games' archive formats in Fallout 4 ([Archives] in FusionFramework.toml).
//
// Starfield BA2 (header v2/v3, LZ4 chunks): Fallout 4 reads a 24-byte header (v1/v7/v8). Starfield's v2 adds 8 bytes
// (a u64, always 1) and v3 adds those plus a u32 compression format (3 = LZ4, raw LZ4 blocks with no size prefix).
// The records that follow are the same.
//
// Skyrim SE BSA (v105, LZ4 frames): Fallout 4 still registers "BSA\0" archives through BSALoader, which reads the
// v104 layout (16-byte folder records, zlib). v105 has 24-byte folder records, and a compressed file is a u32 size
// followed by an LZ4 frame.
//
// This half has no engine dependency and is host-tested; the hooks that use it are in src/archives.
// ===========================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace fusionframework::archives
{
	inline constexpr std::size_t kBaseHeaderSize = 24;
	inline constexpr std::uint32_t kFormatGnrl = 0x4C524E47;  // "GNRL"
	inline constexpr std::uint32_t kFormatDx10 = 0x30315844;  // "DX10"
	inline constexpr std::uint32_t kCompressionLz4 = 3;

	struct Header
	{
		std::uint32_t version = 0;
		std::uint32_t format = 0;
		std::uint32_t fileCount = 0;
		std::uint64_t nameTableOffset = 0;
		std::size_t size = 0;  // bytes before the first record
		bool lz4 = false;
	};

	// Bytes a v2/v3 header adds after the 24 Fallout 4 reads; 0 for every other version.
	[[nodiscard]] std::size_t HeaderExtension(std::uint32_t version) noexcept;

	// A BTDX header of version 1, 2, 3, 7 or 8; nullopt when `bytes` is short or not one.
	[[nodiscard]] std::optional<Header> ParseHeader(std::span<const std::byte> bytes) noexcept;

	// What the registration hook does with an archive: nothing for the formats Fallout 4
	// reads itself (nullopt), else skip the header extension and, for LZ4, route its reads.
	struct Plan
	{
		std::size_t skip = 0;
		bool lz4 = false;
	};
	[[nodiscard]] std::optional<Plan> PlanRegistration(std::span<const std::byte> header) noexcept;

	// DX10 chunks of an LZ4 archive carry a tag in their padding field (0xBAADF00D on disk),
	// which the engine copies into its chunk table untouched; the texture hook reads it back.
	inline constexpr std::uint32_t kChunkTagLz4 = 0x345A4C46;  // "FLZ4"
	inline constexpr std::uint32_t kChunkTagRaw = 0x57415246;  // "FRAW": stored, packed size == 0 on disk

	enum class ChunkCodec
	{
		Engine,  // not ours: the game's zlib path
		Lz4,
		Raw
	};
	[[nodiscard]] ChunkCodec CodecForChunkTag(std::uint32_t padding) noexcept;

	// Tags every chunk of `fileCount` DX10 records (24-byte header + 24 bytes per chunk) in
	// place. A stored chunk also gets its packed size set to its unpacked size, so the engine
	// fetches the right byte count. False if `records` ends before the last record.
	[[nodiscard]] bool TagDx10Records(std::span<std::byte> records, std::uint32_t fileCount) noexcept;

	// Bytes `fileCount` DX10 records take, starting at `records`; nullopt when `records` is short.
	[[nodiscard]] std::optional<std::size_t> Dx10RecordsSize(std::span<const std::byte> records, std::uint32_t fileCount) noexcept;

	// Decodes one raw LZ4 block that must fill `dst` exactly. Every read and write is bounds-checked.
	[[nodiscard]] bool Lz4DecompressBlock(std::span<const std::byte> src, std::span<std::byte> dst) noexcept;

	// Decodes one LZ4 frame (linked or independent blocks, stored blocks; no dictionary) that must fill `dst` exactly.
	// Header, block and content checksums are skipped, not verified.
	[[nodiscard]] bool Lz4DecompressFrame(std::span<const std::byte> src, std::span<std::byte> dst) noexcept;

	[[nodiscard]] bool DecodeChunk(ChunkCodec codec, std::span<const std::byte> src, std::span<std::byte> dst) noexcept;

	// The tag does not reach every texture: the texture index stores and hands out chunk entries through
	// NativeDesc::operator=, which copies every field but the padding (redb 1.10.155/163: CursorInsertAt,
	// TryReplaceAt, GetDesc, Request). An entry that replaces a vanilla texture keeps the vanilla padding.
	// So the codec of a chunk is looked up by the fields that are copied.
	class ChunkCodecIndex
	{
	public:
		// Adds every chunk of `fileCount` records that TagDx10Records has tagged.
		void Add(std::span<const std::byte> records, std::uint32_t fileCount);
		[[nodiscard]] std::optional<ChunkCodec> Find(std::uint64_t offset, std::uint32_t packed, std::uint32_t unpacked) const noexcept;
		[[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }

	private:
		struct Entry
		{
			std::uint64_t offset = 0;  // top bit set: stored (raw)
			std::uint32_t packed = 0;
			std::uint32_t unpacked = 0;
		};
		std::vector<Entry> entries_;
	};

	// ---- Skyrim SE BSA v105 --------------------------------------------------------------------

	inline constexpr std::size_t kBsaHeaderSize = 36;
	inline constexpr std::uint32_t kBsaVersionSse = 105;
	inline constexpr std::uint32_t kBsaDirectoryNames = 0x1;
	inline constexpr std::uint32_t kBsaFileNames = 0x2;
	inline constexpr std::uint32_t kBsaCompressed = 0x4;
	inline constexpr std::uint32_t kBsaEmbeddedNames = 0x100;
	// A file's size field: bit 30 inverts the archive's compression for that file; bit 31 is unused.
	inline constexpr std::uint32_t kBsaToggleCompression = 1u << 30;
	inline constexpr std::uint32_t kBsaSizeMask = 0x3FFFFFFF;

	struct BsaHeader
	{
		std::uint32_t version = 0;
		std::uint32_t flags = 0;
		std::uint32_t folderCount = 0;
		std::uint32_t fileCount = 0;
		std::uint32_t folderNamesLength = 0;  // every folder name with its terminator, without its length byte
		std::uint32_t fileNamesLength = 0;
		// Bytes from the start of the archive to the end of the file names: all BsaIndex needs.
		std::uint64_t indexSize = 0;
	};

	// A "BSA\0" header of version 105; nullopt for any other version, or when `bytes` is short.
	[[nodiscard]] std::optional<BsaHeader> ParseBsaHeader(std::span<const std::byte> bytes) noexcept;

	// One BSA v105 index as Fallout 4's BSALoader lays out a v104 one (BSResource::Archive2::BSALoader,
	// redb 1.10.155 PDB; the same on 1.10.163 and 1.11.221/240): RegisterBSA walks it and inserts the entries.
	struct BsaIndex
	{
		std::array<std::byte, kBsaHeaderSize> header{};  // as on disk; RegisterBSA reads the flags
		std::uint32_t folderCount = 0;
		std::uint32_t fileCount = 0;
		std::vector<std::byte> folders;  // 16 per folder: u64 hash, u32 file count, u32 offset (low half)
		std::vector<char> folderNames;   // every folder name, null-terminated, in folder order
		std::vector<char> fileNames;     // every file name, null-terminated, in file order
		std::vector<std::byte> files;    // 16 per file: u64 hash, u32 size field, u32 data offset
	};

	// Parses the first `header.indexSize` bytes of a v105 archive. Nullopt unless it has folder and file names (the
	// engine asserts both), every count and name fits the block it is in, and every "folder\file" path fits MAX_PATH.
	[[nodiscard]] std::optional<BsaIndex> ParseBsaIndex(std::span<const std::byte> bytes) noexcept;

	// Where one file's payload is inside the `stored` bytes its record points at.
	struct BsaPayload
	{
		std::size_t offset = 0;     // past an embedded name and, when compressed, the u32 size
		std::size_t size = 0;       // payload bytes (an LZ4 frame when compressed)
		std::uint32_t unpacked = 0; // the file's size once read
	};
	[[nodiscard]] std::optional<BsaPayload> LocateBsaPayload(std::span<const std::byte> stored, bool embeddedName, bool compressed) noexcept;
}
