#include "fusionframework/TextureArchive.h"

#include "fusionframework/Archives.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <exception>
#include <fstream>
#include <memory>

#include <Windows.h>
#include <libdeflate.h>

namespace fusionframework::archives
{
	namespace
	{
		constexpr std::size_t kHeaderSize = 24;
		constexpr std::size_t kRecordSize = 24;
		constexpr std::size_t kChunkSize = 24;
		constexpr std::size_t kDdsHeaderSize = 4 + 124 + 20;
		constexpr std::uint64_t kMaximumTextureBytes = 256ull * 1024ull * 1024ull;

		template <class T>
		T Read(const std::byte* bytes) noexcept
		{
			T value;
			std::memcpy(&value, bytes, sizeof(T));
			return value;
		}

		template <class T>
		void Write(std::vector<std::byte>& out, std::size_t offset, T value) noexcept
		{
			std::memcpy(out.data() + offset, &value, sizeof(T));
		}

		std::uint64_t HashName(std::string_view normalized) noexcept
		{
			std::uint64_t hash = 0xCBF29CE484222325ull;
			for (const char c : normalized) {
				hash ^= static_cast<unsigned char>(c);
				hash *= 0x100000001B3ull;
			}
			return hash;
		}

		std::string Lower(std::string_view text)
		{
			std::string out(text);
			std::transform(out.begin(), out.end(), out.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return out;
		}

		bool ReadExact(std::ifstream& file, std::uint64_t offset, std::byte* out, std::size_t size)
		{
			file.seekg(static_cast<std::streamoff>(offset));
			return static_cast<bool>(file.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(size)));
		}

		// Fallout 4's v1/v7/v8 and Starfield's v2/v3 (records after a longer header, chunks optionally LZ4).
		std::optional<Header> ReadDx10Header(std::ifstream& file, std::uint64_t fileSize)
		{
			std::array<std::byte, kHeaderSize + 12> header{};
			const auto size = static_cast<std::size_t>(std::min<std::uint64_t>(fileSize, header.size()));
			if (!ReadExact(file, 0, header.data(), size)) {
				return std::nullopt;
			}
			auto parsed = ParseHeader(std::span(header).first(size));
			if (!parsed || parsed->format != kFormatDx10) {
				return std::nullopt;
			}
			return parsed;
		}
	}

	std::string NormalizeTexturePath(std::string_view path)
	{
		std::string normalized = Lower(path);
		std::replace(normalized.begin(), normalized.end(), '/', '\\');
		constexpr std::string_view prefix = "textures\\";
		if (!normalized.starts_with(prefix)) {
			normalized.insert(0, prefix);
		}
		return normalized;
	}

	std::vector<std::filesystem::path> OrderTextureArchives(
		std::span<const std::filesystem::path> archivesInDataDir,
		std::span<const std::string> pluginsInLoadOrder)
	{
		std::vector<std::string> pluginPrefixes;
		pluginPrefixes.reserve(pluginsInLoadOrder.size());
		for (const auto& plugin : pluginsInLoadOrder) {
			const auto stem = std::string_view(plugin).substr(0, std::string_view(plugin).rfind('.'));
			pluginPrefixes.push_back(Lower(stem) + " - ");
		}

		std::vector<std::pair<std::size_t, std::filesystem::path>> ranked;
		for (const auto& archive : archivesInDataDir) {
			// UTF-8: path::string() throws on a name the ANSI code page cannot hold.
			const auto utf8 = archive.filename().u8string();
			const auto name = Lower(std::string_view(reinterpret_cast<const char*>(utf8.data()), utf8.size()));
			std::size_t rank = 0;
			for (std::size_t i = 0; i < pluginPrefixes.size(); ++i) {
				if (name.starts_with(pluginPrefixes[i])) {
					rank = i + 1;
				}
			}
			ranked.emplace_back(rank, archive);
		}
		std::stable_sort(ranked.begin(), ranked.end(),
			[](const auto& lhs, const auto& rhs) { return lhs.first < rhs.first; });

		std::vector<std::filesystem::path> ordered;
		ordered.reserve(ranked.size());
		for (auto& [rank, archive] : ranked) {
			ordered.push_back(std::move(archive));
		}
		return ordered;
	}

