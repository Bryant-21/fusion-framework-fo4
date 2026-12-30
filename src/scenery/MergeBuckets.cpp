#include "MergeBuckets.h"

#include <algorithm>

namespace fusionframework::scenery
{
	std::optional<std::vector<std::uint16_t>> MergeIndices(std::span<const IndexSource> a_sources)
	{
		std::vector<std::uint16_t> merged;
		std::size_t total = 0;
		for (const auto& source : a_sources) {
			for (const auto count : source.triangles) {
				total += std::size_t{ count } * 3;
			}
		}
		merged.reserve(total);
		for (std::size_t range = 0; range < DetailTriangles{}.size(); ++range) {
			for (const auto& source : a_sources) {
				const auto* index = source.indices;
				for (std::size_t before = 0; before < range; ++before) {
					index += std::size_t{ source.triangles[before] } * 3;
				}
				for (const auto* end = index + std::size_t{ source.triangles[range] } * 3; index != end; ++index) {
					if (*index >= source.vertexCount) {
						return std::nullopt;
					}
					merged.push_back(static_cast<std::uint16_t>(*index + source.baseVertex));
				}
			}
		}
		return merged;
	}

	std::vector<Bucket> PlanBuckets(const std::vector<BucketRow>& a_rows)
	{
		std::vector<Bucket> buckets;
		for (std::uint32_t rowIndex = 0; rowIndex < a_rows.size(); ++rowIndex) {
			const BucketRow& row = a_rows[rowIndex];
			if (row.vertexCount == 0 || row.vertexCount >= 0xFFFF) {
				continue;
			}
			std::uint32_t first = 0;
			while (first < row.instanceCount) {
				Bucket* target = nullptr;
				std::uint32_t available = 0;
				for (auto it = buckets.rbegin(); it != buckets.rend(); ++it) {
					if (it->key != row.key) {
						continue;
					}
					available = (kMaxBucketVertices - it->vertexCount) / row.vertexCount;
					if (available > 0) {
						target = &*it;
						break;
					}
				}
				if (!target) {
					target = &buckets.emplace_back(Bucket{ row.key, 0, {} });
					available = kMaxBucketVertices / row.vertexCount;
				}
				const std::uint32_t count = std::min(available, row.instanceCount - first);
				target->slices.push_back(BucketSlice{ rowIndex, first, count });
				target->vertexCount += count * row.vertexCount;
				first += count;
			}
		}
		return buckets;
	}
}
