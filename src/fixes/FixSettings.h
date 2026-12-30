#pragma once

#include "fusionframework/Config.h"

#include <algorithm>
#include <cstdint>

namespace fusionfixes {
    // FusionFramework.toml [Fixes], [Physics] and [Precombines], read once at plugin load (every key but bPapyrusNoWait,
    // bPadSearch, bKeyTaps, bSoundDelay and the two handle watch ones requires a restart).
    // bPadSearch, bKeyTaps, bSoundDelay and bCellSearch requires a restart).
    // bPadSearch, bKeyTaps, bSoundDelay, bQuestLinesOnce, bQuickLoadCleanup, bQuickPipboySort and bLongEffects requires a restart).
    // bPadSearch, bKeyTaps, bSoundDelay, bSeeThroughShine, bLayerOrder, bLineResets, bJobThreadPriority and bIdleQuests
    // requires a restart).
    // bPadSearch, bKeyTaps, bSoundDelay and bLoadingWait requires a restart).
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
        bool flightDetail = true;
        bool flightObjects = false;
        bool scaleformFirstInit = true;
        bool menuWaitsForRenderer = true;
        bool textureUploadWait = true;
        bool textureRequests = true;
        bool visibilityChanges = true;
        bool missingCollision = true;
        bool looseItemCollision = true;
        bool handPoses = true;
        bool archiveFolders = true;
        bool missingMasters = true;
        bool namelessActorValues = true;
        bool mergedScenery = true;
        bool brokenFiles = true;
        bool pathAndPowerGuards = true;
        bool worldCrashes = true;
        bool drawPackets = true;
        bool faceShapeRace = true;
        bool scaleformHeap = true;
        bool autoCalcHealth = true;
        bool combatAttackLocation = true;
        bool peopleCrashes = true;
        bool animationSets = true;
        bool interiorCoordinateLimit = true;
        bool objectCloth = true;
        bool clothOffScreen = true;
        bool musicContinuity = true;
        bool dialogueConditionScope = true;
        bool patrolStartAtNearest = true;
        bool storyConditionScope = true;
        bool closestLocAlias = false;
        bool grassShapeRace = true;
        bool materialRelease = true;
        bool inputDeviceSwitch = true;
        bool padSearch = true;
        bool keyTaps = false;
        bool soundDelay = false;
        bool seeThroughShine = false;
        bool layerOrder = false;
        bool lineResets = false;
        bool jobThreadPriority = false;
        bool idleQuests = false;
        bool loadingWait = false;
        bool videosFillScreen = false;
        bool collisionMarkerOverlap = true;
        bool contactSearch = true;
        bool jointAngleWrap = true;
        bool wetnessMaterialFlag = true;
        bool spellPreload = true;
        bool stuckLod = true;
        bool overloadedLand = true;
        bool englishText = true;
        bool papyrusNoWait = false;
        bool ownThreadHooks = true;
        bool interfaceArchiveOnDisk = false;
        bool saveWriteCheck = false;
        bool cutOffSaves = false;
        bool ripePlants = false;
        bool wornEffects = false;
        bool freezeReports = false;
        bool attachPoints = true;
        bool startOrder = true;
        bool recordCheck = false;
        bool pluginLimit = true;
        bool longArchiveLists = true;
        bool silentExits = true;
        bool mixedTints = false;
        bool handleWatch = true;
        int handleWarnPercent = 80;
        bool smallPluginCache = false;
        bool knownQuestPlaces = false;
        bool questLinesOnce = false;
        bool quickLoadCleanup = false;
        bool quickPipboySort = false;
        bool longEffects = false;
        bool furnitureTiming = false;
        bool moreReflections = false;
        bool precombineOverflowIndex = true;
        bool pluginLists = false;
        bool recordParts = false;
        bool cellSearch = false;
        bool enableParentRace = false;
        bool percentInPluginName = false;
        bool startTimes = false;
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
        s.flightDetail = a_doc.GetBool("Fixes", "bFlightDetail", s.flightDetail);
        s.flightObjects = a_doc.GetBool("Fixes", "devFlightObjects", s.flightObjects);
        s.scaleformFirstInit = a_doc.GetBool("Fixes", "bScaleformFirstInit", s.scaleformFirstInit);
        s.menuWaitsForRenderer = a_doc.GetBool("Fixes", "bMenuWaitsForRenderer", s.menuWaitsForRenderer);
        s.textureUploadWait = a_doc.GetBool("Fixes", "bTextureUploadWait", s.textureUploadWait);
        s.textureRequests = a_doc.GetBool("Fixes", "bTextureRequests", s.textureRequests);
        s.visibilityChanges = a_doc.GetBool("Fixes", "bVisibilityChanges", s.visibilityChanges);
        s.missingCollision = a_doc.GetBool("Fixes", "bMissingCollision", s.missingCollision);
        s.looseItemCollision = a_doc.GetBool("Fixes", "bLooseItemCollision", s.looseItemCollision);
        s.handPoses = a_doc.GetBool("Fixes", "bHandPoses", s.handPoses);
        s.archiveFolders = a_doc.GetBool("Fixes", "bArchiveFolders", s.archiveFolders);
        s.missingMasters = a_doc.GetBool("Fixes", "bMissingMasters", s.missingMasters);
        s.namelessActorValues = a_doc.GetBool("Fixes", "bNamelessActorValues", s.namelessActorValues);
        s.mergedScenery = a_doc.GetBool("Fixes", "bMergedScenery", s.mergedScenery);
        s.brokenFiles = a_doc.GetBool("Fixes", "bBrokenFiles", s.brokenFiles);
        s.pathAndPowerGuards = a_doc.GetBool("Fixes", "bPathAndPowerGuards", s.pathAndPowerGuards);
        s.worldCrashes = a_doc.GetBool("Fixes", "bWorldCrashes", s.worldCrashes);
        s.drawPackets = a_doc.GetBool("Fixes", "bDrawPackets", s.drawPackets);
        s.faceShapeRace = a_doc.GetBool("Fixes", "bFaceShapeRace", s.faceShapeRace);
        s.scaleformHeap = a_doc.GetBool("Fixes", "bScaleformHeap", s.scaleformHeap);
        s.autoCalcHealth = a_doc.GetBool("Fixes", "bAutoCalcHealth", s.autoCalcHealth);
        s.combatAttackLocation = a_doc.GetBool("Fixes", "bCombatAttackLocation", s.combatAttackLocation);
        s.peopleCrashes = a_doc.GetBool("Fixes", "bPeopleCrashes", s.peopleCrashes);
        s.animationSets = a_doc.GetBool("Fixes", "bAnimationSets", s.animationSets);
        s.interiorCoordinateLimit = a_doc.GetBool("Fixes", "bInteriorCoordinateLimit", s.interiorCoordinateLimit);
        s.objectCloth = a_doc.GetBool("Fixes", "bObjectCloth", s.objectCloth);
        s.clothOffScreen = a_doc.GetBool("Fixes", "bClothOffScreen", s.clothOffScreen);
        s.musicContinuity = a_doc.GetBool("Fixes", "bMusicContinuity", s.musicContinuity);
        s.dialogueConditionScope = a_doc.GetBool("Fixes", "bDialogueConditionScope", s.dialogueConditionScope);
        s.patrolStartAtNearest = a_doc.GetBool("Fixes", "bPatrolStartAtNearest", s.patrolStartAtNearest);
        s.storyConditionScope = a_doc.GetBool("Fixes", "bStoryConditionScope", s.storyConditionScope);
        s.closestLocAlias = a_doc.GetBool("Fixes", "bClosestLocAlias", s.closestLocAlias);
        s.grassShapeRace = a_doc.GetBool("Fixes", "bGrassShapeRace", s.grassShapeRace);
        s.materialRelease = a_doc.GetBool("Fixes", "bMaterialRelease", s.materialRelease);
        s.inputDeviceSwitch = a_doc.GetBool("Fixes", "bInputDeviceSwitch", s.inputDeviceSwitch);
        s.padSearch = a_doc.GetBool("Fixes", "bPadSearch", s.padSearch);
        s.keyTaps = a_doc.GetBool("Fixes", "bKeyTaps", s.keyTaps);
        s.soundDelay = a_doc.GetBool("Fixes", "bSoundDelay", s.soundDelay);
        s.seeThroughShine = a_doc.GetBool("Fixes", "bSeeThroughShine", s.seeThroughShine);
        s.layerOrder = a_doc.GetBool("Fixes", "bLayerOrder", s.layerOrder);
        s.lineResets = a_doc.GetBool("Fixes", "bLineResets", s.lineResets);
        s.jobThreadPriority = a_doc.GetBool("Fixes", "bJobThreadPriority", s.jobThreadPriority);
        s.idleQuests = a_doc.GetBool("Fixes", "bIdleQuests", s.idleQuests);
        s.loadingWait = a_doc.GetBool("Fixes", "bLoadingWait", s.loadingWait);
        s.videosFillScreen = a_doc.GetBool("Fixes", "bVideosFillScreen", s.videosFillScreen);
        s.collisionMarkerOverlap = a_doc.GetBool("Fixes", "bCollisionMarkerOverlap", s.collisionMarkerOverlap);
        s.contactSearch = a_doc.GetBool("Fixes", "bContactSearch", s.contactSearch);
        s.jointAngleWrap = a_doc.GetBool("Fixes", "bJointAngleWrap", s.jointAngleWrap);
        s.wetnessMaterialFlag = a_doc.GetBool("Fixes", "bWetnessMaterialFlag", s.wetnessMaterialFlag);
        s.spellPreload = a_doc.GetBool("Fixes", "bSpellPreload", s.spellPreload);
        s.stuckLod = a_doc.GetBool("Fixes", "bStuckLOD", s.stuckLod);
        s.overloadedLand = a_doc.GetBool("Fixes", "bOverloadedLand", s.overloadedLand);
        s.englishText = a_doc.GetBool("Fixes", "bEnglishText", s.englishText);
        s.papyrusNoWait = a_doc.GetBool("Fixes", "bPapyrusNoWait", s.papyrusNoWait);
        s.ownThreadHooks = a_doc.GetBool("Fixes", "bOwnThreadHooks", s.ownThreadHooks);
        s.interfaceArchiveOnDisk = a_doc.GetBool("Fixes", "bInterfaceArchiveOnDisk", s.interfaceArchiveOnDisk);
        s.saveWriteCheck = a_doc.GetBool("Fixes", "bSaveWriteCheck", s.saveWriteCheck);
        s.cutOffSaves = a_doc.GetBool("Fixes", "bCutOffSaves", s.cutOffSaves);
        s.ripePlants = a_doc.GetBool("Fixes", "bRipePlants", s.ripePlants);
        s.wornEffects = a_doc.GetBool("Fixes", "bWornEffects", s.wornEffects);
        s.freezeReports = a_doc.GetBool("Fixes", "bFreezeReports", s.freezeReports);
        s.attachPoints = a_doc.GetBool("Fixes", "bAttachPoints", s.attachPoints);
        s.startOrder = a_doc.GetBool("Fixes", "bStartOrder", s.startOrder);
        s.recordCheck = a_doc.GetBool("Fixes", "bRecordCheck", s.recordCheck);
        s.pluginLimit = a_doc.GetBool("Fixes", "bPluginLimit", s.pluginLimit);
        s.longArchiveLists = a_doc.GetBool("Fixes", "bLongArchiveLists", s.longArchiveLists);
        s.silentExits = a_doc.GetBool("Fixes", "bSilentExits", s.silentExits);
        s.mixedTints = a_doc.GetBool("Fixes", "bMixedTints", s.mixedTints);
        s.handleWatch = a_doc.GetBool("Fixes", "bHandleWatch", s.handleWatch);
        s.handleWarnPercent = static_cast<int>(std::clamp<std::int64_t>(a_doc.GetInt("Fixes", "iHandleWarnPercent", s.handleWarnPercent), 50, 99));
        s.pluginLists = a_doc.GetBool("Fixes", "bPluginLists", s.pluginLists);
        s.recordParts = a_doc.GetBool("Fixes", "bRecordParts", s.recordParts);
        s.cellSearch = a_doc.GetBool("Fixes", "bCellSearch", s.cellSearch);
        s.enableParentRace = a_doc.GetBool("Fixes", "bEnableParentRace", s.enableParentRace);
        s.percentInPluginName = a_doc.GetBool("Fixes", "bPercentInPluginName", s.percentInPluginName);
        s.startTimes = a_doc.GetBool("Fixes", "devStartTimes", s.startTimes);
        s.smallPluginCache = a_doc.GetBool("Fixes", "bSmallPluginCache", s.smallPluginCache);
        s.knownQuestPlaces = a_doc.GetBool("Fixes", "bKnownQuestPlaces", s.knownQuestPlaces);
        s.questLinesOnce = a_doc.GetBool("Fixes", "bQuestLinesOnce", s.questLinesOnce);
        s.quickLoadCleanup = a_doc.GetBool("Fixes", "bQuickLoadCleanup", s.quickLoadCleanup);
        s.quickPipboySort = a_doc.GetBool("Fixes", "bQuickPipboySort", s.quickPipboySort);
        s.longEffects = a_doc.GetBool("Fixes", "bLongEffects", s.longEffects);
        s.furnitureTiming = a_doc.GetBool("Fixes", "devFurnitureTiming", s.furnitureTiming);
        s.moreReflections = a_doc.GetBool("Fixes", "bMoreReflections", s.moreReflections);
        s.precombineOverflowIndex = a_doc.GetBool("Precombines", "bOverflowIndex", s.precombineOverflowIndex);
        s.havokWorkers = static_cast<std::uint32_t>(std::clamp<std::int64_t>(a_doc.GetInt("Physics", "iHavokWorkers", s.havokWorkers), 0, 6));
        return s;
    }
}
