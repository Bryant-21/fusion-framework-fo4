#pragma once

#include <memory>
#include <ranges>
#include <span>

namespace fusionfixes::streaming {
// 1.10.163's worker walks the model's children itself, one call for each, so the model is through with its last one.
template <class T>
bool LastChild(std::span<T> children, const void* child)
{
    for (const auto& other : children | std::views::reverse)
        if (other) return std::to_address(other) == child;
    return true;
}
}
