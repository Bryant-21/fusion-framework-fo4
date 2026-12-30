#pragma once

#include <array>
#include <string_view>

namespace fusionfixes::papyrusnowait {
    struct Read {
        std::string_view script;
        std::string_view function;
        // Says where something is, or what is loaded around it.
        bool place = false;
    };

    // The game's own functions that only read, need no lock but the ones they take, and whose answer no other function can
    // still be about to change when it returns. Not here, on purpose: Actor.IsInFaction and GetFactionRank (alias functions
    // move the list they walk, on another script thread), ObjectReference.IsLockBroken (runs perks), ones that return an
    // array, and ones a posted task changes later, such as GetItemCount after EquipItem.
    inline constexpr std::array kReads = std::to_array<Read>({
        { "ActiveMagicEffect", "GetBaseObject" },
        { "ActiveMagicEffect", "GetCasterActor" },
        { "ActiveMagicEffect", "GetTargetActor" },
        { "Actor", "GetLevel" },
        { "Actor", "GetLeveledActorBase" },
        { "Actor", "GetNoBleedoutRecovery" },
        { "Actor", "GetRace" },
        { "Actor", "GetRelationshipRank" },
        { "Actor", "HasFamilyRelationship" },
        { "Actor", "HasParentRelationship" },
        { "Actor", "IsAIEnabled" },
        { "Actor", "IsChild" },
        { "Actor", "IsCommandedActor" },
        { "Actor", "IsDoingFavor" },
        { "Actor", "IsEssential" },
        { "Actor", "IsGhost" },
        { "Actor", "IsInIronSights" },
        { "Actor", "IsPlayerTeammate" },
        { "Actor", "IsSprinting" },
        { "Actor", "IsTrespassing" },
        { "ActorBase", "GetClass" },
        { "ActorBase", "GetLevel" },
        { "ActorBase", "GetRace" },
        { "ActorBase", "GetSex" },
        { "ActorBase", "GetUniqueActor" },
        { "ActorBase", "IsEssential" },
        { "ActorBase", "IsProtected" },
        { "ActorBase", "IsUnique" },
        { "Cell", "GetActorOwner" },
        { "Cell", "GetFactionOwner" },
        { "Cell", "IsAttached", true },
        { "Cell", "IsInterior" },
        { "Cell", "IsLoaded", true },
        { "Faction", "IsFactionInCrimeGroup" },
        { "Faction", "IsPlayerExpelled" },
        { "Form", "HasKeywordInFormList" },
        { "FormList", "Find" },
        { "FormList", "GetAt" },
        { "FormList", "GetSize" },
        { "FormList", "HasForm" },
        { "Furniture", "GetAssociatedForm" },
        { "Game", "GetDifficulty" },
        { "Game", "GetGameSettingFloat" },
        { "Game", "GetGameSettingInt" },
        { "Game", "GetPlayerGrabbedRef" },
        { "Game", "GetPlayerRadioFrequency" },
        { "Game", "IsPlayerListening" },
        { "Game", "IsPlayerRadioOn" },
        { "Game", "IsVATSPlaybackActive" },
        { "Game", "UsingGamepad" },
        { "Location", "HasEverBeenCleared" },
        { "Location", "IsChild" },
        { "Location", "IsCleared" },
        { "Location", "IsLoaded", true },
        { "MiscObject", "GetObjectComponentCount" },
        { "ObjectReference", "CanFastTravelToMarker" },
        { "ObjectReference", "CountActorsLinkedToMe" },
        { "ObjectReference", "CountLinkedRefChain" },
        { "ObjectReference", "CountRefsLinkedToMe" },
        { "ObjectReference", "GetActorOwner" },
        { "ObjectReference", "GetAngleX", true },
        { "ObjectReference", "GetAngleY", true },
        { "ObjectReference", "GetAngleZ", true },
        { "ObjectReference", "GetBaseObject" },
        { "ObjectReference", "GetCurrentLocation", true },
        { "ObjectReference", "GetDistance", true },
        { "ObjectReference", "GetEditorLocation" },
        { "ObjectReference", "GetFactionOwner" },
        { "ObjectReference", "GetHeadingAngle", true },
        { "ObjectReference", "GetItemHealthPercent" },
        { "ObjectReference", "GetLinkedRef" },
        { "ObjectReference", "GetNthLinkedRef" },
        { "ObjectReference", "GetParentCell", true },
        { "ObjectReference", "GetPositionX", true },
        { "ObjectReference", "GetPositionY", true },
        { "ObjectReference", "GetPositionZ", true },
        { "ObjectReference", "GetScale" },
        { "ObjectReference", "GetWorldSpace", true },
        { "ObjectReference", "HasKeywordInFormList" },
        { "ObjectReference", "HasLocRefType" },
        { "ObjectReference", "IsActivationBlocked" },
        { "ObjectReference", "IsCreated" },
        { "ObjectReference", "IsDeleted" },
        { "ObjectReference", "IsIgnoringFriendlyHits" },
        { "ObjectReference", "IsLocked" },
        { "ObjectReference", "IsMapMarkerVisible" },
        { "Package", "GetOwningQuest" },
        { "Package", "GetTemplate" },
        { "Quest", "GetAlias" },
        { "Quest", "GetCurrentStageID" },
        { "Quest", "HasObjective" },
        { "Quest", "IsActive" },
        { "Quest", "IsCompleted" },
        { "Quest", "IsObjectiveCompleted" },
        { "Quest", "IsObjectiveDisplayed" },
        { "Quest", "IsObjectiveFailed" },
        { "Quest", "IsRunning" },
        { "Quest", "IsStageDone" },
        { "Quest", "IsStarting" },
        { "Scene", "GetOwningQuest" },
        { "TopicInfo", "GetOwningQuest" },
        { "Utility", "GetCurrentGameTime" },
        { "Utility", "GetCurrentRealTime" },
        { "Utility", "RandomFloat" },
        { "Utility", "RandomInt" },
        { "Weapon", "GetAmmo" },
        { "Weather", "GetClassification" },
    });

    // Moving the player is only asked for by MoveTo and done at the start of the next frame, so a script that asks for a place
    // before that has to wait for it, as it always did.
    constexpr bool AnswersAtOnce(bool a_on, bool a_place, bool a_playerMovePending)
    {
        return a_on && !(a_place && a_playerMovePending);
    }
}
