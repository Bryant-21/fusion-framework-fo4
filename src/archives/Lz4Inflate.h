#pragma once

// LZ4 frames answered through zlib's inflate contract. Archives repacked by Faster Archives are ordinary Fallout 4 BA2s
// whose compressed payloads are LZ4 frames; the game and the Creation Kit hand them to inflate like any other.
// Standard library only: the Creation Kit plugin (BGSM22Loader) compiles a copy of this file.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <span>
#include <unordered_map>

namespace fusionframework::archives
{
	inline bool Lz4ReadLength(std::span<const std::byte> src, std::size_t& ip, std::size_t& length) noexcept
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
	inline std::optional<std::size_t> Lz4DecodeBlock(std::span<const std::byte> src, std::span<std::byte> dst, std::size_t op) noexcept
	{
		// Copies in fixed 16-byte steps where both buffers have the room: most runs are short.
		constexpr std::size_t kStep = 16;
		std::size_t ip = 0;
		while (ip < src.size()) {
			const auto token = static_cast<std::uint8_t>(src[ip++]);
			std::size_t literals = token >> 4;
			if (literals == 15 && !Lz4ReadLength(src, ip, literals)) {
				return std::nullopt;
			}
			if (literals > src.size() - ip || literals > dst.size() - op) {
				return std::nullopt;
			}
			if (literals <= kStep && src.size() - ip >= kStep && dst.size() - op >= kStep) {
				std::memcpy(dst.data() + op, src.data() + ip, kStep);
			} else {
				std::memcpy(dst.data() + op, src.data() + ip, literals);
			}
			ip += literals;
			op += literals;
			if (ip == src.size()) {
				break;  // the last sequence has literals only
			}
			if (src.size() - ip < 2) {
				return std::nullopt;
			}
			std::uint16_t distance = 0;
			std::memcpy(&distance, src.data() + ip, 2);
			ip += 2;
			std::size_t match = token & 0xF;
			if (match == 15 && !Lz4ReadLength(src, ip, match)) {
				return std::nullopt;
			}
			match += 4;
			if (distance == 0 || distance > op || match > dst.size() - op) {
				return std::nullopt;
			}
			if (distance >= kStep && dst.size() - op >= match + kStep) {
				for (std::size_t i = 0; i < match; i += kStep) {
					std::memcpy(dst.data() + op + i, dst.data() + op + i - distance, kStep);
				}
				op += match;
			} else if (distance >= match) {
				std::memcpy(dst.data() + op, dst.data() + op - distance, match);
				op += match;
			} else {
				for (std::size_t i = 0; i < match; ++i, ++op) {
					dst[op] = dst[op - distance];  // byte by byte: a match may overlap its own output
				}
			}
		}
		return op;
	}

	// zlib's z_stream on Windows x64 (32-bit uLong).
	struct InflateStream
	{
		const std::byte* nextIn;
		std::uint32_t availIn;
		std::uint32_t totalIn;
		std::byte* nextOut;
		std::uint32_t availOut;
		std::uint32_t totalOut;
		const char* message;
		void* state;
		void* allocate;
		void* release;
		void* opaque;
		std::int32_t dataType;
		std::uint32_t adler;
		std::uint32_t reserved;
	};
	static_assert(offsetof(InflateStream, nextOut) == 16 && offsetof(InflateStream, state) == 40 && offsetof(InflateStream, reserved) == 80);

	inline constexpr int kInflateOk = 0;
	inline constexpr int kInflateEnd = 1;
	inline constexpr int kInflateDataError = -3;
	inline constexpr int kInflateMemoryError = -4;
	inline constexpr int kInflateNoProgress = -5;

	inline constexpr std::uint32_t kLz4FrameMagic = 0x184D2204;

	// One frame, decoded in whatever slices the caller passes. The game's archive reader ends a file at the first call
	// that returns no output, so a call with output always reads on until its input or output runs out: what is left of
	// a block that spans two inputs is taken in now, and the next call can finish it.
	class Lz4FrameStream
	{
	public:
		int Read(InflateStream& z)
		{
			const auto in = z.availIn;
			const auto out = z.availOut;
			const int result = Step(z);
			return result == kInflateOk && z.availIn == in && z.availOut == out ? kInflateNoProgress : result;
		}

	private:
		enum class Expect
		{
			Header,
			BlockSize,
			Block,
			Nothing
		};

		int Step(InflateStream& z)
		{
			while (true) {
				if (served_ < decoded_) {
					const auto count = std::min<std::size_t>(decoded_ - served_, z.availOut);
					if (count) {
						std::memcpy(z.nextOut, block_.get() + served_, count);
					}
					served_ += count;
					z.nextOut += count;
					z.availOut -= static_cast<std::uint32_t>(count);
					z.totalOut += static_cast<std::uint32_t>(count);
					if (served_ < decoded_) {
						return kInflateOk;
					}
				}
				if (expect_ == Expect::Nothing) {
					return kInflateEnd;
				}
				const auto* bytes = Take(z);
				if (!bytes) {
					return kInflateOk;
				}
				if (!Accept(bytes)) {
					return kInflateDataError;
				}
			}
		}

		// The next `wanted_` bytes, straight from the input when it holds them all; null while some are missing.
		const std::byte* Take(InflateStream& z)
		{
			const auto count = std::min<std::size_t>(wanted_ - staged_, z.availIn);
			const auto* from = z.nextIn;
			z.nextIn += count;
			z.availIn -= static_cast<std::uint32_t>(count);
			z.totalIn += static_cast<std::uint32_t>(count);
			if (count == wanted_) {
				return from;
			}
			if (count) {
				if (stageSize_ < wanted_) {
					stage_ = std::make_unique_for_overwrite<std::byte[]>(wanted_);  // only ever grows between two units
					stageSize_ = wanted_;
				}
				std::memcpy(stage_.get() + staged_, from, count);
				staged_ += count;
			}
			if (staged_ < wanted_) {
				return nullptr;
			}
			staged_ = 0;
			return stage_.get();
		}

