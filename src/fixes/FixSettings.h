#pragma once

#include "fusionframework/Config.h"

#include <cstdint>

namespace fusionfixes {
    // FusionFramework.toml [Fixes] and [Precombines], read once at plugin load (every key requires a restart).
    struct Settings {
        bool scaleformFastStrings = false;
        bool streamerTombstoneRebuild = false;
        bool streamerColdListFix = true;
        bool streamerAtomicSignal = true;
        bool bsFilePrefetchLifetime = false;
        bool precombineOverflowIndex = false;
    };

    inline Settings ReadSettings(const fusionframework::config::Document& a_doc)
    {
        Settings s;
        s.scaleformFastStrings = a_doc.GetBool("Fixes", "bScaleformFastStrings", s.scaleformFastStrings);
        s.streamerTombstoneRebuild = a_doc.GetBool("Fixes", "bStreamerTombstoneRebuild", s.streamerTombstoneRebuild);
        s.streamerColdListFix = a_doc.GetBool("Fixes", "bStreamerColdListFix", s.streamerColdListFix);
        s.streamerAtomicSignal = a_doc.GetBool("Fixes", "bStreamerAtomicSignal", s.streamerAtomicSignal);
        s.bsFilePrefetchLifetime = a_doc.GetBool("Fixes", "bBSFilePrefetchLifetime", s.bsFilePrefetchLifetime);
        s.precombineOverflowIndex = a_doc.GetBool("Precombines", "bOverflowIndex", s.precombineOverflowIndex);
        return s;
    }
}
