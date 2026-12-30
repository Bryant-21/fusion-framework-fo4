#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

struct ID3D11Buffer;

// Source geometry for the precombiner, read back from the GPU. A shape loaded from a NIF keeps no CPU
// copy of its vertices: the engine streams them into scratch memory, uploads them and frees the
// scratch, so BSGraphics::Buffer::data points at memory that is already reused.
namespace fusionframework::scenery::readback
{
	enum class State : int
	{
		kPending,
		kDone,
		kFailed,
	};

	// One group's ranges, copied in one staging buffer; results[i] holds range i once Done.
	class Batch
	{
	public:
		~Batch();
		// Main thread, before Submit. Takes a reference on a_buffer.
		std::uint32_t Add(ID3D11Buffer* a_buffer, std::uint32_t a_offset, std::uint32_t a_bytes);
		[[nodiscard]] State GetState() const noexcept { return state.load(std::memory_order_acquire); }
		[[nodiscard]] std::uint64_t Bytes() const noexcept { return totalBytes; }

		struct Range
		{
			ID3D11Buffer* buffer = nullptr;
			std::uint32_t offset = 0;
			std::uint32_t bytes = 0;
			std::uint64_t stagingOffset = 0;
		};
		std::vector<Range> ranges;
		std::vector<std::vector<std::uint8_t>> results;
		std::uint64_t totalBytes = 0;
		std::atomic<State> state{ State::kPending };
	};
	using BatchPtr = std::shared_ptr<Batch>;

	// Main thread.
	void Submit(BatchPtr a_batch);
	// Drops queued and in-flight batches (they report Failed).
	void CancelAll();
	// Once is enough, however many mods ask.
	bool Install();
}
