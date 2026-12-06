#pragma once

// Raw DDS reads from texture archives (BTDX "DX10" BA2), for any plugin that reads textures itself.
//
// BGSM v22+ materials build their own views from DDS bytes, so they read every
// texture themselves. The engine's BSResourceNiBinaryStream cannot open an
// entry of a DX10 archive (only the texture streamer can), so without this
// every packed `_d`/`_n`/`_l`/`_r` read fails and the material falls back to
// the legacy shader. This module indexes the DX10 archives and rebuilds a DDS
// file from an entry's chunks. It has no engine dependency and is host-tested.
//
// Packed chunks are zlib, Starfield v3 LZ4 blocks, or LZ4 frames (Faster Archives repacks).
//
// Archive layout (versions 1, 7 and 8; Starfield's v2/v3 put 8/12 more header bytes before the records):
//   0   'BTDX', u32 version, 'DX10', u32 fileCount, u64 nameTableOffset
//   24  fileCount records: 24-byte header + chunkCount * 24-byte chunks
//   nameTableOffset: fileCount * (u16 length + bytes), in record order

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fusionframework::archives
{
	// Lower case, backslashes, with a leading "textures\".
	[[nodiscard]] std::string NormalizeTexturePath(std::string_view path);

	// Archives the engine mounts, lowest priority first: archives that belong to
	// no plugin (the INI lists), then each plugin's "<stem> - *.ba2" in load order.
	[[nodiscard]] std::vector<std::filesystem::path> OrderTextureArchives(
		std::span<const std::filesystem::path> archivesInDataDir,
		std::span<const std::string> pluginsInLoadOrder);

	// The names in a BA2 of either kind (General or DX10) that end in `extension` (lower case, e.g. ".pbrm"), lower case
	// with backslashes. Only the header and name table are read. Empty for an unreadable or unknown file.
	[[nodiscard]] std::vector<std::string> ListArchiveEntries(
		const std::filesystem::path& archive, std::string_view extension);

	class TextureArchiveIndex
	{
	public:
		// `archives` is lowest priority first; a later archive wins a shared name.
		// Archives that are unreadable or not DX10 are skipped. Not safe against
		// concurrent readers; ReadDds and Contains are safe against each other.
		void Build(std::span<const std::filesystem::path> archives);

		[[nodiscard]] std::optional<std::vector<std::byte>> ReadDds(std::string_view path) const;
		[[nodiscard]] bool Contains(std::string_view path) const;

		[[nodiscard]] std::size_t ArchiveCount() const noexcept { return archives_.size(); }
		[[nodiscard]] std::size_t TextureCount() const noexcept { return entries_.size(); }

	private:
		struct Location
		{
			std::uint64_t recordOffset = 0;
			std::uint32_t archive = 0;
		};

		// Kept open: a menu reads several textures in one frame, and an open per
		// read cost more than the read. A Win32 handle, not a CRT stream: every Fusion DLL shares ucrtbase's
		// 512-stream table, and ~450 texture archives held as streams filled it, so every other fopen failed.
		// Reads are positioned, so concurrent readers need no lock.
		struct Archive
		{
			void* handle = nullptr;
			bool lz4 = false;  // Starfield v3: chunks are raw LZ4 blocks
			Archive() = default;
			Archive(const Archive&) = delete;
			Archive& operator=(const Archive&) = delete;
			~Archive();
		};

		bool ReadAt(std::uint32_t archive, std::uint64_t offset, std::byte* out, std::size_t size) const;

		std::vector<std::unique_ptr<Archive>> archives_;
		std::unordered_map<std::uint64_t, Location> entries_;
	};
}
