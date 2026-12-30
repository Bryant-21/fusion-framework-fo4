#include "Catalog.h"
#include "fusionframework/Config.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>

namespace bridge::catalog
{
    std::optional<FormKey> ParseFormKey(std::string_view text)
    {
        const auto colon = text.find(':');
        if (colon == std::string_view::npos || colon == 0 || colon > 8 || colon + 1 == text.size()) {
            return std::nullopt;
        }
        FormKey key;
        const auto digits = text.substr(0, colon);
        if (std::from_chars(digits.data(), digits.data() + digits.size(), key.id, 16).ptr != digits.data() + digits.size() ||
            key.id > 0xFFFFFF) {
            return std::nullopt;
        }
        key.plugin = text.substr(colon + 1);
        return key;
    }

    namespace
    {
        FormKey RequireFormKey(const nlohmann::json& value, std::string_view field)
        {
            const auto key = value.is_string() ? ParseFormKey(value.get<std::string>()) : std::nullopt;
            if (!key) {
                throw std::runtime_error("Invalid form key in " + std::string(field));
            }
            return *key;
        }

        std::filesystem::path RequireRelativePath(const nlohmann::json& value, std::string_view field)
        {
            if (!value.is_string()) {
                throw std::runtime_error(std::string(field) + " must be a relative path");
            }
            const auto text = value.get<std::string>();
            const std::filesystem::path path(std::u8string(text.begin(), text.end()));
            if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory() ||
                std::any_of(path.begin(), path.end(), [](const auto& part) { return part == ".."; })) {
                throw std::runtime_error(std::string(field) + " must stay inside Data: " + text);
            }
            return path;
        }

        template <std::size_t N>
        std::string RequireOneOf(const nlohmann::json& entry, const char* field, const std::array<std::string_view, N>& allowed,
            std::string fallback)
        {
            const auto found = entry.find(field);
            if (found == entry.end()) {
                return fallback;
            }
            const auto value = found->get<std::string>();
            if (std::find(allowed.begin(), allowed.end(), value) == allowed.end()) {
                throw std::runtime_error(std::string("Unknown ") + field + ": " + value);
            }
            return value;
        }

        std::vector<ClipEntry> ParseClips(const nlohmann::json& owner)
        {
            std::vector<ClipEntry> clips;
            const auto found = owner.find("clips");
            if (found == owner.end()) {
                return clips;
            }
            for (const auto& entry : *found) {
                ClipEntry clip;
                clip.holdPose = entry.value("hold_pose", false);
                const auto& file = entry.at("file");
                if (!clip.holdPose || !file.is_string() || !file.get<std::string>().empty()) {
                    clip.file = RequireRelativePath(file, "clips.file");
                }
                clip.sequence = entry.value("sequence", "");
                clip.role = RequireOneOf(entry, "role", roles, "");
                if (clip.role.empty()) {
                    throw std::runtime_error("clip without role: " + fusionframework::config::Utf8(clip.file));
                }
                clip.set = RequireOneOf(entry, "set", sets, "default");
                clip.variant = RequireOneOf(entry, "variant", variants, "normal");
                clip.event = entry.value("attack_event", "");
                clips.push_back(std::move(clip));
            }
            return clips;
        }

        SoundSlots ParseSlots(const nlohmann::json& owner)
        {
            SoundSlots slots;
            if (const auto sounds = owner.find("sounds"); sounds != owner.end()) {
                for (const auto& [slot, value] : sounds->items()) {
                    if (std::find(soundSlots.begin(), soundSlots.end(), slot) == soundSlots.end()) {
                        throw std::runtime_error("Unknown sound slot: " + slot);
                    }
                    auto& keys = slots[slot];
                    for (const auto& key : value.is_array() ? value : nlohmann::json::array({ value })) {
                        keys.push_back(RequireFormKey(key, "sounds." + slot));
                    }
                    if (keys.empty()) {
                        throw std::runtime_error("sounds." + slot + " is empty");
                    }
                }
            }
            return slots;
        }
    }

    File Parse(std::string_view text)
    {
        const auto json = nlohmann::json::parse(text);
        File file;
        file.plugin = json.at("plugin").get<std::string>();
        for (const auto& entry : json.at("creatures")) try {
            Creature creature;
            creature.race = RequireFormKey(entry.at("race"), "race");
            if (const auto ground = entry.find("ground_race"); ground != entry.end()) {
                creature.groundRace = RequireFormKey(*ground, "ground_race");
            }
            creature.clipRoot = RequireRelativePath(entry.at("clip_root"), "clip_root");
            creature.format = RequireOneOf(entry, "format", std::array<std::string_view, 2>{ "kf", "b21clip" }, "kf");
            creature.reach = entry.value("reach", creature.reach);
            if (!std::isfinite(creature.reach) || creature.reach <= 0) {
                throw std::runtime_error("reach must be positive");
            }
            creature.headBone = entry.value("head_bone", creature.headBone);
            if (const auto look = entry.find("look_at"); look != entry.end()) {
                for (const auto& bone : *look) {
                    const auto forward = bone.at("forward").get<std::array<float, 3>>();
                    const float degrees = bone.at("limit").get<float>();
                    if (!std::isfinite(degrees) || degrees <= 0 || forward == std::array<float, 3>{}) {
                        throw std::runtime_error("look_at needs a non-zero forward axis and a positive limit");
                    }
                    creature.lookAt.push_back({ bone.at("bone").get<std::string>(), forward, degrees * std::numbers::pi_v<float> / 180,
                        bone.value("on_gain", 0.05F), bone.value("off_gain", 0.05F) });
                }
                creature.lookLimit = entry.value("look_limit", 60.0F) * std::numbers::pi_v<float> / 180;
                creature.lookThreshold = entry.value("look_threshold", 45.0F) * std::numbers::pi_v<float> / 180;
            }
            creature.ragdollGraph = entry.value("ragdoll_graph", false);
            creature.clips = ParseClips(entry);
            if (const auto talk = entry.find("talk"); talk != entry.end()) {
                creature.talk = RequireRelativePath(*talk, "talk");
            }
            if (const auto rests = entry.find("rests"); rests != entry.end()) {
                for (const auto& rest : *rests) {
                    creature.rests.push_back({ RequireFormKey(rest.at("furniture"), "rests.furniture"),
                        RequireRelativePath(rest.at("idle"), "rests.idle"), RequireRelativePath(rest.at("exit"), "rests.exit") });
                }
            }
            creature.sounds = ParseSlots(entry);
            if (const auto actors = entry.find("actors"); actors != entry.end()) {
                for (const auto& actor : *actors) {
                    creature.actors.push_back({ RequireFormKey(actor.at("npc"), "actors.npc"), ParseClips(actor), ParseSlots(actor) });
                }
            }
            file.creatures.push_back(std::move(creature));
        } catch (const std::exception& error) {
            const auto race = entry.is_object() ? entry.value("race", nlohmann::json()).dump() : entry.dump();
            file.skipped.push_back("creature " + race + ": " + error.what());
        }
        if (const auto sounds = json.find("sounds"); sounds != json.end()) {
            for (const auto& [name, key] : sounds->items()) {
                file.sounds.emplace(name, RequireFormKey(key, "sounds." + name));
            }
        }
        return file;
    }
}
