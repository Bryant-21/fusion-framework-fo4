#pragma once
#include <filesystem>

namespace fusionui::kit {
    std::filesystem::path AssetDirForModule(const std::filesystem::path& modulePath);
    // The UI's shared assets keep their own FusionUI folder beside FusionFramework.dll.
    std::filesystem::path UiAssetDirForModule(const std::filesystem::path& modulePath);
}