		bool Accept(const std::byte* bytes)
		{
			std::uint32_t word = 0;
			switch (expect_) {
			case Expect::Header:
			{
				const auto flags = static_cast<std::uint8_t>(bytes[4]);
				const auto size = static_cast<std::uint8_t>(bytes[5]) >> 4;
				// Independent blocks, no checksums, no content size: all these archives hold.
				if (flags != 0x60 || size < 4 || size > 7) {
					return false;
				}
				blockSize_ = std::size_t{ 0x10000 } << (2 * (size - 4));
				block_ = std::make_unique_for_overwrite<std::byte[]>(blockSize_);
				Expecting(Expect::BlockSize, 4);
				return true;
			}
			case Expect::BlockSize:
				std::memcpy(&word, bytes, 4);
				if (word == 0) {
					Expecting(Expect::Nothing, 0);
					return true;
				}
				stored_ = word >> 31;
				word &= 0x7FFFFFFF;
				if (word == 0 || word > blockSize_) {
					return false;
				}
				Expecting(Expect::Block, word);
				return true;
			default:
				served_ = 0;
				if (stored_) {
					std::memcpy(block_.get(), bytes, wanted_);
					decoded_ = wanted_;
				} else {
					const auto end = Lz4DecodeBlock({ bytes, wanted_ }, { block_.get(), blockSize_ }, 0);
					if (!end) {
						decoded_ = 0;
						return false;
					}
					decoded_ = *end;
				}
				Expecting(Expect::BlockSize, 4);
				return true;
			}
		}

		void Expecting(Expect what, std::size_t bytes) noexcept
		{
			expect_ = what;
			wanted_ = bytes;
		}

		Expect expect_ = Expect::Header;
		std::size_t wanted_ = 7;
		std::unique_ptr<std::byte[]> stage_;
		std::size_t stageSize_ = 0;
		std::size_t staged_ = 0;
		std::unique_ptr<std::byte[]> block_;
		std::size_t blockSize_ = 0;
		std::size_t decoded_ = 0;
		std::size_t served_ = 0;
		bool stored_ = false;
	};

	// What an inflate hook runs. Only streams that start with an LZ4 frame are touched; zlib's own state is never read or
	// changed, so whichever inflate the hook sits on (the game's or another plugin's) can still reset and end them.
	class Lz4Inflate
	{
	public:
		template <class Next>
		int operator()(InflateStream& z, Next&& next) noexcept
		{
			if (z.totalIn == 0 && z.totalOut == 0) {
				std::uint32_t magic = 0;
				if (z.nextIn && z.availIn >= 4) {
					std::memcpy(&magic, z.nextIn, 4);
				}
				if (magic != kLz4FrameMagic) {
					if (z.reserved == kOpen || z.reserved == kEnded) {
						Drop(z);
					}
					return next();
				}
				z.reserved = 0;
				if (!Start(z)) {
					return kInflateMemoryError;
				}
				z.reserved = kOpen;
			} else if (z.reserved == kEnded) {
				return kInflateEnd;
			} else if (z.reserved != kOpen) {
				return next();
			}

			auto* stream = Find(z);
			if (!stream) {
				return next();
			}
			int result = kInflateMemoryError;
			try {
				result = stream->Read(z);
			} catch (const std::bad_alloc&) {
			}
			if (result == kInflateEnd) {
				Drop(z);
				z.reserved = kEnded;
			}
			return result;
		}

		[[nodiscard]] std::size_t open() noexcept
		{
			std::scoped_lock lock(lock_);
			return streams_.size();
		}

	private:
		using Clock = std::chrono::steady_clock;
		struct Entry
		{
			std::unique_ptr<Lz4FrameStream> stream;
			Clock::time_point used;
		};

		// In z_stream's unused `reserved` field: ordinary zlib streams never reach the table.
		static constexpr std::uint32_t kOpen = 0x4F344646;   // "FF4O"
		static constexpr std::uint32_t kEnded = 0x45344646;  // "FF4E"
		// shortcut: a file closed before its end keeps its stream until this many are open; hook inflateEnd if that shows.
		static constexpr std::size_t kSweepAt = 1024;
		static constexpr auto kIdle = std::chrono::minutes(10);

		bool Start(const InflateStream& z) noexcept
		{
			try {
				auto stream = std::make_unique<Lz4FrameStream>();
				std::scoped_lock lock(lock_);
				const auto now = Clock::now();
				if (streams_.size() >= kSweepAt) {
					std::erase_if(streams_, [now](const auto& entry) { return now - entry.second.used > kIdle; });
				}
				streams_.insert_or_assign(&z, Entry{ std::move(stream), now });
				return true;
			} catch (const std::bad_alloc&) {
				return false;
			}
		}

		Lz4FrameStream* Find(const InflateStream& z) noexcept
		{
			std::scoped_lock lock(lock_);
			const auto it = streams_.find(&z);
			if (it == streams_.end()) {
				return nullptr;
			}
			it->second.used = Clock::now();
			return it->second.stream.get();
		}

		void Drop(InflateStream& z) noexcept
		{
			z.reserved = 0;
			std::scoped_lock lock(lock_);
			streams_.erase(&z);
		}

		std::mutex lock_;
		std::unordered_map<const InflateStream*, Entry> streams_;
	};
}
