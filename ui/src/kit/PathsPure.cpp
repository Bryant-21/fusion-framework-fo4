#include "kit/PathsPure.h"

namespace fusionui::kit {
    std::filesystem::path AssetDirForModule(const std::filesystem::path& modulePath) {
        return modulePath.parent_path() / modulePath.stem();
    }

    std::filesystem::path UiAssetDirForModule(const std::filesystem::path& modulePath) {
        return modulePath.parent_path() / "FusionUI";
    }
}
