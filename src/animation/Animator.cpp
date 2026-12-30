#include "Animator.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <iterator>
#include <stdexcept>

namespace bridge::anim
{
    namespace
    {
        using Matrix = std::array<kf::Value<3>, 3>;

        std::string Lower(std::string_view text)
        {
            std::string value(text);
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return value;
        }

        std::string_view Trim(std::string_view text)
        {
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
                text.remove_prefix(1);
            }
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
                text.remove_suffix(1);
            }
            return text;
        }

        kf::Value<3> RootTranslation(const kf::Clip& clip, float time)
        {
            for (const auto& track : clip.tracks) {
                if (track.bone == clip.accumulationRoot) {
                    const auto translation = kf::Sample(track, time).translation;
                    return translation ? kf::Value<3>{ (*translation)[0], (*translation)[1], 0 } : kf::Value<3>{};
                }
            }
            return {};
        }

        kf::Value<3> Add(kf::Value<3> left, const kf::Value<3>& right, float scale = 1)
        {
            for (std::size_t index = 0; index < 3; ++index) {
                left[index] += right[index] * scale;
            }
            return left;
        }

        Matrix Transpose(const Matrix& value)
        {
            Matrix result{};
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t column = 0; column < 3; ++column) {
                    result[row][column] = value[column][row];
                }
            }
            return result;
        }

        Matrix Product(const Matrix& left, const Matrix& right)
        {
            Matrix result{};
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t column = 0; column < 3; ++column) {
                    for (std::size_t index = 0; index < 3; ++index) {
                        result[row][column] += left[row][index] * right[index][column];
                    }
                }
            }
            return result;
        }

        Matrix AxisAngle(const kf::Value<3>& axis, float angle)
        {
            const float c = std::cos(angle), s = std::sin(angle), t = 1 - c;
            const auto [x, y, z] = axis;
            return {{ { t * x * x + c, t * x * y - s * z, t * x * z + s * y },
                { t * x * y + s * z, t * y * y + c, t * y * z - s * x },
                { t * x * z - s * y, t * y * z + s * x, t * z * z + c } }};
        }

        float RootYaw(const kf::Clip& clip, float time)
        {
            for (const auto& track : clip.tracks) {
                if (track.bone == clip.accumulationRoot) {
                    // shortcut: assumes the root rotation is a pure yaw about +Z (true for turn clips in both corpora).
                    const auto rotation = kf::Sample(track, time).rotation;
                    return rotation ? 2 * std::atan2((*rotation)[3], (*rotation)[0]) : 0.0F;
                }
            }
            return 0;
        }
    }

    std::optional<Role> RoleFromName(std::string_view name)
    {
        const auto found = std::find(catalog::roles.begin(), catalog::roles.end(), name);
        return found == catalog::roles.end() ? std::nullopt : std::optional(static_cast<Role>(found - catalog::roles.begin()));
    }

    std::string_view RoleName(Role role)
    {
        return catalog::roles[static_cast<std::size_t>(role)];
    }

    bool IsBase(Role role)
    {
        return role <= Role::TurnRight || role == Role::Hover || role == Role::Sprint;
    }

    std::optional<Role> RoleForAction(std::uint32_t action)
    {
        static const std::unordered_map<std::uint32_t, Role> actions{
            { 0x013005, Role::Attack }, { 0x013004, Role::Attack }, { 0x050C96, Role::Attack }, { 0x004A59, Role::Attack },
            { 0x043363, Role::Attack }, { 0x024F13, Role::Attack }, { 0x024F14, Role::Attack }, { 0x013383, Role::PowerAttack }, { 0x02E2F6, Role::PowerAttack },
            { 0x02E2F7, Role::PowerAttack }, { 0x004A5A, Role::AttackRanged }, { 0x004A5B, Role::AttackRanged },
            { 0x004A5C, Role::AttackRanged }, { 0x11A186, Role::AttackRanged }, { 0x004E32, Role::AttackRanged },
            { 0x0238E3, Role::AttackRanged }, { 0x013AF4, Role::Block }, { 0x0193CE, Role::Block }, { 0x013AF5, Role::Recoil },
            { 0x013EC8, Role::Recoil }, { 0x0138D2, Role::Stagger }, { 0x1ABC86, Role::HitReact }, { 0x02CBA4, Role::HitReact },
            { 0x0340FF, Role::HitReact }, { 0x0489ED, Role::Death }, { 0x05DD59, Role::Death }, { 0x0D1FDC, Role::Knockdown },
            { 0x09BB4E, Role::Knockdown }, { 0x0D1FDD, Role::GetUp }, { 0x013002, Role::SpecialIdle },
            { 0x060E4D, Role::SpecialIdle }, { 0x098886, Role::SpecialIdle }, { 0x0B88E7, Role::SpecialIdle },
            { 0x0132AF, Role::Equip }, { 0x046BAF, Role::Unequip }, { 0x013006, Role::Jump }, { 0x0937F5, Role::Land },
            // Left/RightRelease (013451/013454) are STOP_BLOCK / STOP_ATTACK in combat, not casts: DoAction answers them itself.
            // ActionFlyStart / ActionFlyStop / ActionHoverStart (Actor::StartFlight / StopFlight / StartHover).
            { 0x03B4E3, Role::Takeoff }, { 0x03B4E4, Role::Land }, { 0x03B4E5, Role::Hover }, { 0x013457, Role::Shout }, { 0x004A56, Role::Reload }, { 0x004A57, Role::Aim },
            { 0x042650, Role::Dodge }, { 0x042651, Role::Dodge },
            // ActionInteractionEnter / Exit / ExitQuick: RefrInteraction::BeginInteraction / EndInteraction send them to the mount.
            { 0x02248F, Role::Mount }, { 0x02248D, Role::Dismount }, { 0x02248C, Role::Dismount } };
        const auto found = actions.find(action);
        return found == actions.end() ? std::nullopt : std::optional(found->second);
    }

    std::optional<Role> RoleForEvent(std::string_view animEvent)
    {
        const auto event = Lower(animEvent);
        const auto starts = [&](std::string_view prefix) { return event.starts_with(prefix); };
        if (event.empty()) {
            return std::nullopt;
        }
        if (starts("attackpower") || (starts("attack") && event.find("power") != std::string::npos)) {
            return Role::PowerAttack;
        }
        if (starts("attack") || starts("bashstart")) {
            return Role::Attack;
        }
        if (starts("weaponfire") || starts("fire")) {
            return Role::AttackRanged;
        }
        if (starts("recoil")) {
            return Role::Recoil;
        }
        if (starts("stagger") || starts("stumble")) {
            return Role::Stagger;
        }
        if (starts("death")) {
            return Role::Death;
        }
        if (starts("getup")) {
            return Role::GetUp;
        }
        if (starts("knockdown") || starts("ragdoll")) {
            return Role::Knockdown;
        }
        if (starts("flinch") || starts("hitreaction")) {
            return Role::HitReact;
        }
        if (starts("idle") || starts("specialidle")) {
            return Role::SpecialIdle;
        }
        if (starts("blockstart")) {
            return Role::Block;
        }
        return std::nullopt;
    }

    Role AttackRoleFor(std::string_view animEvent, bool powerFlag, bool hasPowerClips)
    {
        return hasPowerClips && (powerFlag || RoleForEvent(animEvent) == Role::PowerAttack) ? Role::PowerAttack : Role::Attack;
    }

    bool IsPaired(std::string_view animEvent)
    {
        const auto event = Lower(animEvent);
        return event.starts_with("pa_") || event.starts_with("paired") ||
            event.starts_with("killmove");
    }

    bool IsIdleStop(std::uint32_t action)
    {
        return action == 0x018BA8 || action == 0x07F8E3;
    }

    bool Busy(Role action)
    {
        return action != Role::SpecialIdle;
    }

    float FaceTargetTurn(float facing, float requestedRate, float speed, std::optional<Role> action, float seconds)
    {
        // shortcut: one rate for every race (Behemoth_Default_MT standing yaw, 90 deg/s); read the movement type's yaw if
        // a creature turns visibly too fast or slow.
        constexpr float rate = 1.5708F;
        const bool aimed = action && (*action == Role::Shout || *action == Role::Cast || *action == Role::AttackRanged || *action == Role::Aim);
        if (std::abs(requestedRate) > 0.05F || std::abs(facing) < 0.05F || (action ? !aimed : speed >= 5)) {
            return 0;
        }
        return std::clamp(facing, -rate * seconds, rate * seconds);
    }

    std::string_view JumpEvent(float speed, bool sprinting)
    {
        return sprinting ? "jumpSprint" : speed > 20 ? "jumpForward" : "jumpStanding";
    }

    std::string_view EndEvent(Role role)
    {
        switch (role) {
        case Role::Attack:
        case Role::AttackRanged:
            return "attackStop";
        case Role::PowerAttack:
            return "powerAttackStop";
        case Role::Recoil:
            return "recoilStop";
        case Role::Stagger:
            return "staggerStop";
        case Role::Death:
            return "DeathStop";
        case Role::GetUp:
            return "GetUpEnd";
        case Role::SpecialIdle:
            return "PickNewIdle";
        case Role::Equip:
            return "weaponDraw";
        case Role::Unequip:
            return "weaponSheathe";
        case Role::Reload:
            return "reloadComplete";  // ReloadCompleteHandler -> Actor::Reload moves rounds into the magazine
        default:
            return {};
        }
    }

    std::string_view StartEvent(Role role, const kf::Clip* clip)
    {
        switch (role) {
        case Role::Equip:
            return "BeginWeaponDraw";
        case Role::Unequip:
            return "BeginWeaponSheathe";
        case Role::GetUp:
            return "GetUpStart";
        case Role::Shout:
            return "BeginCastVoice";
        case Role::Cast:
            for (const auto& event : clip ? clip->events : std::vector<kf::Event>{}) {
                for (const auto& cue : ParseCues(event.text)) {
                    if (cue.kind == Cue::Kind::Cast) {
                        return cue.value == "Left" ? "BeginCastLeft" : cue.value == "Voice" ? "BeginCastVoice" : "BeginCastRight";
                    }
                }
            }
            return "BeginCastRight";
        default:
            return {};
        }
    }

    std::optional<Role> CanExecuteRole(std::uint32_t action)
    {
        switch (action) {
        case 0x013004:  // ActionLeftAttack
            return Role::Block;
        case 0x042650:  // ActionEvade
        case 0x042651:  // ActionDodge
            return Role::Dodge;
        case 0x0238E3:  // ActionFlipThrow
            return Role::AttackRanged;
        default:
            return std::nullopt;
        }
    }

    std::vector<std::string_view> FlightStartEvents(Role role)
    {
        // FlightTakeOff -> fly state 1, FlightHovering -> 3 (FlightTakeOffHandler / FlightHoveringHandler, OG 0xF6C4A0 / 0xF6C500).
        switch (role) {
        case Role::Takeoff:
            return { "FlightTakeOff" };
        case Role::Hover:
            return { "FlightHovering" };
        default:
            return {};
        }
    }

    std::vector<std::string_view> FlightEndEvents(Role role)
    {
        // FlightCruising -> 2; FlightLanded -> 0 (landed); FlightLandEnd -> Actor::EndDeferredKill (a deferred death goes through).
        switch (role) {
        case Role::Takeoff:
            return { "FlightCruising" };
        case Role::Land:
            return { "FlightLanded", "FlightLandEnd" };
        default:
            return {};
        }
    }

    std::vector<std::string> SetsForWeapon(std::uint32_t weaponType)
    {
        switch (weaponType) {
        case 0:
            return { "h2h" };
        case 1:
        case 2:
        case 3:
        case 4:
            return { "1hm" };
        case 5:
        case 6:
            return { "2hm" };
        case 9:
            // FO4 has one gun type; FNV splits pistols, rifles, automatics, heavy weapons and launchers.
            return { "2hr", "2ha", "1hp", "2hh", "2hl" };
        case 10:
        case 11:
            return { "1gt" };
        default:
            return {};
        }
    }

    std::string_view SetForLegacyGunKeyword(std::string_view editorID)
    {
        if (!editorID.ends_with("WeaponAnimationKeyword")) {
            return {};
        }
        // The converter's type folders (legacy_weapons.rs type_folder), GECK animation types 3-9.
        constexpr std::array<std::pair<std::string_view, std::string_view>, 7> kinds{ { { "_Pistol_", "1hp" }, { "_EnergyPistol_", "1hp" },
            { "_Rifle_", "2hr" }, { "_EnergyRifle_", "2hr" }, { "_AutomaticRifle_", "2ha" }, { "_TwoHandHandle_", "2hh" }, { "_Launcher_", "2hl" } } };
        for (const auto& [kind, set] : kinds) {
            if (editorID.find(kind) != std::string_view::npos) {
                return set;
            }
        }
        return {};
    }

    Transform Mix(const Transform& from, const Transform& to, float weight)
    {
        weight = std::clamp(weight, 0.0F, 1.0F);
        Transform result;
        for (std::size_t index = 0; index < 3; ++index) {
            result.translation[index] = std::lerp(from.translation[index], to.translation[index], weight);
        }
        result.rotation = kf::Slerp(from.rotation, to.rotation, weight);
        result.scale = std::lerp(from.scale, to.scale, weight);
        return result;
    }

    kf::Value<3> RootDelta(const kf::Clip& clip, float from, float to)
    {
        if (to >= from) {
            return Add(RootTranslation(clip, to), RootTranslation(clip, from), -1);
        }
        const auto tail = Add(RootTranslation(clip, clip.stop), RootTranslation(clip, from), -1);
        return Add(tail, Add(RootTranslation(clip, to), RootTranslation(clip, clip.start), -1));
    }

    float RootRise(const kf::Clip& clip, float from, float to)
    {
        const auto z = [&](float time) {
            for (const auto& track : clip.tracks) {
                if (track.bone == clip.accumulationRoot) {
                    const auto translation = kf::Sample(track, time).translation;
                    return translation ? (*translation)[2] : 0.0F;
                }
            }
            return 0.0F;
        };
        return to >= from ? z(to) - z(from) : z(clip.stop) - z(from) + z(to) - z(clip.start);
    }

    float LoopSpeed(const kf::Clip& clip)
    {
        const auto delta = RootDelta(clip, clip.start, clip.stop);
        const float seconds = (clip.stop - clip.start) / clip.frequency;
        return std::hypot(delta[0], delta[1]) / seconds;
    }

    float RootYawDelta(const kf::Clip& clip, float from, float to)
    {
        const auto wrap = [](float angle) { return std::remainder(angle, 2 * 3.14159265F); };
        if (to >= from) {
            return wrap(RootYaw(clip, to) - RootYaw(clip, from));
        }
        return wrap(RootYaw(clip, clip.stop) - RootYaw(clip, from)) + wrap(RootYaw(clip, to) - RootYaw(clip, clip.start));
    }

    namespace
    {
        enum class BlendKind { None, In, Out };

        // "Blend:6", "BlendIn: 3", "BlendOut:5" and the exporter typos "Blemd:", "Blen:", "Blent:", "BlendI:", "Blendn:", "Blend :".
        std::pair<BlendKind, float> ParseBlend(std::string_view text)
        {
            const auto lower = Lower(Trim(text));
            const auto colon = lower.find(':');
            if (colon == std::string::npos || !lower.starts_with("ble")) {
                return { BlendKind::None, 0.0F };
            }
            std::string key;
            for (const char c : std::string_view(lower).substr(0, colon)) {
                if (c != ' ') {
                    key.push_back(c);
                }
            }
            static constexpr std::array<std::string_view, 7> in{ "blend", "blendin", "blemd", "blen", "blent", "blendi", "blendn" };
            const auto kind = key == "blendout" ? BlendKind::Out
                : std::find(in.begin(), in.end(), key) != in.end() ? BlendKind::In : BlendKind::None;
            const auto number = Trim(std::string_view(lower).substr(colon + 1));
            float frames{};
            if (kind == BlendKind::None ||
                std::from_chars(number.data(), number.data() + number.size(), frames).ec != std::errc{} || frames < 0) {
                return { BlendKind::None, 0.0F };
            }
            return { kind, frames / 30.0F };
        }

        std::optional<float> FindBlend(const kf::Clip& clip, BlendKind kind)
        {
            for (const auto& event : clip.events) {
                if (const auto [found, seconds] = ParseBlend(event.text); found == kind) {
                    return seconds;
                }
            }
            return std::nullopt;
        }

        std::optional<Cue> ParseLine(std::string_view line)
        {
            line = Trim(line);
            const auto lower = Lower(line);
            const auto value = [&](std::size_t prefix) { return std::string(Trim(line.substr(prefix))); };
            using Kind = Cue::Kind;
            static const std::unordered_map<std::string, Kind> exact{ { "hit", Kind::Hit }, { "fire", Kind::Fire },
                { "eject", Kind::Eject }, { "hold", Kind::Hold }, { "release", Kind::Release }, { "attach", Kind::Attach },
                { "detach", Kind::Detach }, { "deathstop", Kind::DeathStop } };
            if (const auto found = exact.find(lower); found != exact.end()) {
                return Cue{ found->second, {} };
            }
            static constexpr std::array<std::string_view, 4> feet{ "FootLeft", "FootRight", "FootFront", "FootBack" };
            for (const auto foot : feet) {
                if (lower == Lower(foot)) {
                    return Cue{ Kind::Foot, std::string(foot) };
                }
            }
            if (lower.starts_with("sound:") && !value(6).empty()) {
                return Cue{ Kind::Sound, value(6) };
            }
            if (lower.starts_with("enum:")) {
                auto slot = value(5);
                if (Lower(slot).starts_with("camerashake")) {
                    return Cue{ Kind::CameraShake, std::string(Trim(std::string_view(slot).substr(11))) };
                }
                return slot.empty() ? std::nullopt : std::optional(Cue{ Kind::Slot, std::move(slot) });
            }
            if (lower.starts_with("prn:") && !value(4).empty()) {
                return Cue{ Kind::Node, value(4) };
            }
            if (lower.starts_with("castfire:")) {
                auto side = value(9);
                return side.empty() ? std::nullopt : std::optional(Cue{ Kind::Cast, std::move(side) });
            }
            if (lower.starts_with("camerashake:")) {
                return Cue{ Kind::CameraShake, value(12) };
            }
            return std::nullopt;
        }

        bool IsLoopStart(std::string_view text)
        {
            const auto lower = Lower(Trim(text));
            return lower == "loopstart" || lower == "startloop" || lower == "loop";
        }

        bool IsLoopEnd(std::string_view text)
        {
            const auto lower = Lower(Trim(text));
            return lower == "loopend" || lower == "endloop" || lower == "loopstop";
        }
    }

    float BlendSeconds(const kf::Clip& clip)
    {
        return FindBlend(clip, BlendKind::In).value_or(0.2F);
    }

    float BlendOutSeconds(const kf::Clip& clip)
    {
        return FindBlend(clip, BlendKind::Out).value_or(BlendSeconds(clip));
    }

    kf::Clip HoldPoseClip()
    {
        // Advance fires keys after the start time only, so the shot is one frame in.
        return { .name = "hold_pose", .stop = 0.5F, .events = { { 1.0F / 30, "Fire" } } };
    }

    bool IsAttackLoop(const kf::Clip& clip)
    {
        return clip.cycle == kf::Cycle::Loop && std::ranges::none_of(clip.events, [](const kf::Event& event) {
            return IsLoopStart(event.text) || IsLoopEnd(event.text) || std::ranges::any_of(ParseCues(event.text), [](const Cue& cue) {
                return cue.kind == Cue::Kind::Fire || cue.kind == Cue::Kind::Release || cue.kind == Cue::Kind::Hit;
            });
        });
    }

    std::array<std::string, 3> NodeSpellings(const std::string& name)
    {
        std::string bare = name.starts_with("##") ? name.substr(2) : name;
        return { name, bare, bare.substr(0, bare.rfind(':')) };
    }

    std::string_view FootSoundSlot(std::string_view tag)
    {
        return tag.starts_with("Foot") ? tag.substr(4) : tag;
    }

    std::optional<std::string_view> RoleSoundSlot(Role role)
    {
        switch (role) {
        case Role::Death:
            return "Death";
        case Role::HitReact:
        case Role::Stagger:
        case Role::Recoil:
        case Role::Knockdown:
            return "Hit";
        case Role::Attack:
        case Role::PowerAttack:
            return "Attack";
        case Role::Shout:
            return "Voice";
        default:
            return std::nullopt;
        }
    }

    std::vector<Cue> ParseCues(std::string_view text)
    {
        std::vector<Cue> cues;
        while (!text.empty()) {
            const auto end = text.find_first_of("\r\n");
            if (auto cue = ParseLine(text.substr(0, end))) {
                cues.push_back(std::move(*cue));
            }
            if (end == std::string_view::npos) {
                break;
            }
            text.remove_prefix(end + 1);
        }
        return cues;
    }

    ClipSet::ClipSet(std::vector<kf::Clip> source, std::vector<ClipInfo> sourceInfos) : clips(std::move(source)), infos(std::move(sourceInfos))
    {
        const auto listed = infos.size();
        if (listed > clips.size()) {
            throw std::invalid_argument("more ClipInfos than clips");
        }
        infos.resize(clips.size(), { Role::SpecialIdle });
        for (std::size_t index = 0; index < clips.size(); ++index) {
            const auto& info = infos[index];
            if (index < listed) {
                byRole[static_cast<std::size_t>(info.role)].push_back(index);
                byKey[{ info.role, info.set, info.variant }].push_back(index);
            }
            speeds.push_back(LoopSpeed(clips[index]));
            auto& tracks = trackIndex.emplace_back();
            for (std::size_t track = 0; track < clips[index].tracks.size(); ++track) {
                tracks.emplace(clips[index].tracks[track].bone, track);
            }
            std::optional<float> loopStart, loopEnd;
            for (const auto& event : clips[index].events) {
                if (IsLoopStart(event.text) && !loopStart) {
                    loopStart = event.time;
                } else if (IsLoopEnd(event.text) && !loopEnd) {
                    loopEnd = event.time;
                }
            }
            loops.push_back(loopStart && loopEnd && *loopEnd > *loopStart ? std::optional(std::pair(*loopStart, *loopEnd)) : std::nullopt);
            if (info.role == Role::AttackRanged && IsAttackLoop(clips[index])) {
                loops.back() = std::pair(clips[index].start, clips[index].stop);
            }
        }
    }

    int PitchVariant(std::string_view clipName)
    {
        auto name = Lower(clipName);
        if (name.size() > 2 && name[name.size() - 2] == '_') {
            name.resize(name.size() - 2);  // AttackRightUp_b
        }
        return name.ends_with("up") ? 1 : name.ends_with("down") ? -1 : 0;
    }

    int WantedPitchVariant(float aimPitch)
    {
        // FNV blends its Up/Down attack and aim layers by aim pitch; the bridge plays the nearest one whole.
        constexpr float threshold = 0.4F;  // about 23 degrees, half way to the layers' aim
        return aimPitch > threshold ? 1 : aimPitch < -threshold ? -1 : 0;
    }

    std::vector<std::size_t> ClipSet::Styled(Role role, const Style& style) const
    {
        auto order = style.sets;
        order.insert(order.end(), { "mt", "default" });
        for (const auto& variant : { style.variant, std::string("normal") }) {
            for (const auto& name : order) {
                if (const auto found = byKey.find({ role, name, variant }); found != byKey.end()) {
                    return found->second;
                }
            }
        }
        return {};
    }

    namespace
    {
        std::vector<std::size_t> PitchMatched(const std::vector<kf::Clip>& clips, std::vector<std::size_t> candidates, Role role, float aimPitch)
        {
            if (role == Role::Attack || role == Role::PowerAttack || role == Role::AttackRanged || role == Role::Aim) {
                const int wanted = WantedPitchVariant(aimPitch);
                std::vector<std::size_t> pitched;
                std::ranges::copy_if(candidates, std::back_inserter(pitched), [&](std::size_t clip) { return PitchVariant(clips[clip].name) == wanted; });
                if (!pitched.empty()) {
                    return pitched;
                }
            }
            return candidates;
        }
    }

    std::vector<std::size_t> ClipSet::Candidates(Role role, const Style& style) const
    {
        return PitchMatched(clips, Unpitched(role, style), role, style.aimPitch);
    }

    std::vector<std::size_t> ClipSet::Stance(Role role, const Style& style) const
    {
        return PitchMatched(clips, Styled(role, style), role, style.aimPitch);
    }

    std::vector<std::size_t> ClipSet::Unpitched(Role role, const Style& style) const
    {
        if (auto styled = Styled(role, style); !styled.empty()) {
            return styled;
        }
        for (const auto& variant : { style.variant, std::string("normal") }) {
            std::vector<std::size_t> any;
            for (const auto clip : byRole[static_cast<std::size_t>(role)]) {
                if (infos[clip].variant == variant) {
                    any.push_back(clip);
                }
            }
            if (!any.empty()) {
                return any;
            }
        }
        return byRole[static_cast<std::size_t>(role)];
    }

    std::optional<std::size_t> ClipSet::ForEvent(Role role, std::string_view event) const
    {
        const auto wanted = Lower(event);
        std::optional<std::size_t> other;
        for (std::size_t clip = 0; clip < infos.size(); ++clip) {
            if (!infos[clip].event.empty() && Lower(infos[clip].event) == wanted) {
                if (infos[clip].role == role) {
                    return clip;
                }
                other = other.value_or(clip);
            }
        }
        return other;
    }

    std::optional<AttackTiming> TimingFor(const kf::Clip& clip)
    {
        for (const auto& event : clip.events) {
            const auto cues = ParseCues(event.text);
            if (std::ranges::any_of(cues, [](const Cue& cue) { return cue.kind == Cue::Kind::Hit; })) {
                return AttackTiming{ (event.time - clip.start) / clip.frequency, RootDelta(clip, clip.start, event.time),
                    RootDelta(clip, clip.start, clip.stop), 1 };
            }
        }
        return std::nullopt;
    }

    std::optional<AttackTiming> ClipSet::Timing(Role role, std::string_view event, const Style& style) const
    {
        const auto tagged = event.empty() ? std::nullopt : ForEvent(role, event);
        const auto candidates = tagged ? std::vector<std::size_t>{ *tagged } : Candidates(role, style);
        AttackTiming sum{};
        for (const auto clip : candidates) {
            if (const auto timing = TimingFor(clips[clip])) {
                sum.hitSeconds += timing->hitSeconds;
                sum.toHit = Add(sum.toHit, timing->toHit);
                sum.total = Add(sum.total, timing->total);
                ++sum.clips;
            }
        }
        if (!sum.clips) {
            return std::nullopt;
        }
        const float scale = 1.0F / static_cast<float>(sum.clips);
        return AttackTiming{ sum.hitSeconds * scale, Add({}, sum.toHit, scale), Add({}, sum.total, scale), sum.clips };
    }

    const kf::Track* ClipSet::Find(std::size_t clip, const std::string& bone) const
    {
        const auto found = trackIndex[clip].find(bone);
        return found == trackIndex[clip].end() ? nullptr : &clips[clip].tracks[found->second];
    }

    Animator::Animator(const ClipSet& clips, std::uint32_t seed) : set(&clips), random(seed)
    {
        StartBase(Role::Idle, {});
    }

    std::size_t Animator::Pick(const std::vector<std::size_t>& candidates)
    {
        if (candidates.empty()) {
            return none;
        }
        return candidates[std::uniform_int_distribution<std::size_t>(0, candidates.size() - 1)(random)];
    }

    Role Animator::ChooseBase(const Inputs& inputs) const
    {
        // Hysteresis: combat AI heading and speed jitter around a single threshold flipped idle/turn/walk every frame (sentry bot:
        // up to 44 base switches a second), and each switch restarts the cross-fade from the last pose.
        const bool standing = baseRole == Role::Idle || baseRole == Role::Hover || baseRole == Role::TurnLeft || baseRole == Role::TurnRight;
        if (inputs.speed < (standing ? 10.0F : 6.0F)) {
            const float rightTurn = baseRole == Role::TurnRight ? 0.4F : 0.8F;
            const float leftTurn = baseRole == Role::TurnLeft ? 0.4F : 0.8F;
            if (inputs.yawRate > rightTurn && set->Has(Role::TurnRight)) {
                return Role::TurnRight;
            }
            if (inputs.yawRate < -leftTurn && set->Has(Role::TurnLeft)) {
                return Role::TurnLeft;
            }
            if (inputs.style.variant == "fly" && set->Has(Role::Hover) && set->Candidates(Role::Idle, inputs.style).empty()) {
                return Role::Hover;
            }
            return Role::Idle;
        }
        if (inputs.backward && set->Has(Role::Backward)) {
            return Role::Backward;
        }
        if (std::abs(inputs.lateral) > inputs.speed * 0.7F) {
            const auto side = inputs.lateral > 0 ? Role::StrafeRight : Role::StrafeLeft;
            if (set->Has(side)) {
                return side;
            }
        }
        const auto gait = ChooseGait(inputs);
        return gait == none ? Role::Idle : set->Info(gait).role;
    }

    namespace
    {
        bool IsForwardGait(Role role) { return role == Role::Walk || role == Role::Run || role == Role::Sprint; }
        bool IsLocomotion(Role role) { return (role >= Role::Walk && role <= Role::StrafeRight) || role == Role::Sprint; }
        // Clips within 10% of each other's root speed are variants of one gait (Pick chooses among them).
        bool SameGait(float a, float b) { return std::abs(std::log(std::max(a, 1.0F) / std::max(b, 1.0F))) < std::log(1.1F); }
    }

    std::size_t Animator::ChooseGait(const Inputs& inputs) const
    {
        // Nearest root speed on a log scale. Between two gaits the switch point is the geometric mean, which gives either clip
        // the same rate factor (FNV deathclaw 120/600 -> 268, rate 2.2 / 0.45; the arithmetic mean asked walk for 3x and slid).
        // It also orders a horse's walk / trot / run / sprint. The current gait is kept unless another is 10% closer in speed
        // terms (2 log 1.1 in distance), which stops flapping at a switch speed.
        const auto distance = [&](std::size_t clip) { return std::abs(std::log(std::max(set->Speed(clip), 1.0F) / std::max(inputs.speed, 1.0F))); };
        std::size_t best = none;
        bool currentCandidate = false;
        for (const auto role : { Role::Walk, Role::Run, Role::Sprint }) {
            for (const auto clip : set->Candidates(role, inputs.style)) {
                currentCandidate |= clip == current.clip;
                if (best == none || distance(clip) < distance(best)) {
                    best = clip;
                }
            }
        }
        if (best != none && currentCandidate && IsForwardGait(baseRole) && distance(current.clip) <= distance(best) + 2 * std::log(1.1F)) {
            return current.clip;
        }
        return best;
    }

    void Animator::StartBase(Role role, const Style& style, std::size_t gait)
    {
        auto candidates = set->Candidates(role, style);
        if (gait != none) {
            std::erase_if(candidates, [&](std::size_t clip) { return !SameGait(set->Speed(clip), set->Speed(gait)); });
        }
        baseStyle = style;
        if (current.clip != none && role == baseRole && std::find(candidates.begin(), candidates.end(), current.clip) != candidates.end()) {
            return;
        }
        const auto next = Pick(candidates);
        if (next == current.clip && current.clip != none) {
            baseRole = role;
            return;
        }
        float time = next == none ? 0 : set->Clips()[next].start;
        if (next != none && current.clip != none && IsLocomotion(role) && IsLocomotion(baseRole)) {
            const auto& from = set->Clips()[current.clip];
            const auto& to = set->Clips()[next];
            time = to.start + (current.time - from.start) / (from.stop - from.start) * (to.stop - to.start);
        }
        previous = current;
        previousWeight = previous.clip == none ? 0.0F : 1.0F;
        fadeSeconds = next == none ? 0.2F : std::max(BlendSeconds(set->Clips()[next]), 1.0F / 30);
        current = { next, time };
        baseRole = role;
    }

    bool Animator::Request(Role role, const Style& style, std::string_view event)
    {
        if (holding) {
            return false;
        }
        std::optional<std::size_t> clip;
        if (!event.empty()) {
            // The style's own tagged clip first: a dragon's ground and hover exhale both answer shoutRelease.
            const auto candidates = set->Candidates(role, style);
            for (const auto candidate : candidates) {
                if (Lower(set->Info(candidate).event) == Lower(event)) {
                    clip = candidate;
                    break;
                }
            }
            // A fly/swim/hurt variant with clips of its own outranks another variant's event match: a flying dragon's race
            // attack event names a ground bite.
            const bool ownVariant = style.variant != "normal" && !candidates.empty() && set->Info(candidates.front()).variant == style.variant;
            clip = clip || ownVariant ? clip : set->ForEvent(role, event);
        }
        const bool named = clip.has_value();
        if (!clip) {
            const auto picked = Pick(set->Candidates(role, style));
            if (picked == none) {
                return false;
            }
            clip = picked;
        }
        action = { *clip, set->Clips()[*clip].start };
        actionRole = role;
        actionWeight = 0;
        deathStopSeen = false;
        cancelling = false;
        anchored = role == Role::SpecialIdle && named;
        resting = false;
        return true;
    }

    void Animator::Rest(std::size_t clip)
    {
        Wake(clip);
        resting = true;
    }

    void Animator::Wake(std::size_t clip)
    {
        action = { clip, set->Clips()[clip].start };
        actionRole = Role::SpecialIdle;
        actionWeight = 1;
        deathStopSeen = false;
        cancelling = false;
        anchored = true;
        resting = false;
    }

    void Animator::StopAction()
    {
        if (!holding) {
            action = {};
            actionWeight = 0;
        }
    }

    std::optional<Role> Animator::ActionRole() const
    {
        return action.clip == none ? std::nullopt : std::optional(actionRole);
    }

    void Animator::Advance(Play& play, float seconds, float rate, bool loop, Output* output, bool rootMotion, float weight,
        std::optional<std::pair<float, float>> region)
    {
        if (play.clip == none) {
            return;
        }
        const auto& clip = set->Clips()[play.clip];
        const float from = play.time;
        float to = from + seconds * rate * clip.frequency;
        const float loopStart = region ? region->first : clip.start;
        const float loopStop = region ? region->second : clip.stop;
        const bool looping = (loop || region) && from <= loopStop;
        const bool wrapped = looping && to > loopStop;
        if (wrapped) {
            to = loopStart + std::fmod(to - loopStart, loopStop - loopStart);
        } else {
            to = std::min(to, clip.stop);
        }
        if (output && seconds > 0) {
            for (const auto& event : clip.events) {
                const bool crossed = wrapped ? ((event.time > from && event.time <= loopStop) || (event.time >= loopStart && event.time <= to))
                                             : (event.time > from && event.time <= to);
                if (crossed) {
                    for (auto& cue : ParseCues(event.text)) {
                        output->cues.push_back(std::move(cue));
                    }
                }
            }
            if (rootMotion) {
                const auto delta = wrapped ? Add(RootDelta(clip, from, loopStop), RootDelta(clip, loopStart, to)) : RootDelta(clip, from, to);
                output->rootDelta = Add(output->rootDelta, delta, weight);
                output->rise += (wrapped ? RootRise(clip, from, loopStop) + RootRise(clip, loopStart, to) : RootRise(clip, from, to)) * weight;
            }
        }
        play.time = to;
    }

    Output Animator::Update(const Inputs& inputs)
    {
        Output output;
        const float seconds = std::max(inputs.seconds, 0.0F);
        const auto role = ChooseBase(inputs);
        const auto gait = IsForwardGait(role) ? ChooseGait(inputs) : none;
        if (role != baseRole || inputs.style.sets != baseStyle.sets || inputs.style.variant != baseStyle.variant ||
            (gait != none && current.clip != none && !SameGait(set->Speed(gait), set->Speed(current.clip)))) {
            StartBase(role, inputs.style, gait);
        }
        float rate = 1;
        const bool locomotion = IsLocomotion(baseRole);
        if (locomotion && !inputs.driveLocomotion && current.clip != none && set->Speed(current.clip) > 1) {
            // Feet keep pace with the body only while rate = speed / clip root speed; the clamp only guards absurd values.
            // Backpedal/strafe clips have no run variant: at 3x (troll mtwalkbackward 83 u/s during attacks) they read as fast-forward,
            // so past 2x their feet slide instead.
            const bool sideways = baseRole == Role::Backward || baseRole == Role::StrafeLeft || baseRole == Role::StrafeRight;
            rate = std::clamp(inputs.speed / set->Speed(current.clip), 0.3F, sideways ? 2.0F : 3.0F);
        }
        baseRate = rate;
        const float baseFrom = current.time;
        Advance(current, seconds, rate, true, &output, inputs.driveLocomotion && locomotion, 1);
        if ((baseRole == Role::TurnLeft || baseRole == Role::TurnRight) && current.clip != none && seconds > 0) {
            output.yawDelta = RootYawDelta(set->Clips()[current.clip], baseFrom, current.time);
        }
        if (previous.clip != none) {
            Advance(previous, seconds, 1, true, nullptr, false, 0);
            previousWeight -= seconds / fadeSeconds;
            if (previousWeight <= 0) {
                previous = {};
                previousWeight = 0;
            }
        }
        // shortcut: a pitch-variant switch (level <-> Up/Down) snaps to the new clip; add a cross-fade if it shows.
        const auto stances = inputs.stance ? set->Stance(*inputs.stance, inputs.style) : std::vector<std::size_t>{};
        constexpr float stanceFade = 0.25F;
        if (!stances.empty()) {
            if (std::ranges::find(stances, stance.clip) == stances.end()) {
                const auto next = Pick(stances);
                stance = { next, set->Clips()[next].start };
            }
            stanceWeight = std::min(1.0F, stanceWeight + seconds / stanceFade);
        } else {
            stanceWeight -= seconds / stanceFade;
        }
        if (stanceWeight <= 0) {
            stance = {};
            stanceWeight = 0;
        }
        Advance(stance, seconds, 1, true, nullptr, false, 0);
        if (action.clip != none && !holding) {
            const auto& clip = set->Clips()[action.clip];
            const float blendIn = std::max(BlendSeconds(clip), 1.0F / 30);
            const float blendOut = std::max(BlendOutSeconds(clip), 1.0F / 30);
            const auto first = output.cues.size();
            // Only attacks hold their loop region in reach; a looping special idle (CrouchLoop) would never end.
            const bool attack = actionRole == Role::Attack || actionRole == Role::PowerAttack || actionRole == Role::AttackRanged;
            const auto region = inputs.sustain && attack ? set->LoopRegion(action.clip) : std::nullopt;
            Advance(action, seconds, 1, resting, &output, !resting, 1, region);
            deathStopSeen |= std::any_of(output.cues.begin() + static_cast<std::ptrdiff_t>(first), output.cues.end(),
                [](const Cue& cue) { return cue.kind == Cue::Kind::DeathStop; });
            // A special idle is a standing fidget: moving fades it out, or its in-place legs slide over the ground.
            cancelling |= !anchored && actionRole == Role::SpecialIdle && baseRole != Role::Idle && baseRole != Role::Hover;
            actionWeight = cancelling ? actionWeight - seconds / blendOut : std::min(1.0F, actionWeight + seconds / blendIn);
            // A held loop that runs to the clip's end (AttackLoop) wraps there instead of fading out and ending every cycle.
            const bool heldToEnd = resting || (region && region->second >= clip.stop);
            if (actionRole != Role::Death && !heldToEnd) {
                actionWeight = std::min(actionWeight, (clip.stop - action.time) / clip.frequency / blendOut);
            }
            if (cancelling && actionWeight <= 0) {
                action = {};
                actionWeight = 0;
                cancelling = false;
            } else if (action.time >= clip.stop && !heldToEnd) {
                output.finished = actionRole;
                output.finishedHadDeathStop = deathStopSeen;
                if (actionRole == Role::Death) {
                    holding = true;
                    actionWeight = 1;
                } else {
                    action = {};
                    actionWeight = 0;
                }
            }
        }
        return output;
    }

    std::vector<Animator::PropertyValue> Animator::Properties() const
    {
        std::vector<PropertyValue> values;
        for (const auto* play : { &current, &action }) {
            if (play->clip == none || (play == &action && actionWeight < 0.5F)) {
                continue;
            }
            for (const auto& track : set->Clips()[play->clip].properties) {
                values.push_back({ &track, kf::SampleProperty(track, play->time) });
            }
        }
        return values;
    }

    Transform Animator::SampleOrRest(const Play& play, const std::string& bone, const Transform& rest) const
    {
        const auto* track = play.clip == none ? nullptr : set->Find(play.clip, bone);
        if (!track) {
            return rest;
        }
        const auto pose = kf::SampleInPlace(set->Clips()[play.clip], *track, play.time);
        return { pose.translation.value_or(rest.translation), pose.rotation.value_or(rest.rotation),
            pose.scale ? (*pose.scale)[0] : rest.scale };
    }

    Transform Animator::Evaluate(const std::string& bone, const Transform& rest) const
    {
        const auto* clip = BaseClip();
        if (clip && bone == clip->accumulationRoot) {
            // Idle and attack omit this track; retaining its bind height lifts the entire actor.
            return {};
        }
        auto pose = SampleOrRest(current, bone, rest);
        if (previous.clip != none && previousWeight > 0) {
            pose = Mix(SampleOrRest(previous, bone, rest), pose, 1 - previousWeight);
        }
        const auto* base = current.clip == none ? nullptr : set->Find(current.clip, bone);
        // NiControllerSequence::AttachInterpolators inherits activation priority for 0xFF; ours is zero.
        const auto priority = [](const auto* value) { return value->priority == 255 ? 0 : value->priority; };
        for (const auto& [play, weight] : { std::pair{ &stance, stanceWeight }, std::pair{ &action, actionWeight } }) {
            if (play->clip == none || weight <= 0) {
                continue;
            }
            if (const auto* track = set->Find(play->clip, bone); track && (!base || priority(track) >= priority(base))) {
                pose = Mix(pose, SampleOrRest(*play, bone, rest), weight);
            }
        }
        return pose;
    }

    bool Animator::HeadTrack() const
    {
        // Fallout3.exe drops the look target while the blended curve is at least 90: a high value gives the head to the clip.
        // It reads no curve as tracking on.
        constexpr float clipOwnsHead = 90;
        const auto sample = [this](const Play& play) {
            return play.clip == none ? std::nullopt : kf::SampleHeadTrack(set->Clips()[play.clip], play.time);
        };
        const auto base = sample(current);
        const auto over = sample(action);
        const float curve = base && over ? std::lerp(*base, *over, actionWeight) : over.value_or(base.value_or(0));
        return curve < clipOwnsHead;
    }

    std::uint8_t Animator::Priority(const std::string& bone) const
    {
        std::uint8_t highest{};
        for (const auto* play : { &current, &stance, &action }) {
            if (play->clip == none || (play == &action && actionWeight <= 0) || (play == &stance && stanceWeight <= 0)) {
                continue;
            }
            if (const auto* track = set->Find(play->clip, bone); track && track->priority != 255) {
                highest = std::max(highest, track->priority);
            }
        }
        return highest;
    }

    bool Animator::Keys(const std::string& bone) const
    {
        return std::ranges::any_of(std::array{ std::pair{ &current, 1.0F }, std::pair{ &previous, previousWeight }, std::pair{ &stance, stanceWeight },
                                       std::pair{ &action, actionWeight } },
            [&](const auto& entry) { return entry.first->clip != none && entry.second > 0 && set->Find(entry.first->clip, bone); });
    }

    float TalkTime(const kf::Clip& clip, float openness)
    {
        return clip.start + std::clamp(openness, 0.0F, 1.0F) * (clip.stop - clip.start);
    }

    float TalkFlap(float openness, float seconds, float length, bool& opening)
    {
        openness += (opening ? 1 : -1) * seconds / std::max(length, 1e-3F);
        if (openness >= 1 || openness <= 0) {
            opening = openness <= 0;
        }
        return std::clamp(openness, 0.0F, 1.0F);
    }

    std::array<kf::Value<3>, 3> HeadTrackLocal(const std::array<kf::Value<3>, 3>& local,
        const std::array<kf::Value<3>, 3>& parentWorld, float heading, float yaw, float pitch)
    {
        const kf::Value<3> right{ std::cos(heading), -std::sin(heading), 0 };
        const auto delta = Product(AxisAngle({ 0, 0, 1 }, -yaw), AxisAngle(right, pitch));
        // Entries store the transpose of the column-vector rotation (verified on a logged calf: entry = std(q)^T).
        const auto parent = Transpose(parentWorld);
        const auto result = Product(Product(Transpose(parent), Product(delta, parent)), Transpose(local));
        return Transpose(result);
    }

    std::array<kf::Value<3>, 3> AimLocal(const std::array<kf::Value<3>, 3>& local, const std::array<kf::Value<3>, 3>& parentWorld,
        const kf::Value<3>& forward, const kf::Value<3>& target, float limit, float weight)
    {
        // Same layout as HeadTrackLocal: entries are the transpose of the column-vector rotation R, and R_world = R_parent * R_local.
        const auto parent = Transpose(parentWorld);
        const auto world = Product(parent, Transpose(local));
        kf::Value<3> current{};
        for (std::size_t row = 0; row < 3; ++row) {
            current[row] = world[row][0] * forward[0] + world[row][1] * forward[1] + world[row][2] * forward[2];
        }
        const auto length = [](const kf::Value<3>& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
        const float currentLength = length(current), targetLength = length(target);
        if (currentLength < 1e-6F || targetLength < 1e-6F) {
            return local;
        }
        const kf::Value<3> from{ current[0] / currentLength, current[1] / currentLength, current[2] / currentLength };
        const kf::Value<3> to{ target[0] / targetLength, target[1] / targetLength, target[2] / targetLength };
        kf::Value<3> axis{ from[1] * to[2] - from[2] * to[1], from[2] * to[0] - from[0] * to[2], from[0] * to[1] - from[1] * to[0] };
        const float sine = length(axis);
        if (sine < 1e-6F) {
            return local;
        }
        axis = { axis[0] / sine, axis[1] / sine, axis[2] / sine };
        const float angle = std::min(std::atan2(sine, from[0] * to[0] + from[1] * to[1] + from[2] * to[2]), limit) * weight;
        return Transpose(Product(Transpose(parent), Product(AxisAngle(axis, angle), world)));
    }

    Native Compose(const Native& parent, const Native& local)
    {
        // NiAVObject world update on raw NiMatrix3 entries: world = parent * local, points are rotated row by row
        // (rotated[row] = entry[row] . point). Vanilla FO4 body bone stubs equal their skeleton composed this way.
        Native world;
        world.rotate = Product(parent.rotate, local.rotate);
        for (std::size_t row = 0; row < 3; ++row) {
            float rotated{};
            for (std::size_t index = 0; index < 3; ++index) {
                rotated += parent.rotate[row][index] * local.translate[index];
            }
            world.translate[row] = parent.translate[row] + parent.scale * rotated;
        }
        world.scale = parent.scale * local.scale;
        return world;
    }

    Native Relative(const Native& world, const Native& parent)
    {
        Native local;
        local.rotate = Product(Transpose(parent.rotate), world.rotate);
        for (std::size_t row = 0; row < 3; ++row) {
            float rotated{};
            for (std::size_t index = 0; index < 3; ++index) {
                rotated += parent.rotate[index][row] * (world.translate[index] - parent.translate[index]);
            }
            local.translate[row] = rotated / parent.scale;
        }
        local.scale = world.scale / parent.scale;
        return local;
    }

    kf::Value<4> QuaternionFromNative(const std::array<kf::Value<3>, 3>& native)
    {
        const auto a = Transpose(native);
        const float trace = a[0][0] + a[1][1] + a[2][2];
        kf::Value<4> q;
        if (trace > 0) {
            const float s = std::sqrt(trace + 1) * 2;
            q = { s / 4, (a[2][1] - a[1][2]) / s, (a[0][2] - a[2][0]) / s, (a[1][0] - a[0][1]) / s };
        } else if (a[0][0] > a[1][1] && a[0][0] > a[2][2]) {
            const float s = std::sqrt(1 + a[0][0] - a[1][1] - a[2][2]) * 2;
            q = { (a[2][1] - a[1][2]) / s, s / 4, (a[0][1] + a[1][0]) / s, (a[0][2] + a[2][0]) / s };
        } else if (a[1][1] > a[2][2]) {
            const float s = std::sqrt(1 + a[1][1] - a[0][0] - a[2][2]) * 2;
            q = { (a[0][2] - a[2][0]) / s, (a[0][1] + a[1][0]) / s, s / 4, (a[1][2] + a[2][1]) / s };
        } else {
            const float s = std::sqrt(1 + a[2][2] - a[0][0] - a[1][1]) * 2;
            q = { (a[1][0] - a[0][1]) / s, (a[0][2] + a[2][0]) / s, (a[1][2] + a[2][1]) / s, s / 4 };
        }
        return kf::Normalize(q);
    }
}
