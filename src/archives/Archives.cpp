#include "fusionframework/Archives.h"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <tuple>

namespace fusionframework::archives
{
	namespace
	{
		constexpr std::size_t kRecordSize = 24;
		constexpr std::size_t kChunkSize = 24;
		constexpr std::size_t kChunkCountOffset = 13;
		constexpr std::size_t kChunkPackedOffset = 8;
		constexpr std::size_t kChunkUnpackedOffset = 12;
		constexpr std::size_t kChunkPaddingOffset = 20;

		template <class T>
		T Read(const std::byte* bytes) noexcept
		{
			T value;
			std::memcpy(&value, bytes, sizeof(T));
			return value;
		}

		template <class T>
		void Write(std::byte* bytes, T value) noexcept
		{
			std::memcpy(bytes, &value, sizeof(T));
		}

		bool ReadLength(std::span<const std::byte> src, std::size_t& ip, std::size_t& length) noexcept
		{
			std::uint8_t more = 255;
			while (more == 255) {
				if (ip >= src.size()) {
					return false;
				}
				more = static_cast<std::uint8_t>(src[ip++]);
				length += more;
			}
			return true;
		}

		// Decodes one LZ4 block into `dst` from `op`; a match may reach back into everything before `op` (a linked
		// frame block's history). Returns the end of the output.
		std::optional<std::size_t> DecodeBlock(std::span<const std::byte> src, std::span<std::byte> dst, std::size_t op) noexcept
		{
			std::size_t ip = 0;
			while (ip < src.size()) {
				const auto token = static_cast<std::uint8_t>(src[ip++]);
				std::size_t literals = token >> 4;
				if (literals == 15 && !ReadLength(src, ip, literals)) {
					return std::nullopt;
				}
				if (literals > src.size() - ip || literals > dst.size() - op) {
					return std::nullopt;
				}
				std::memcpy(dst.data() + op, src.data() + ip, literals);
				ip += literals;
				op += literals;
				if (ip == src.size()) {
					break;  // the last sequence has literals only
				}
				if (src.size() - ip < 2) {
					return std::nullopt;
				}
				const std::size_t distance = Read<std::uint16_t>(src.data() + ip);
				ip += 2;
				std::size_t match = token & 0xF;
				if (match == 15 && !ReadLength(src, ip, match)) {
					return std::nullopt;
				}
				match += 4;
				if (distance == 0 || distance > op || match > dst.size() - op) {
					return std::nullopt;
				}
				if (distance >= match) {
					std::memcpy(dst.data() + op, dst.data() + op - distance, match);  // source ends at or before op: no overlap
					op += match;
					continue;
				}
				for (std::size_t i = 0; i < match; ++i, ++op) {
					dst[op] = dst[op - distance];  // byte by byte: a match may overlap its own output
				}
			}
			return op;
		}
	}

	std::size_t HeaderExtension(std::uint32_t version) noexcept
	{
		return version == 2 ? 8 : version == 3 ? 12 : 0;
	}

	std::optional<Header> ParseHeader(std::span<const std::byte> bytes) noexcept
	{
		if (bytes.size() < kBaseHeaderSize || std::memcmp(bytes.data(), "BTDX", 4) != 0) {
			return std::nullopt;
		}
		Header header;
		header.version = Read<std::uint32_t>(bytes.data() + 4);
		header.format = Read<std::uint32_t>(bytes.data() + 8);
		header.fileCount = Read<std::uint32_t>(bytes.data() + 12);
		header.nameTableOffset = Read<std::uint64_t>(bytes.data() + 16);
		switch (header.version) {
		case 1:
		case 2:
		case 3:
		case 7:
		case 8:
			break;
		default:
			return std::nullopt;
		}
		header.size = kBaseHeaderSize + HeaderExtension(header.version);
		if (bytes.size() < header.size) {
			return std::nullopt;
		}
		header.lz4 = header.version == 3 && Read<std::uint32_t>(bytes.data() + 32) == kCompressionLz4;
		return header;
	}

	std::optional<Plan> PlanRegistration(std::span<const std::byte> header) noexcept
	{
		const auto parsed = ParseHeader(header);
		if (!parsed || parsed->size == kBaseHeaderSize ||
			(parsed->format != kFormatGnrl && parsed->format != kFormatDx10)) {
			return std::nullopt;
		}
		return Plan{ parsed->size - kBaseHeaderSize, parsed->lz4 };
	}

