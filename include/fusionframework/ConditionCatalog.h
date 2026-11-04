#pragma once
// The per-plugin Condition catalog (F4SE/Plugins/B21_CND/Condition/<plugin>.json): source equipment, curves,
// attachments, perk effects and repair recipes of a converted plugin with their verified Fallout 4 targets.
// Engine-free; read by B21_CND and by mods that reuse its data (Tales' item levels and perk cards).
#include "fusionframework/ItemRules.h"
#include "fusionframework/PluginCatalogRules.h"
#include <charconv>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <nlohmann/json.hpp>

namespace fusionframework::itemrules {
namespace catalog = ::fusionframework::catalog;

inline std::uint32_t ParseHex(std::string_view text)
{
    std::uint32_t result{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
        throw std::runtime_error("Invalid condition catalog hexadecimal value");
    return result;
}

struct SourceField {
    std::string signature;
    std::vector<std::uint8_t> bytes;

    std::uint32_t Unsigned(std::size_t offset = 0, std::size_t width = 4) const
    {
        if (width > 4 || offset > bytes.size() || width > bytes.size() - offset)
            throw std::runtime_error("Truncated condition field " + signature);
        std::uint32_t result{};
        for (std::size_t i = 0; i < width; ++i) result |= std::uint32_t(bytes[offset + i]) << (i * 8);
        return result;
    }

    float Float(std::size_t offset = 0) const
    {
        const auto result = std::bit_cast<float>(Unsigned(offset));
        if (!std::isfinite(result)) throw std::runtime_error("Nonfinite condition field " + signature);
        return result;
    }
};

struct SourceEquipment {
    std::uint32_t minimumCurve{};
    std::uint32_t maximumCurve{};
    std::uint32_t lossCurve{};
    std::uint32_t bashCurve{};
    bool armor{};
    std::uint32_t level{1};
    std::vector<std::uint32_t> levels;  // EILV as authored
    std::uint32_t breakSound{};
    std::uint32_t damageCurve{};
};

struct SourceRepairRecipe {
    struct Component { std::uint32_t form{}, count{}, curve{}; };
    std::uint32_t object{};
    std::uint8_t method{};
    bool bench{};
    std::vector<Component> components;
    std::vector<Component> crafting;
};

struct SourceAttachment {
    struct Include {
        std::uint32_t mod{};
        std::uint8_t minimumLevel{};
        bool optional{};
        bool chooseOne{};
    };
    std::vector<Include> includes;
    std::vector<DurabilityModifier> durability;
    std::vector<std::uint32_t> bonusForms;
};

struct ConditionTarget {
    std::string plugin;
    std::uint32_t objectID{};
    std::string signature;  // set by the PerkCards readers; Condition documents leave it empty
    std::string editorID;
};

inline std::string TargetKey(const catalog::FormKey& key)
{
    return key.plugin + ':' + std::to_string(key.id);
}

inline std::optional<ConditionTarget> ParseTarget(const nlohmann::json& mapped)
{
    if (!mapped.is_string()) return std::nullopt;
    const auto key = catalog::ParseFormKey(mapped.get<std::string>());
    if (!key || key->id > 0xffffff) throw std::runtime_error("Invalid condition target FormKey");
    return ConditionTarget{key->plugin, key->id};
}

class ConditionCatalog {
public:
    std::unordered_map<std::uint32_t, SourceEquipment> equipment;
    std::unordered_map<std::uint32_t, SourceAttachment> attachments;
    std::unordered_map<std::uint32_t, std::vector<CurvePoint>> curves;
    std::unordered_map<std::uint32_t, ConditionTarget> targets;
    std::unordered_map<std::uint32_t, std::string> editorIDs;
    std::vector<PerkEffect> perks;
    std::vector<SourceRepairRecipe> repairs;
    // CMPO ILAC: component -> created form signature ('WEAP'/'ARMO') -> level curve.
    std::unordered_map<std::uint32_t, std::unordered_map<std::uint32_t, std::uint32_t>> levelCurves;
    std::vector<std::string> missingCurves;

    static ConditionCatalog Read(const nlohmann::json& document)
    {
        if (document.value("version", 0) != 1)
            throw std::runtime_error("Unsupported equipment condition catalog version");
        const auto& settings = document.at("settings");
        ConditionCatalog result;
        result.missingCurves = settings.at("missing_curves").get<std::vector<std::string>>();
        const auto sourcePlugin = settings.value("source_plugin", std::string{});
        auto sourceFiles = settings.value("source_masters", std::vector<std::string>{});
        sourceFiles.push_back(sourcePlugin);
        for (auto& file : sourceFiles) file = catalog::LowerAscii(file);
        std::unordered_map<std::string, ConditionTarget> targetsByKey;
        for (const auto& [text, mapped] : document.at("target_forms").items()) {
            const auto target = ParseTarget(mapped);
            if (!target) continue;
            const auto key = catalog::ParseFormKey(text);
            if (!key) throw std::runtime_error("Invalid condition source FormKey");
            targetsByKey.emplace(TargetKey(*key), *target);
            if (sourcePlugin.empty()) continue;
            const auto file = std::find(sourceFiles.begin(), sourceFiles.end(), key->plugin);
            if (file == sourceFiles.end()) throw std::runtime_error("Unknown condition source master");
            const auto index = static_cast<std::uint32_t>(file - sourceFiles.begin());
            if (key->id > 0xffffff || index > 0xfd) throw std::runtime_error("Invalid condition source identity");
            result.targets.emplace(key->id | (index << 24), *target);
        }
        for (const auto& record : document.at("records")) {
            const auto id = ParseHex(record.at("source_form_id").get<std::string>());
            const auto kind = record.at("signature").get<std::string>();
            if (!result.editorIDs.emplace(id, record.at("editor_id").get<std::string>()).second)
                throw std::runtime_error("Duplicate equipment condition source record");
            const auto key = catalog::ParseFormKey(record.at("form").get<std::string>());
            if (!key) throw std::runtime_error("Invalid condition record FormKey");
            if (const auto mapped = targetsByKey.find(TargetKey(*key)); mapped != targetsByKey.end())
                result.targets.emplace(id, mapped->second);
            std::vector<SourceField> fields;
            for (const auto& saved : record.at("fields")) {
                SourceField field{saved.at("signature").get<std::string>(), {}};
                const auto hex = saved.at("hex").get<std::string>();
                if (hex.size() % 2) throw std::runtime_error("Odd condition field length");
                field.bytes.reserve(hex.size() / 2);
                for (std::size_t i = 0; i < hex.size(); i += 2)
                    field.bytes.push_back(static_cast<std::uint8_t>(ParseHex(std::string_view(hex).substr(i, 2))));
                fields.push_back(std::move(field));
            }
            if (kind == "WEAP" || kind == "ARMO") {
                SourceEquipment item{.armor = kind == "ARMO"};
                for (const auto& field : fields) {
                    if (field.signature == "CVT0" && !item.armor) item.damageCurve = field.Unsigned();
                    if (field.signature == "CVT1") item.minimumCurve = field.Unsigned();
                    if (field.signature == "CVT2") item.lossCurve = field.Unsigned();
                    if (field.signature == "CVT3") {
                        if (item.armor) item.maximumCurve = field.Unsigned();
                        else item.bashCurve = field.Unsigned();
                    }
                    if (field.signature == "CVT4" && !item.armor) item.maximumCurve = field.Unsigned();
                    if (field.signature == "IBSD") item.breakSound = field.Unsigned();
                    if (field.signature == "EILV") {
                        if (field.bytes.size() % 4) throw std::runtime_error("Invalid eligible equipment levels");
                        for (std::size_t i = 0; i < field.bytes.size(); i += 4) {
                            item.levels.push_back(field.Unsigned(i));
                            item.level = std::max(item.level, item.levels.back());
                        }
                    }
                }
                result.equipment.emplace(id, item);
            } else if (kind == "CURV" && record.contains("curve")) {
                std::vector<CurvePoint> points;
                for (const auto& point : record.at("curve").at("curve"))
                    points.push_back({point.at("x").get<float>(), point.at("y").get<float>()});
                if (!SampleCurve(points, 1)) throw std::runtime_error("Invalid condition curve");
                result.curves.emplace(id, std::move(points));
            } else if (kind == "OMOD") {
                for (const auto& field : fields) if (field.signature == "DATA")
                    result.attachments.emplace(id, ReadAttachment(field));
            } else if (kind == "PERK") {
                ReadPerk(id, fields, result.perks);
            } else if (kind == "COBJ") {
                SourceRepairRecipe recipe;
                for (const auto& field : fields) {
                    if (field.signature == "CNAM") recipe.object = field.Unsigned();
                    if (field.signature == "REPM") recipe.method = static_cast<std::uint8_t>(field.Unsigned(0, 1));
                    if (field.signature == "BNAM") recipe.bench = field.Unsigned() != 0;
                    if (field.signature == "REPR" || field.signature == "FVPA") {
                        if (field.bytes.size() % 12) throw std::runtime_error("Invalid source recipe components " + field.signature);
                        auto& list = field.signature == "REPR" ? recipe.components : recipe.crafting;
                        for (std::size_t i = 0; i < field.bytes.size(); i += 12)
                            list.push_back({field.Unsigned(i), field.Unsigned(i + 4), field.Unsigned(i + 8)});
                    }
                }
                const bool usesRepair = recipe.method == 2 || recipe.method == 4 || recipe.method == 5;
                const bool usesCrafting = recipe.method != 2 && recipe.method != 5;
                if (recipe.object && recipe.method && ((usesRepair && !recipe.components.empty()) ||
                    (usesCrafting && !recipe.crafting.empty()))) result.repairs.push_back(std::move(recipe));
            } else if (kind == "CMPO") {
                for (const auto& field : fields) if (field.signature == "ILAC") {
                    if (field.bytes.size() % 8) throw std::runtime_error("Invalid source component level curves");
                    for (std::size_t i = 0; i < field.bytes.size(); i += 8)
                        result.levelCurves[id].emplace(field.Unsigned(i), field.Unsigned(i + 4));
                }
            }
        }
        return result;
    }

    std::optional<float> Curve(std::uint32_t id, float level) const
    {
        const auto found = curves.find(id);
        return found == curves.end() ? std::nullopt : SampleCurve(found->second, level);
    }

    // FO76 prices the recipe the Examine menu matched; for objects with several (named variants) the
    // first workbench recipe in source order stands in.
    const SourceRepairRecipe* RepairRecipe(std::uint32_t object) const
    {
        const SourceRepairRecipe* result{};
        for (const auto& recipe : repairs)
            if (recipe.object == object && (!result || (recipe.bench && !result->bench))) result = &recipe;
        return result;
    }

    std::vector<std::pair<std::uint32_t, std::uint32_t>> RepairMaterials(std::uint32_t object, bool armor,
        std::uint32_t level, float perkMultiplier) const
    {
        const auto* recipe = RepairRecipe(object);
        if (!recipe) return {};
        const std::uint32_t created = armor ? 0x4F4D5241 : 0x50414557;
        const auto entries = [&](const std::vector<SourceRepairRecipe::Component>& components) {
            std::vector<MaterialEntry> result;
            for (const auto& component : components) {
                MaterialEntry entry{component.form, component.count, std::nullopt, std::nullopt};
                if (component.curve) entry.countCurve = Curve(component.curve, static_cast<float>(component.count));
                if (const auto found = levelCurves.find(component.form); level && found != levelCurves.end())
                    if (const auto curve = found->second.find(created); curve != found->second.end())
                        entry.levelCurve = Curve(curve->second, static_cast<float>(level));
                result.push_back(entry);
            }
            return result;
        };
        return itemrules::RepairMaterials(recipe->method, entries(recipe->components), entries(recipe->crafting), perkMultiplier);
    }

private:
    static SourceAttachment ReadAttachment(const SourceField& field)
    {
        const std::size_t includes = field.Unsigned(0);
        const std::size_t properties = field.Unsigned(4);
        const auto formType = field.Unsigned(10);
        const std::size_t parents = field.Unsigned(20);
        std::size_t cursor = 28 + 4 * parents;
        if (cursor > field.bytes.size() || includes > (field.bytes.size() - cursor) / 7)
            throw std::runtime_error("Truncated condition OMOD includes");
        SourceAttachment result;
        for (std::size_t i = 0; i < includes; ++i, cursor += 7)
            result.includes.push_back({field.Unsigned(cursor), static_cast<std::uint8_t>(field.Unsigned(cursor + 4, 1)),
                field.Unsigned(cursor + 5, 1) != 0, field.Unsigned(cursor + 6, 1) != 0});
        if (properties != (field.bytes.size() - cursor) / 24 || (field.bytes.size() - cursor) % 24)
            throw std::runtime_error("Invalid condition OMOD properties");
        for (std::size_t i = 0; i < properties; ++i, cursor += 24) {
            const auto type = field.Unsigned(cursor, 1);
            const auto operation = field.Unsigned(cursor + 4, 1);
            if (type == 4 && (operation == 0 || operation == 2))
                if (const auto form = field.Unsigned(cursor + 12)) result.bonusForms.push_back(form);
            const auto property = field.Unsigned(cursor + 8, 2);
            if (!((formType == 0x50414557 && property == 97) || (formType == 0x4F4D5241 && property == 14))) continue;
            if (type > 1 || operation > 2) throw std::runtime_error("Unsupported durability attachment operation");
            const auto value = type == 0 ? static_cast<float>(std::bit_cast<std::int32_t>(field.Unsigned(cursor + 12))) : field.Float(cursor + 12);
            result.durability.push_back({static_cast<AttachmentOperation>(operation), value});
        }
        return result;
    }

    static void ReadPerk(std::uint32_t id, std::span<const SourceField> fields, std::vector<PerkEffect>& output)
    {
        std::optional<PerkEffect> pending;
        std::uint8_t tab{};
        bool entryPoint = false;
        std::uint32_t dataType{};
        bool value = false;
        for (const auto& field : fields) {
            if (field.signature == "PRKE") {
                pending.reset();
                entryPoint = field.Unsigned(0, 1) == 2;
                dataType = 0;
                value = false;
                tab = 0;
            } else if (entryPoint && field.signature == "DATA" && field.bytes.size() == 4) {
                const auto entry = field.Unsigned(0, 1);
                if (entry == 163 || entry == 166 || entry == 176)
                    pending = PerkEffect{id, static_cast<EntryPoint>(entry), static_cast<Operation>(field.Unsigned(1, 1)),
                        static_cast<std::uint8_t>(field.Unsigned(3, 1)), 0, {}};
            } else if (pending && field.signature == "PRKC") {
                tab = static_cast<std::uint8_t>(field.Unsigned(0, 1));
            } else if (pending && field.signature == "CTDA") {
                if (field.bytes.size() != 32) throw std::runtime_error("Invalid perk condition size");
                pending->conditions.push_back({static_cast<std::uint8_t>(field.Unsigned(0, 1)), tab,
                    static_cast<std::uint16_t>(field.Unsigned(8, 2)), field.Unsigned(4), field.Unsigned(12),
                    field.Unsigned(16), field.Unsigned(20), field.Unsigned(24)});
            } else if (pending && field.signature == "EPFT") {
                dataType = field.Unsigned(0, 1);
            } else if (pending && field.signature == "EPFD") {
                if (field.bytes.size() == 4) { pending->operand = field.Float(); value = true; }
            } else if (pending && field.signature == "EPF3" && dataType == 8) {
                pending->actorValue = field.Unsigned();
            } else if (field.signature == "PRKF") {
                if (pending) {
                    const bool scalar = dataType == 1 && ApplyOperation(1, pending->operation, pending->operand).has_value();
                    const bool actor = dataType == 8 && pending->operation == Operation::MultiplyOnePlusActorValue && pending->actorValue;
                    if (!value || (!scalar && !actor))
                        throw std::runtime_error("Unsupported condition perk effect in source " + std::to_string(id));
                    output.push_back(std::move(*pending));
                }
                pending.reset();
                entryPoint = false;
            }
        }
        if (pending) throw std::runtime_error("Unterminated condition perk effect");
    }
};
}
