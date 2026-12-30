#pragma once

#include "fusionframework/Config.h"

namespace fusionframework::archives {
    // FusionFramework.toml [Archives], read once at plugin load (both keys require a restart). Off installs no hook.
    struct Settings {
        bool starfieldArchives = false;
        bool skyrimArchives = false;
    };

    inline Settings ReadSettings(const config::Document& a_doc)
    {
        Settings s;
        s.starfieldArchives = a_doc.GetBool("Archives", "bStarfieldArchives", s.starfieldArchives);
        s.skyrimArchives = a_doc.GetBool("Archives", "bSkyrimArchives", s.skyrimArchives);
        return s;
    }

    // At plugin load, before the game registers its archives.
    void Install(const Settings& a_settings);

    // At kPostLoad: Addictol swaps all of zlib while plugins load, and gives up if anything has hooked it before.
    void InstallLz4Frames();
}