	ChunkCodec CodecForChunkTag(std::uint32_t padding) noexcept
	{
		return padding == kChunkTagLz4 ? ChunkCodec::Lz4 : padding == kChunkTagRaw ? ChunkCodec::Raw : ChunkCodec::Engine;
	}

	std::optional<std::size_t> Dx10RecordsSize(std::span<const std::byte> records, std::uint32_t fileCount) noexcept
	{
		std::size_t offset = 0;
		for (std::uint32_t i = 0; i < fileCount; ++i) {
			if (records.size() - offset < kRecordSize) {
				return std::nullopt;
			}
			offset += kRecordSize + static_cast<std::size_t>(records[offset + kChunkCountOffset]) * kChunkSize;
			if (offset > records.size()) {
				return std::nullopt;
			}
		}
		return offset;
	}

	bool TagDx10Records(std::span<std::byte> records, std::uint32_t fileCount) noexcept
	{
		if (!Dx10RecordsSize(records, fileCount)) {
			return false;
		}
		std::size_t offset = 0;
		for (std::uint32_t i = 0; i < fileCount; ++i) {
			const auto chunkCount = static_cast<std::size_t>(records[offset + kChunkCountOffset]);
			offset += kRecordSize;
			for (std::size_t c = 0; c < chunkCount; ++c, offset += kChunkSize) {
				auto* chunk = records.data() + offset;
				if (Read<std::uint32_t>(chunk + kChunkPackedOffset) == 0) {
					Write(chunk + kChunkPackedOffset, Read<std::uint32_t>(chunk + kChunkUnpackedOffset));
					Write(chunk + kChunkPaddingOffset, kChunkTagRaw);
				} else {
					Write(chunk + kChunkPaddingOffset, kChunkTagLz4);
				}
			}
		}
		return true;
	}

	bool Lz4DecompressBlock(std::span<const std::byte> src, std::span<std::byte> dst) noexcept
	{
		const auto end = DecodeBlock(src, dst, 0);
		return end && *end == dst.size();
	}

	bool Lz4DecompressFrame(std::span<const std::byte> src, std::span<std::byte> dst) noexcept
	{
		constexpr std::uint32_t kMagic = 0x184D2204;
		if (src.size() < 7 || Read<std::uint32_t>(src.data()) != kMagic) {
			return false;
		}
		const auto flg = static_cast<std::uint8_t>(src[4]);
		if ((flg >> 6) != 1 || (flg & 0x2) || (flg & 0x1)) {
			return false;  // version 01 only; a dictionary id would need the dictionary
		}
		const bool blockChecksum = flg & 0x10;
		const bool contentSize = flg & 0x08;
		const bool contentChecksum = flg & 0x04;
		std::size_t ip = 7 + (contentSize ? 8 : 0);  // magic, FLG, BD, [size], HC
		if (ip > src.size()) {
			return false;
		}
		if (contentSize && Read<std::uint64_t>(src.data() + 6) != dst.size()) {
			return false;
		}
		std::size_t op = 0;
		while (true) {
			if (src.size() - ip < 4) {
				return false;
			}
			const auto word = Read<std::uint32_t>(src.data() + ip);
			ip += 4;
			if (word == 0) {
				break;  // end mark
			}
			const std::size_t size = word & 0x7FFFFFFF;
			if (size > src.size() - ip) {
				return false;
			}
			const auto block = src.subspan(ip, size);
			if (word & 0x80000000) {
				if (size > dst.size() - op) {
					return false;
				}
				std::memcpy(dst.data() + op, block.data(), size);
				op += size;
			} else {
				const auto end = DecodeBlock(block, dst, op);
				if (!end) {
					return false;
				}
				op = *end;
			}
			ip += size + (blockChecksum ? 4 : 0);
			if (ip > src.size()) {
				return false;
			}
		}
		if (contentChecksum && src.size() - ip < 4) {
			return false;
		}
		return op == dst.size();
	}

	bool DecodeChunk(ChunkCodec codec, std::span<const std::byte> src, std::span<std::byte> dst) noexcept
	{
		switch (codec) {
		case ChunkCodec::Lz4:
			return Lz4DecompressBlock(src, dst);
		case ChunkCodec::Raw:
			if (src.size() != dst.size()) {
				return false;
			}
			std::copy(src.begin(), src.end(), dst.begin());
			return true;
		default:
			return false;
		}
	}

