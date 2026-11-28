#pragma once

#include <cstdint>
#include <cstring>
#include <span>

namespace fusionfixes::objectcloth {
struct TransformSet {
    const char* name = nullptr;
    std::uint32_t transforms = 0;
};

struct Skeleton {
    const char* name = nullptr;
    std::int32_t bones = 0;
};

// BSClothUtils::BSInstantiationUtil::instantiateTransformSet takes the first skeleton whose name the transform set's
// name starts with and builds one transform per skeleton bone; with no match it hands
// hclClothInstance::setTransformSet a null set, which crashes. The engine also asserts the counts agree.
inline bool TransformSetResolves(const TransformSet& a_set, std::span<const Skeleton> a_skeletons)
{
    if (!a_set.name || !*a_set.name)
        return false;
    for (const auto& skeleton : a_skeletons) {
        const char* name = skeleton.name ? skeleton.name : "";
        if (std::strncmp(a_set.name, name, std::strlen(name)) == 0)
            return skeleton.bones >= 0 && static_cast<std::uint32_t>(skeleton.bones) == a_set.transforms;
    }
    return false;
}
}
