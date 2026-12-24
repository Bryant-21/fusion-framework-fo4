#pragma once

#include "fusionframework/Config.h"

#include <algorithm>
#include <cstdint>

namespace fusionfixes {
    // FusionFramework.toml [Fixes], [Physics] and [Precombines], read once at plugin load (every key requires a restart).
    struct Settings {
        bool scaleformFastStrings = false;
        bool streamerTombstoneRebuild = false;
        bool streamerColdListFix = false;
        bool streamerAtomicSignal = false;
        bool bsFilePrefetchLifetime = false;
        bool directionalLoadingPriority = false;
        bool predictiveCellLoading = false;
        bool resourceWorkerWake = false;
        bool deferGeometryRetries = false;
        bool adaptiveReferenceBudget = false;
        bool predictiveGeometryLoading = false;
        bool resourceBatch = false;
        bool shapeBatch = false;
        bool scaleformFirstInit = true;
        bool menuWaitsForRenderer = true;
        bool scaleformHeap = true;
        bool autoCalcHealth = true;
        bool combatAttackLocation = true;
        bool interiorCoordinateLimit = true;
        bool objectCloth = true;
        bool clothOffScreen = true;
        bool musicContinuity = true;
        bool dialogueConditionScope = true;
        bool patrolStartAtNearest = true;
        bool storyConditionScope = true;
        bool closestLocAlias = false;
        bool grassShapeRace = true;
        bool inputDeviceSwitch = true;
        bool collisionMarkerOverlap = true;
        bool contactSearch = false;
        bool jointAngleWrap = true;
        bool wetnessMaterialFlag = true;
        bool spellPreload = true;
        bool stuckLod = true;
        bool overloadedLand = true;
        bool englishText = true;
        bool precombineOverflowIndex = true;
        // 0 = the game's four.
        std::uint32_t havokWorkers = 0;
    };

    inline Settings ReadSettings(const fusionframework::config::Document& a_doc)
    {
        Settings s;
        s.scaleformFastStrings = a_doc.GetBool("Fixes", "bScaleformFastStrings", s.scaleformFastStrings);
        s.streamerTombstoneRebuild = a_doc.GetBool("Fixes", "bStreamerTombstoneRebuild", s.streamerTombstoneRebuild);
        s.streamerColdListFix = a_doc.GetBool("Fixes", "bStreamerColdListFix", s.streamerColdListFix);
        s.streamerAtomicSignal = a_doc.GetBool("Fixes", "bStreamerAtomicSignal", s.streamerAtomicSignal);
        s.bsFilePrefetchLifetime = a_doc.GetBool("Fixes", "bBSFilePrefetchLifetime", s.bsFilePrefetchLifetime);
        s.directionalLoadingPriority = a_doc.GetBool("Fixes", "devDirectionalLoadingPriority", s.directionalLoadingPriority);
        s.predictiveCellLoading = a_doc.GetBool("Fixes", "devPredictiveCellLoading", s.predictiveCellLoading);
        s.resourceWorkerWake = a_doc.GetBool("Fixes", "devResourceWorkerWake", s.resourceWorkerWake);
        s.deferGeometryRetries = a_doc.GetBool("Fixes", "devDeferGeometryRetries", s.deferGeometryRetries);
        s.adaptiveReferenceBudget = a_doc.GetBool("Fixes", "devAdaptiveReferenceBudget", s.adaptiveReferenceBudget);
        s.predictiveGeometryLoading = a_doc.GetBool("Fixes", "devPredictiveGeometryLoading", s.predictiveGeometryLoading);
        s.resourceBatch = a_doc.GetBool("Fixes", "devResourceBatch", s.resourceBatch);
        s.shapeBatch = a_doc.GetBool("Fixes", "devShapeBatch", s.shapeBatch);
        s.scaleformFirstInit = a_doc.GetBool("Fixes", "bScaleformFirstInit", s.scaleformFirstInit);
        s.menuWaitsForRenderer = a_doc.GetBool("Fixes", "bMenuWaitsForRenderer", s.menuWaitsForRenderer);
        s.scaleformHeap = a_doc.GetBool("Fixes", "bScaleformHeap", s.scaleformHeap);
        s.autoCalcHealth = a_doc.GetBool("Fixes", "bAutoCalcHealth", s.autoCalcHealth);
        s.combatAttackLocation = a_doc.GetBool("Fixes", "bCombatAttackLocation", s.combatAttackLocation);
        s.interiorCoordinateLimit = a_doc.GetBool("Fixes", "bInteriorCoordinateLimit", s.interiorCoordinateLimit);
        s.objectCloth = a_doc.GetBool("Fixes", "bObjectCloth", s.objectCloth);
        s.clothOffScreen = a_doc.GetBool("Fixes", "bClothOffScreen", s.clothOffScreen);
        s.musicContinuity = a_doc.GetBool("Fixes", "bMusicContinuity", s.musicContinuity);
        s.dialogueConditionScope = a_doc.GetBool("Fixes", "bDialogueConditionScope", s.dialogueConditionScope);
        s.patrolStartAtNearest = a_doc.GetBool("Fixes", "bPatrolStartAtNearest", s.patrolStartAtNearest);
        s.storyConditionScope = a_doc.GetBool("Fixes", "bStoryConditionScope", s.storyConditionScope);
        s.closestLocAlias = a_doc.GetBool("Fixes", "bClosestLocAlias", s.closestLocAlias);
        s.grassShapeRace = a_doc.GetBool("Fixes", "bGrassShapeRace", s.grassShapeRace);
        s.inputDeviceSwitch = a_doc.GetBool("Fixes", "bInputDeviceSwitch", s.inputDeviceSwitch);
        s.collisionMarkerOverlap = a_doc.GetBool("Fixes", "bCollisionMarkerOverlap", s.collisionMarkerOverlap);
        s.contactSearch = a_doc.GetBool("Fixes", "bContactSearch", s.contactSearch);
        s.jointAngleWrap = a_doc.GetBool("Fixes", "bJointAngleWrap", s.jointAngleWrap);
        s.wetnessMaterialFlag = a_doc.GetBool("Fixes", "bWetnessMaterialFlag", s.wetnessMaterialFlag);
        s.spellPreload = a_doc.GetBool("Fixes", "bSpellPreload", s.spellPreload);
        s.stuckLod = a_doc.GetBool("Fixes", "bStuckLOD", s.stuckLod);
        s.overloadedLand = a_doc.GetBool("Fixes", "bOverloadedLand", s.overloadedLand);
        s.englishText = a_doc.GetBool("Fixes", "bEnglishText", s.englishText);
        s.precombineOverflowIndex = a_doc.GetBool("Precombines", "bOverflowIndex", s.precombineOverflowIndex);
        s.havokWorkers = static_cast<std::uint32_t>(std::clamp<std::int64_t>(a_doc.GetInt("Physics", "iHavokWorkers", s.havokWorkers), 0, 6));
        return s;
    }
}