	namespace
	{
		constexpr std::uint64_t kRawBit = 1ull << 63;

		auto Key(std::uint64_t offset, std::uint32_t packed, std::uint32_t unpacked) noexcept
		{
			return std::tuple{ offset & ~kRawBit, packed, unpacked };
		}
	}

	void ChunkCodecIndex::Add(std::span<const std::byte> records, std::uint32_t fileCount)
	{
		const auto start = entries_.size();
		std::size_t offset = 0;
		for (std::uint32_t i = 0; i < fileCount && records.size() - offset >= kRecordSize; ++i) {
			const auto chunkCount = static_cast<std::size_t>(records[offset + kChunkCountOffset]);
			offset += kRecordSize;
			for (std::size_t c = 0; c < chunkCount && records.size() - offset >= kChunkSize; ++c, offset += kChunkSize) {
				const auto* chunk = records.data() + offset;
				const bool raw = Read<std::uint32_t>(chunk + kChunkPaddingOffset) == kChunkTagRaw;
				entries_.push_back({ Read<std::uint64_t>(chunk) | (raw ? kRawBit : 0),
					Read<std::uint32_t>(chunk + kChunkPackedOffset), Read<std::uint32_t>(chunk + kChunkUnpackedOffset) });
			}
		}
		const auto less = [](const Entry& a, const Entry& b) { return Key(a.offset, a.packed, a.unpacked) < Key(b.offset, b.packed, b.unpacked); };
		std::sort(entries_.begin() + static_cast<std::ptrdiff_t>(start), entries_.end(), less);
		std::inplace_merge(entries_.begin(), entries_.begin() + static_cast<std::ptrdiff_t>(start), entries_.end(), less);
	}

	std::optional<ChunkCodec> ChunkCodecIndex::Find(std::uint64_t offset, std::uint32_t packed, std::uint32_t unpacked) const noexcept
	{
		const auto key = Key(offset, packed, unpacked);
		const auto it = std::lower_bound(entries_.begin(), entries_.end(), key,
			[](const Entry& e, const auto& k) { return Key(e.offset, e.packed, e.unpacked) < k; });
		if (it == entries_.end() || Key(it->offset, it->packed, it->unpacked) != key) {
			return std::nullopt;
		}
		return (it->offset & kRawBit) ? ChunkCodec::Raw : ChunkCodec::Lz4;
	}

	// ---- Skyrim SE BSA v105 --------------------------------------------------------------------

	namespace
	{
		constexpr std::size_t kBsaFolderRecordSize = 24;
		constexpr std::size_t kBsaFileRecordSize = 16;
		// BSALoader's consumers copy "folder\file" into 0x103-byte buffers (RegisterBSA's strcpy_s).
		constexpr std::size_t kMaxPathChars = 0x103 - 1;
	}

	std::optional<BsaHeader> ParseBsaHeader(std::span<const std::byte> bytes) noexcept
	{
		if (bytes.size() < kBsaHeaderSize || std::memcmp(bytes.data(), "BSA\0", 4) != 0) {
			return std::nullopt;
		}
		BsaHeader header;
		header.version = Read<std::uint32_t>(bytes.data() + 4);
		if (header.version != kBsaVersionSse || Read<std::uint32_t>(bytes.data() + 8) != kBsaHeaderSize) {
			return std::nullopt;
		}
		header.flags = Read<std::uint32_t>(bytes.data() + 12);
		header.folderCount = Read<std::uint32_t>(bytes.data() + 16);
		header.fileCount = Read<std::uint32_t>(bytes.data() + 20);
		header.folderNamesLength = Read<std::uint32_t>(bytes.data() + 24);
		header.fileNamesLength = Read<std::uint32_t>(bytes.data() + 28);
		const std::uint64_t folderNameBlock = (header.flags & kBsaDirectoryNames) ?
			std::uint64_t{ header.folderNamesLength } + header.folderCount : 0;
		const std::uint64_t fileNameBlock = (header.flags & kBsaFileNames) ? header.fileNamesLength : 0;
		header.indexSize = kBsaHeaderSize + std::uint64_t{ header.folderCount } * kBsaFolderRecordSize + folderNameBlock +
			std::uint64_t{ header.fileCount } * kBsaFileRecordSize + fileNameBlock;
		return header;
	}

