#pragma once

#include "KfClip.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

// Reader for .b21clip (sampled Skyrim clips written by tools/b21clip_stage; format in AGENTS.md).
namespace bridge::clip
{
    // Throws std::runtime_error on malformed input.
    kf::Clip Parse(std::span<const std::byte> bytes);
    // nullopt when the file can't be read or is malformed; LastError() says why.
    std::optional<kf::Clip> Load(const std::filesystem::path& path);
    const std::string& LastError();
}