	std::vector<std::string> ListArchiveEntries(const std::filesystem::path& archive, std::string_view extension)
	try {
		std::ifstream file(archive, std::ios::binary | std::ios::ate);
		if (!file) {
			return {};
		}
		const auto fileSize = static_cast<std::uint64_t>(file.tellg());
		std::array<std::byte, kHeaderSize> header{};
		if (fileSize < kHeaderSize || !ReadExact(file, 0, header.data(), header.size()) ||
			std::memcmp(header.data(), "BTDX", 4) != 0) {
			return {};
		}
		const auto fileCount = Read<std::uint32_t>(header.data() + 12);
		const auto nameTableOffset = Read<std::uint64_t>(header.data() + 16);
		if (nameTableOffset < kHeaderSize || nameTableOffset > fileSize) {
			return {};
		}
		std::vector<std::byte> names(static_cast<std::size_t>(fileSize - nameTableOffset));
		if (!ReadExact(file, nameTableOffset, names.data(), names.size())) {
			return {};
		}
		std::vector<std::string> matches;
		std::size_t cursor = 0;
		for (std::uint32_t i = 0; i < fileCount && cursor + 2 <= names.size(); ++i) {
			const auto length = Read<std::uint16_t>(names.data() + cursor);
			cursor += 2;
			if (cursor + length > names.size()) {
				break;
			}
			auto name = Lower(std::string_view(reinterpret_cast<const char*>(names.data() + cursor), length));
			cursor += length;
			if (name.ends_with(extension)) {
				std::replace(name.begin(), name.end(), '/', '\\');
				matches.push_back(std::move(name));
			}
		}
		return matches;
	} catch (const std::exception&) {
		// The name table is sized from the header, as Build's is: a damaged offset asks for gigabytes.
		return {};
	}

	void TextureArchiveIndex::Build(std::span<const std::filesystem::path> archives)
	{
		archives_.clear();
		entries_.clear();

		for (const auto& archivePath : archives) {
			// Build runs on a detached thread at kGameDataReady and lazily on a render-path lookup, and neither catches.
			// A malformed archive is skipped rather than allowed to throw out of either and terminate the game.
			try {
				std::ifstream file(archivePath, std::ios::binary | std::ios::ate);
				if (!file) {
					continue;
				}
				const auto fileSize = static_cast<std::uint64_t>(file.tellg());
				const auto header = ReadDx10Header(file, fileSize);
				if (!header) {
					continue;
				}
				const auto fileCount = header->fileCount;
				const auto nameTableOffset = header->nameTableOffset;
				if (nameTableOffset < header->size || nameTableOffset > fileSize) {
					continue;
				}

				std::vector<std::uint64_t> recordOffsets;
				// fileCount comes straight from the header. Every record takes at least kRecordSize bytes of the file, so
				// a corrupt count cannot ask for more than the file could hold.
				recordOffsets.reserve(static_cast<std::size_t>(
					std::min<std::uint64_t>(fileCount, (fileSize - header->size) / kRecordSize)));
				std::uint64_t offset = header->size;
				std::array<std::byte, kRecordSize> record{};
				file.seekg(static_cast<std::streamoff>(offset));
				for (std::uint32_t i = 0; i < fileCount; ++i) {
					if (!file.read(reinterpret_cast<char*>(record.data()), record.size())) {
						break;
					}
					recordOffsets.push_back(offset);
					const auto chunkCount = static_cast<std::uint8_t>(record[13]);
					offset += kRecordSize + std::uint64_t{ chunkCount } * kChunkSize;
					file.seekg(static_cast<std::streamoff>(offset));
				}
				if (recordOffsets.size() != fileCount) {
					continue;
				}

				std::vector<std::byte> names(static_cast<std::size_t>(fileSize - nameTableOffset));
				if (!ReadExact(file, nameTableOffset, names.data(), names.size())) {
					continue;
				}

				auto handle = CreateFileW(archivePath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
					OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS, nullptr);
				if (handle == INVALID_HANDLE_VALUE) {
					continue;
				}
				const auto archiveIndex = static_cast<std::uint32_t>(archives_.size());
				auto& archive = *archives_.emplace_back(std::make_unique<Archive>());
				archive.handle = handle;
				archive.lz4 = header->lz4;
				std::size_t cursor = 0;
				for (std::uint32_t i = 0; i < fileCount && cursor + 2 <= names.size(); ++i) {
					const auto length = Read<std::uint16_t>(names.data() + cursor);
					cursor += 2;
					if (cursor + length > names.size()) {
						break;
					}
					const std::string_view name(reinterpret_cast<const char*>(names.data() + cursor), length);
					cursor += length;
					entries_[HashName(NormalizeTexturePath(name))] = { recordOffsets[i], archiveIndex };
				}
			} catch (const std::exception&) {
				continue;
			}
		}
	}

	bool TextureArchiveIndex::ReadAt(
		std::uint32_t archive, std::uint64_t offset, std::byte* out, std::size_t size) const
	{
		OVERLAPPED at{};
		at.Offset = static_cast<DWORD>(offset);
		at.OffsetHigh = static_cast<DWORD>(offset >> 32);
		DWORD read = 0;
		return size <= MAXDWORD &&
		       ReadFile(archives_[archive]->handle, out, static_cast<DWORD>(size), &read, &at) && read == size;
	}

	TextureArchiveIndex::Archive::~Archive()
	{
		if (handle) {
			CloseHandle(handle);
		}
	}

	bool TextureArchiveIndex::Contains(std::string_view path) const
	{
		return entries_.contains(HashName(NormalizeTexturePath(path)));
	}

