#pragma once

#include "fusionframework/Config.h"

#include <cstdint>

namespace fusionfixes {
    // FusionFramework.toml [Fixes] and [Precombines], read once at plugin load (every key requires a restart).
    struct Settings {
        bool scaleformFastStrings = true;
        bool streamerTombstoneRebuild = true;
        bool streamerColdListFix = true;
        bool streamerAtomicSignal = true;
        bool bsFilePrefetchLifetime = true;
        bool scaleformFirstInit = true;
        bool autoCalcHealth = true;
        bool combatAttackLocation = true;
        bool interiorCoordinateLimit = true;
        bool objectCloth = true;
        bool patrolStartAtNearest = true;
        bool storyConditionScope = true;
        bool grassShapeRace = true;
        bool precombineOverflowIndex = true;
    };

    inline Settings ReadSettings(const fusionframework::config::Document& a_doc)
    {
        Settings s;
        s.scaleformFastStrings = a_doc.GetBool("Fixes", "bScaleformFastStrings", s.scaleformFastStrings);
        s.streamerTombstoneRebuild = a_doc.GetBool("Fixes", "bStreamerTombstoneRebuild", s.streamerTombstoneRebuild);
        s.streamerColdListFix = a_doc.GetBool("Fixes", "bStreamerColdListFix", s.streamerColdListFix);
        s.streamerAtomicSignal = a_doc.GetBool("Fixes", "bStreamerAtomicSignal", s.streamerAtomicSignal);
        s.bsFilePrefetchLifetime = a_doc.GetBool("Fixes", "bBSFilePrefetchLifetime", s.bsFilePrefetchLifetime);
        s.scaleformFirstInit = a_doc.GetBool("Fixes", "bScaleformFirstInit", s.scaleformFirstInit);
        s.autoCalcHealth = a_doc.GetBool("Fixes", "bAutoCalcHealth", s.autoCalcHealth);
        s.combatAttackLocation = a_doc.GetBool("Fixes", "bCombatAttackLocation", s.combatAttackLocation);
        s.interiorCoordinateLimit = a_doc.GetBool("Fixes", "bInteriorCoordinateLimit", s.interiorCoordinateLimit);
        s.objectCloth = a_doc.GetBool("Fixes", "bObjectCloth", s.objectCloth);
        s.patrolStartAtNearest = a_doc.GetBool("Fixes", "bPatrolStartAtNearest", s.patrolStartAtNearest);
        s.storyConditionScope = a_doc.GetBool("Fixes", "bStoryConditionScope", s.storyConditionScope);
        s.grassShapeRace = a_doc.GetBool("Fixes", "bGrassShapeRace", s.grassShapeRace);
        s.precombineOverflowIndex = a_doc.GetBool("Precombines", "bOverflowIndex", s.precombineOverflowIndex);
        return s;
    }
}