	std::optional<BsaIndex> ParseBsaIndex(std::span<const std::byte> bytes) noexcept
	{
		const auto header = ParseBsaHeader(bytes);
		constexpr std::uint32_t kNames = kBsaDirectoryNames | kBsaFileNames;
		if (!header || (header->flags & kNames) != kNames || bytes.size() < header->indexSize) {
			return std::nullopt;
		}
		try {
			BsaIndex index;
			std::memcpy(index.header.data(), bytes.data(), kBsaHeaderSize);
			index.folderCount = header->folderCount;
			index.fileCount = header->fileCount;
			index.folders.resize(std::size_t{ header->folderCount } * 16);
			index.files.reserve(std::size_t{ header->fileCount } * kBsaFileRecordSize);
			index.folderNames.reserve(header->folderNamesLength);

			std::vector<std::size_t> folderLengths;  // folder name chars, per file
			folderLengths.reserve(header->fileCount);
			std::uint64_t files = 0;
			std::size_t at = kBsaHeaderSize + std::size_t{ header->folderCount } * kBsaFolderRecordSize;
			for (std::uint32_t i = 0; i < header->folderCount; ++i) {
				const auto* record = bytes.data() + kBsaHeaderSize + std::size_t{ i } * kBsaFolderRecordSize;
				const auto count = Read<std::uint32_t>(record + 8);
				auto* translated = index.folders.data() + std::size_t{ i } * 16;
				std::memcpy(translated, record, 8);
				Write(translated + 8, count);
				Write(translated + 12, static_cast<std::uint32_t>(Read<std::uint64_t>(record + 16)));

				files += count;
				if (files > header->fileCount || at >= bytes.size()) {
					return std::nullopt;
				}
				const auto length = static_cast<std::size_t>(bytes[at++]);
				if (length == 0 || length > bytes.size() - at) {
					return std::nullopt;
				}
				const std::string_view name(reinterpret_cast<const char*>(bytes.data() + at), length);
				if (name.find('\0') != length - 1) {
					return std::nullopt;  // the engine walks the names by their terminators
				}
				index.folderNames.insert(index.folderNames.end(), name.begin(), name.end());
				at += length;
				const std::size_t recordBytes = std::size_t{ count } * kBsaFileRecordSize;
				if (recordBytes > bytes.size() - at) {
					return std::nullopt;
				}
				index.files.insert(index.files.end(), bytes.begin() + at, bytes.begin() + at + recordBytes);
				at += recordBytes;
				folderLengths.insert(folderLengths.end(), count, length - 1);
			}
			if (files != header->fileCount || index.folderNames.size() != header->folderNamesLength ||
				at + header->fileNamesLength != header->indexSize) {
				return std::nullopt;
			}

			const std::string_view names(reinterpret_cast<const char*>(bytes.data() + at), header->fileNamesLength);
			std::size_t start = 0;
			for (std::uint32_t i = 0; i < header->fileCount; ++i) {
				const auto end = names.find('\0', start);
				if (end == std::string_view::npos || end == start || folderLengths[i] + 1 + (end - start) > kMaxPathChars) {
					return std::nullopt;
				}
				start = end + 1;
			}
			// The engine walks exactly fileCount names; bytes after them are left alone (MarketplaceTextures.bsa pads
			// its block with NULs).
			index.fileNames.assign(names.begin(), names.end());
			return index;
		} catch (...) {
			return std::nullopt;  // bad_alloc on absurd counts
		}
	}

	std::optional<BsaPayload> LocateBsaPayload(std::span<const std::byte> stored, bool embeddedName, bool compressed) noexcept
	{
		std::size_t at = 0;
		if (embeddedName) {
			if (stored.empty()) {
				return std::nullopt;
			}
			at = 1 + static_cast<std::size_t>(stored[0]);
		}
		if (compressed) {
			if (stored.size() < at || stored.size() - at < 4) {
				return std::nullopt;
			}
			const auto unpacked = Read<std::uint32_t>(stored.data() + at);
			at += 4;
			return BsaPayload{ at, stored.size() - at, unpacked };
		}
		if (at > stored.size()) {
			return std::nullopt;
		}
		const auto size = stored.size() - at;
		return BsaPayload{ at, size, static_cast<std::uint32_t>(size) };
	}
}