	std::optional<std::vector<std::byte>> TextureArchiveIndex::ReadDds(std::string_view path) const
	{
		const auto found = entries_.find(HashName(NormalizeTexturePath(path)));
		if (found == entries_.end()) {
			return std::nullopt;
		}
		const auto [recordOffset, archiveIndex] = found->second;

		std::array<std::byte, kRecordSize> record{};
		if (!ReadAt(archiveIndex, recordOffset, record.data(), record.size())) {
			return std::vector<std::byte>{};
		}
		const auto chunkCount = static_cast<std::uint8_t>(record[13]);
		const auto height = Read<std::uint16_t>(record.data() + 16);
		const auto width = Read<std::uint16_t>(record.data() + 18);
		const auto mipCount = std::max<std::uint32_t>(static_cast<std::uint8_t>(record[20]), 1u);
		const auto dxgiFormat = static_cast<std::uint8_t>(record[21]);
		const bool cubemap = (static_cast<std::uint8_t>(record[22]) & 1u) != 0;

		std::vector<std::byte> chunks(std::size_t{ chunkCount } * kChunkSize);
		if (!ReadAt(archiveIndex, recordOffset + kRecordSize, chunks.data(), chunks.size())) {
			return std::vector<std::byte>{};
		}
		std::uint64_t dataSize = 0;
		for (std::size_t i = 0; i < chunkCount; ++i) {
			dataSize += Read<std::uint32_t>(chunks.data() + i * kChunkSize + 12);
		}
		if (dataSize == 0 || dataSize > kMaximumTextureBytes) {
			return std::vector<std::byte>{};
		}

		// A DX10-header DDS, which carries every DXGI format the archive can name.
		std::vector<std::byte> dds(kDdsHeaderSize + static_cast<std::size_t>(dataSize));
		std::memcpy(dds.data(), "DDS ", 4);
		Write<std::uint32_t>(dds, 4, 124);
		Write<std::uint32_t>(dds, 8, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000);  // caps|height|width|pixelformat|mipmapcount
		Write<std::uint32_t>(dds, 12, height);
		Write<std::uint32_t>(dds, 16, width);
		Write<std::uint32_t>(dds, 28, mipCount);
		Write<std::uint32_t>(dds, 76, 32);
		Write<std::uint32_t>(dds, 80, 0x4);  // DDPF_FOURCC
		std::memcpy(dds.data() + 84, "DX10", 4);
		std::uint32_t caps = 0x1000;  // DDSCAPS_TEXTURE
		if (mipCount > 1) caps |= 0x8 | 0x400000;
		if (cubemap) caps |= 0x8;
		Write<std::uint32_t>(dds, 108, caps);
		Write<std::uint32_t>(dds, 112, cubemap ? 0xFE00u : 0u);
		Write<std::uint32_t>(dds, 128, dxgiFormat);
		Write<std::uint32_t>(dds, 132, 3);  // D3D10_RESOURCE_DIMENSION_TEXTURE2D
		Write<std::uint32_t>(dds, 136, cubemap ? 0x4u : 0u);
		Write<std::uint32_t>(dds, 140, 1);

		std::size_t written = kDdsHeaderSize;
		std::vector<std::byte> packed;
		std::unique_ptr<libdeflate_decompressor, decltype(&libdeflate_free_decompressor)> inflater(
			nullptr, &libdeflate_free_decompressor);
		for (std::size_t i = 0; i < chunkCount; ++i) {
			const auto* chunk = chunks.data() + i * kChunkSize;
			const auto dataOffset = Read<std::uint64_t>(chunk);
			const auto packedSize = Read<std::uint32_t>(chunk + 8);
			const auto unpackedSize = Read<std::uint32_t>(chunk + 12);
			auto* destination = dds.data() + written;
			if (packedSize == 0) {
				if (!ReadAt(archiveIndex, dataOffset, destination, unpackedSize)) {
					return std::vector<std::byte>{};
				}
			} else {
				// packedSize is read from the chunk before anything checks it; the unpacked total is capped above, and
				// a packed chunk larger than that cap is corrupt.
				if (packedSize > kMaximumTextureBytes) {
					return std::vector<std::byte>{};
				}
				packed.resize(packedSize);
				if (!ReadAt(archiveIndex, dataOffset, packed.data(), packedSize)) {
					return std::vector<std::byte>{};
				}
				// Faster Archives repacks chunks as LZ4 frames (magic 04 22 4D 18) and decodes them in the game's inflate.
				if (packedSize >= 4 && Read<std::uint32_t>(packed.data()) == 0x184D2204) {
					if (!Lz4DecompressFrame(packed, { destination, unpackedSize })) {
						return std::vector<std::byte>{};
					}
					written += unpackedSize;
					continue;
				}
				if (archives_[archiveIndex]->lz4) {
					if (!Lz4DecompressBlock(packed, { destination, unpackedSize })) {
						return std::vector<std::byte>{};
					}
					written += unpackedSize;
					continue;
				}
				if (!inflater) {
					inflater.reset(libdeflate_alloc_decompressor());
				}
				if (!inflater ||
					libdeflate_zlib_decompress(inflater.get(), packed.data(), packedSize,
						destination, unpackedSize, nullptr) != LIBDEFLATE_SUCCESS) {
					return std::vector<std::byte>{};
				}
			}
			written += unpackedSize;
		}
		return dds;
	}
}
