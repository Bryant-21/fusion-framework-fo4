#include "fusionframework/scenery/GeometryReadback.h"

#include <RE/Fallout.h>

#include <cstring>
#include <deque>
#include <mutex>

#include <d3d11.h>
#include <winrt/base.h>

#include "fusionframework/Hooks.h"

namespace fusionframework::scenery::readback
{
	namespace
	{
		// Bytes copied into staging per frame; a cell's statics are tens of megabytes, spread over frames.
		constexpr std::uint64_t kFrameBudgetBytes = 4ull * 1024 * 1024;

		struct InFlight
		{
			BatchPtr batch;
			winrt::com_ptr<ID3D11Buffer> staging;
		};

		std::mutex g_lock;
		std::deque<BatchPtr> g_queued;
		std::atomic<std::uint32_t> g_outstanding{ 0 };
		// The drawing thread fills and empties it, a cancel comes from the player's update.
		std::mutex g_flightLock;
		std::deque<InFlight> g_inFlight;

		void Finish(Batch& a_batch, State a_state)
		{
			a_batch.state.store(a_state, std::memory_order_release);
			g_outstanding.fetch_sub(1, std::memory_order_relaxed);
		}

		void Harvest(ID3D11DeviceContext* a_context, bool a_wait)
		{
			while (!g_inFlight.empty()) {
				auto& front = g_inFlight.front();
				D3D11_MAPPED_SUBRESOURCE mapped{};
				const UINT flags = a_wait ? 0 : D3D11_MAP_FLAG_DO_NOT_WAIT;
				if (a_context->Map(front.staging.get(), 0, D3D11_MAP_READ, flags, &mapped) != S_OK) {
					if (a_wait) {
						Finish(*front.batch, State::kFailed);
						g_inFlight.pop_front();
						continue;
					}
					return;  // copies complete in order: nothing behind it is ready either
				}
				auto& batch = *front.batch;
				const auto* bytes = static_cast<const std::uint8_t*>(mapped.pData);
				batch.results.resize(batch.ranges.size());
				for (std::size_t index = 0; index < batch.ranges.size(); ++index) {
					const auto& range = batch.ranges[index];
					batch.results[index].assign(bytes + range.stagingOffset, bytes + range.stagingOffset + range.bytes);
				}
				a_context->Unmap(front.staging.get(), 0);
				Finish(batch, State::kDone);
				g_inFlight.pop_front();
			}
		}

		bool Issue(ID3D11Device* a_device, ID3D11DeviceContext* a_context, const BatchPtr& a_batch)
		{
			auto& batch = *a_batch;
			for (const auto& range : batch.ranges) {
				D3D11_BUFFER_DESC sourceDesc{};
				range.buffer->GetDesc(&sourceDesc);
				if (static_cast<std::uint64_t>(range.offset) + range.bytes > sourceDesc.ByteWidth) {
					return false;
				}
			}
			D3D11_BUFFER_DESC desc{};
			desc.ByteWidth = static_cast<UINT>(batch.totalBytes);
			desc.Usage = D3D11_USAGE_STAGING;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			winrt::com_ptr<ID3D11Buffer> staging;
			if (FAILED(a_device->CreateBuffer(&desc, nullptr, staging.put()))) {
				return false;
			}
			for (const auto& range : batch.ranges) {
				const D3D11_BOX box{ range.offset, 0, 0, range.offset + range.bytes, 1, 1 };
				a_context->CopySubresourceRegion(staging.get(), 0, static_cast<UINT>(range.stagingOffset), 0, 0, range.buffer,
					0, &box);
			}
			g_inFlight.push_back({ a_batch, std::move(staging) });
			return true;
		}

		void Pump(bool a_unbounded)
		{
			if (g_outstanding.load(std::memory_order_relaxed) == 0) {
				return;
			}
			auto* renderer = RE::BSGraphics::GetRendererData();
			if (!renderer) {
				return;
			}
			auto* device = reinterpret_cast<ID3D11Device*>(renderer->device);
			auto* context = reinterpret_cast<ID3D11DeviceContext*>(renderer->context);
			if (!device || !context) {
				return;
			}
			Harvest(context, false);

			std::uint64_t issued = 0;
			for (;;) {
				BatchPtr batch;
				{
					std::scoped_lock lock(g_lock);
					if (g_queued.empty() ||
						(!a_unbounded && issued != 0 && issued + g_queued.front()->Bytes() > kFrameBudgetBytes)) {
						break;
					}
					batch = std::move(g_queued.front());
					g_queued.pop_front();
				}
				if (batch->GetState() != State::kPending) {
					continue;
				}
				issued += batch->Bytes();
				if (!Issue(device, context, batch)) {
					Finish(*batch, State::kFailed);
				}
			}
			if (a_unbounded) {
				Harvest(context, true);
			}
		}

		// The game holds the renderer's lock while it draws. Other threads almost never get a turn, this one need not wait.
		void (*g_render)();
		void Render()
		{
			{
				std::scoped_lock lock(g_flightLock);
				Pump(false);
			}
			g_render();
		}
	}

	Batch::~Batch()
	{
		for (auto& range : ranges) {
			if (range.buffer) {
				range.buffer->Release();
			}
		}
	}

	std::uint32_t Batch::Add(ID3D11Buffer* a_buffer, std::uint32_t a_offset, std::uint32_t a_bytes)
	{
		a_buffer->AddRef();
		// Staging copies land 16-byte aligned so every range starts on a vertex-friendly boundary.
		totalBytes = (totalBytes + 15) & ~std::uint64_t{ 15 };
		ranges.push_back({ a_buffer, a_offset, a_bytes, totalBytes });
		totalBytes += a_bytes;
		return static_cast<std::uint32_t>(ranges.size() - 1);
	}

	void Submit(BatchPtr a_batch)
	{
		if (a_batch->ranges.empty()) {
			a_batch->state.store(State::kFailed, std::memory_order_release);
			return;
		}
		g_outstanding.fetch_add(1, std::memory_order_relaxed);
		std::scoped_lock lock(g_lock);
		g_queued.push_back(std::move(a_batch));
	}

	void CancelAll()
	{
		std::deque<BatchPtr> queued;
		{
			std::scoped_lock lock(g_lock);
			queued.swap(g_queued);
		}
		for (auto& batch : queued) {
			if (batch->GetState() == State::kPending) {
				Finish(*batch, State::kFailed);
			}
		}
		std::scoped_lock lock(g_flightLock);
		for (auto& inFlight : g_inFlight) Finish(*inFlight.batch, State::kFailed);
		g_inFlight.clear();
	}

	bool Install()
	{
		static const bool installed = fusionframework::hooks::Install({ RE::ID::DrawWorld::Render_PreUI, Render, reinterpret_cast<void**>(&g_render) }, "scenery model reading");
		return installed;
	}
}
