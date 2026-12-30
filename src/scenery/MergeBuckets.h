#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

// Splitting rows of identical source shapes into combined-shape buckets, after
// group.rs `buckets` in the native precombine maker: rows that share a key share
// a bucket until it would pass the 16-bit index limit.
namespace fusionframework::scenery
{
	inline constexpr std::uint32_t kMaxBucketVertices = 0xFFFE;

	struct BucketRow
	{
		std::uint64_t key = 0;
		std::uint32_t vertexCount = 0;
		std::uint32_t instanceCount = 0;
	};

	struct BucketSlice
	{
		std::uint32_t row = 0;
		std::uint32_t firstInstance = 0;
		std::uint32_t instanceCount = 0;
	};

	struct Bucket
	{
		std::uint64_t key = 0;
		std::uint32_t vertexCount = 0;
		std::vector<BucketSlice> slices;
	};

	// Triangles of a shape's three detail ranges, coarsest first. Far away the engine draws the first range alone and
	// adds the others as the camera comes closer. A shape without ranges has everything in the first.
	using DetailTriangles = std::array<std::uint32_t, 3>;

	[[nodiscard]] constexpr bool CoversShape(const DetailTriangles& a_counts, std::uint32_t a_triangles) noexcept
	{
		return a_triangles != 0 && std::uint64_t{ a_counts[0] } + a_counts[1] + a_counts[2] == a_triangles;
	}

	struct IndexSource
	{
		const std::uint16_t* indices = nullptr;
		DetailTriangles triangles{};
		std::uint32_t vertexCount = 0;
		std::uint32_t baseVertex = 0;
	};

	// One index list, range by range over all sources. Nothing when an index points past its source's vertices.
	[[nodiscard]] std::optional<std::vector<std::uint16_t>> MergeIndices(std::span<const IndexSource> a_sources);

	template <class Shape>
	void KeepMergeable(std::vector<Shape>& sources)
	{
		struct Pair { std::uint32_t smallest = kMaxBucketVertices, next = kMaxBucketVertices; };
		std::unordered_map<std::uint64_t, Pair> sizes;
		for (const auto& shape : sources) {
			if (!shape.vertexCount || shape.vertexCount >= kMaxBucketVertices) continue;
			auto& [first, second] = sizes[shape.bucketKey];
			auto count = shape.vertexCount;
			if (count < first) std::swap(first, count);
			second = std::min(second, count);
		}
		// Keep every possible partner. A bad readback can disqualify the smallest shape later.
		std::erase_if(sources, [&](const Shape& shape) {
			if (!shape.vertexCount || shape.vertexCount >= kMaxBucketVertices) return true;
			const auto [first, second] = sizes.at(shape.bucketKey);
			return shape.vertexCount + (shape.vertexCount == first ? second : first) > kMaxBucketVertices;
		});
	}

	// Rows with 0 or >= 0xFFFF vertices cannot be combined and are skipped.
	[[nodiscard]] std::vector<Bucket> PlanBuckets(const std::vector<BucketRow>& a_rows);
}
