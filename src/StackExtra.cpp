#include "fusionframework/Game.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/StackExtra.h"

#include <RE/B/BGSKeyword.h>
#include <RE/B/BGSMod.h>
#include <RE/B/BGSObjectInstanceExtra.h>
#include <RE/E/ExtraDataList.h>
#include <RE/E/ExtraHealth.h>
#include <RE/E/ExtraInstanceData.h>
#include <RE/E/ExtraTextDisplayData.h>
#include <RE/T/TESBoundObject.h>
#include <RE/T/TESFile.h>
#include <RE/T/TESForm.h>

#include <memory>

namespace fusionframework::stackextra {

namespace {

using Mod = RE::BGSMod::Attachment::Mod;

// Plugin name + id within it. A light plugin's forms keep only the low 12 bits, a full plugin's the low 24.
std::pair<std::string, std::uint32_t> PersistentID(const RE::TESForm* form)
{
    const auto* file = form ? form->GetFile(0) : nullptr;
    if (!file) return {};
    const auto name = file->GetFilename();
    const auto full = form->GetFormID();
    return { std::string{ name.data(), name.size() }, file->IsLight() ? full & 0x00000FFFu : full & 0x00FFFFFFu };
}

std::span<const RE::BGSMod::ObjectIndexData> IndexData(const RE::BGSObjectInstanceExtra& extra)
{
    return extra.values ? extra.GetIndexData() : std::span<RE::BGSMod::ObjectIndexData>{};
}

Entry EncodePluginKeyed(const RE::BGSObjectInstanceExtra& extra)
{
    PluginMods value{ static_cast<std::uint16_t>(extra.itemIndex), {} };
    for (const auto& data : IndexData(extra)) {
        auto&       mod  = value.mods.emplace_back();
        const auto* form = RE::TESForm::GetFormByID(data.objectID);
        std::tie(mod.plugin, mod.localID) = PersistentID(form);
        mod.index    = data.index;
        mod.rank     = data.rank;
        mod.disabled = data.disabled;
        // Written only so a stored item can be hidden while the plugin defining its attach point is missing.
        const auto* attachment = form ? form->As<Mod>() : nullptr;
        const auto* attachPoint =
            attachment ? RE::BGSKeyword::GetTypedKeywordByIndex(RE::KeywordType::kAttachPoint,
                                                                attachment->attachPoint.keywordIndex)
                       : nullptr;
        std::tie(mod.attachPlugin, mod.attachLocalID) = PersistentID(attachPoint);
    }
    return EncodePluginMods(value);
}

Entry EncodeRuntimeKeyed(const RE::BGSObjectInstanceExtra& extra)
{
    RuntimeMods value{ static_cast<std::uint16_t>(extra.itemIndex), {} };
    for (const auto& data : IndexData(extra)) {
        const auto* form = RE::TESForm::GetFormByID(data.objectID);
        if (form && form->As<Mod>()) value.mods.push_back({ data.objectID, data.index, data.rank });
    }
    return EncodeRuntimeMods(std::move(value));
}

struct ModToAdd {
    Mod*         mod;
    std::uint8_t index;
    std::uint8_t rank;
};

std::optional<std::pair<std::uint16_t, std::vector<ModToAdd>>> ResolveMods(const Entry& e)
{
    std::vector<ModToAdd> out;
    if (auto value = DecodePluginMods(e)) {
        for (const auto& m : value->mods) {
            if (m.plugin.empty()) continue;
            if (auto* mod = forms::LookupForm<Mod>(m.localID, m.plugin)) {
                out.push_back({ mod, m.index, m.rank });
            } else {
                spdlog::warn("stackextra: mod {}:{:06X} not loaded; skipped", m.plugin, m.localID);
            }
        }
        return std::pair{ value->itemIndex, std::move(out) };
    }
    if (auto value = DecodeRuntimeMods(e)) {
        for (const auto& m : value->mods) {
            auto* form = RE::TESForm::GetFormByID(m.objectID);
            if (auto* mod = form ? form->As<Mod>() : nullptr) out.push_back({ mod, m.index, m.rank });
        }
        return std::pair{ value->itemIndex, std::move(out) };
    }
    spdlog::warn("stackextra: object_instance subver {} unreadable; skipped", e.subver);
    return std::nullopt;
}

void ApplyObjectInstance(const Entry& e, RE::ExtraDataList& list)
{
    const auto resolved = ResolveMods(e);
    if (!resolved) return;
    const auto& [itemIndex, mods] = *resolved;
    // Nothing usable and no instance index: an empty instance extra would only split the stack.
    if (mods.empty() && itemIndex == static_cast<std::uint16_t>(-1)) return;

    auto* extra = list.GetByType<RE::BGSObjectInstanceExtra>();
    std::unique_ptr<RE::BGSObjectInstanceExtra> owned;
    if (!extra) {
        owned.reset(new RE::BGSObjectInstanceExtra());
        extra = owned.get();
    }
    extra->itemIndex = itemIndex;
    for (const auto& m : mods) {
        extra->AddMod(*m.mod, m.index, m.rank, false);
    }
    if (owned) list.AddExtra(owned.release());
}

void ApplyTextDisplay(const Entry& e, RE::ExtraDataList& list)
{
    std::size_t i = 0;
    std::string name;
    if (e.subver != subver::kTextDisplay || !detail::GetStr(e.payload, i, name) || name.empty()) return;
    list.SetOverrideName(name.c_str());
}

void ApplyHealth(const Entry& e, RE::ExtraDataList& list)
{
    std::size_t i      = 0;
    float       health = 0.0F;
    if (e.subver != subver::kHealth || !detail::Get(e.payload, i, health)) return;
    list.AddExtra(new RE::ExtraHealth(health));
}

}  // namespace

Blob EncodeLive(const RE::ExtraDataList& list, ModKeys keys)
{
    Blob blob;
    if (const auto* extra = list.GetByType<RE::BGSObjectInstanceExtra>()) {
        blob.entries.push_back(keys == ModKeys::kPlugin ? EncodePluginKeyed(*extra) : EncodeRuntimeKeyed(*extra));
    }
    if (const auto* text = list.GetByType<RE::ExtraTextDisplayData>()) {
        // The engine fills displayName with the resolved name too; only a set custom name is the player's.
        const char* name = text->displayName.c_str();
        if (name && name[0] != '\0') {
            Entry e{ tag::text_display, subver::kTextDisplay, {} };
            detail::PutStr(e.payload, name);
            blob.entries.push_back(std::move(e));
        }
    }
    if (const auto* health = list.GetByType<RE::ExtraHealth>()) {
        Entry e{ tag::health, subver::kHealth, {} };
        detail::Put(e.payload, health->health);
        blob.entries.push_back(std::move(e));
    }
    return blob;
}

void Apply(const Blob& blob, RE::ExtraDataList& out)
{
    for (const auto& e : blob.entries) {
        switch (e.tag) {
        case tag::object_instance: ApplyObjectInstance(e, out); break;
        case tag::text_display:    ApplyTextDisplay(e, out); break;
        case tag::health:          ApplyHealth(e, out); break;
        default:                   break;
        }
    }
}

void RebuildInstanceData(RE::TESBoundObject& bound, RE::ExtraDataList& extras)
{
    if (extras.GetByType<RE::ExtraInstanceData>()) return;
    const auto* objectInstance = extras.GetByType<RE::BGSObjectInstanceExtra>();
    if (!objectInstance || !objectInstance->values) return;
    if (!extras.CreateInstanceData(&bound, true)) {
        spdlog::warn("stackextra: failed to rebuild instance data for {:08X}", bound.GetFormID());
    }
}

}  // namespace fusionframework::stackextra
