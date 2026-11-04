#include "fusionframework/Rolls.h"

#include <vector>

namespace fusionframework::rolls {
namespace {
std::vector<Subject>& Frames()
{
    thread_local std::vector<Subject> frames;
    return frames;
}
}

void Push(const Subject& subject)
{
    Frames().push_back(subject);
}

void Pop()
{
    if (!Frames().empty()) Frames().pop_back();
}

std::optional<Subject> Top()
{
    const auto& frames = Frames();
    return frames.empty() ? std::nullopt : std::optional<Subject>{frames.back()};
}

std::size_t Depth()
{
    return Frames().size();
}
}
