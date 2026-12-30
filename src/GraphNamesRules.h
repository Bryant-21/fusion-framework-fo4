#pragma once
// Pure parts of the graph names (src/GraphNames.cpp): the catalog documents and how names join a main graph's tables. No
// RE:: types; tested by fusionframework_graph_names_tests. Contract: docs/graph-names.md.
#include "fusionframework/PluginCatalogRules.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace fusionframework::graphnames {

template <class T>
struct HkArray {
    T* data;
    std::int32_t size;
    std::int32_t capacityAndFlags;  // bit 31: the storage is not the array's to free

    std::int32_t Capacity() const { return capacityAndFlags & 0x3FFFFFFF; }
};

struct VariableInfo {
    std::uint8_t role[4];
    std::int8_t type;
    std::int8_t pad;
};
static_assert(sizeof(VariableInfo) == 6);

inline constexpr int kReal = 4;     // 0 bool, 1-3 ints, 4 real: the value is one word
inline constexpr int kPointer = 5;  // the word is an index into the variants

struct Variable {
    std::string name;
    std::int8_t type;
    std::uint32_t word;
};

struct Names {
    std::vector<std::string> events;
    std::vector<Variable> variables;
    std::vector<Variable> properties;  // `word` unused: the character file holds a property's value
};

inline std::string ProjectKey(std::string_view path)
{
    auto key = catalog::LowerAscii(path);
    for (auto& c : key)
        if (c == '/') c = '\\';
    while (key.ends_with('\\')) key.pop_back();
    return key;
}

// One document, Data/F4SE/Plugins/FusionFramework/GraphNames/<plugin>.json. nullopt with `error` set when malformed.
inline std::optional<std::map<std::string, Names>> Parse(const nlohmann::json& document, std::string& error)
{
    if (!document.is_object()) {
        error = "not an object";
        return std::nullopt;
    }
    const auto list = [&](const nlohmann::json& project, const char* name, auto&& take) {
        const auto found = project.find(name);
        if (found == project.end()) return true;
        bool valid = found->is_array();
        for (std::size_t index = 0; valid && index < found->size(); ++index) valid = take((*found)[index]);
        if (!valid) error = std::string("bad entry in ") + name;
        return valid;
    };
    const auto isName = [](const nlohmann::json& value) { return value.is_string() && !value.get_ref<const std::string&>().empty(); };
    const auto isType = [](const nlohmann::json& value) { return value.is_number_unsigned() && value.get<std::uint64_t>() <= kPointer; };
    std::map<std::string, Names> projects;
    for (const auto& [path, project] : document.items()) {
        if (!project.is_object()) {
            error = path + " is not an object";
            return std::nullopt;
        }
        auto& names = projects[ProjectKey(path)];
        const bool valid =
            list(project, "events", [&](const nlohmann::json& event) {
                if (!isName(event)) return false;
                names.events.push_back(event.get<std::string>());
                return true;
            }) &&
            list(project, "variables", [&](const nlohmann::json& entry) {
                if (!entry.is_array() || entry.size() != 3 || !isName(entry[0]) || !isType(entry[1]) || !entry[2].is_number_unsigned() ||
                    entry[2].get<std::uint64_t>() > UINT32_MAX)
                    return false;
                names.variables.push_back({ entry[0].get<std::string>(), entry[1].get<std::int8_t>(), entry[2].get<std::uint32_t>() });
                return true;
            }) &&
            list(project, "properties", [&](const nlohmann::json& entry) {
                if (!entry.is_array() || entry.size() != 2 || !isName(entry[0]) || !isType(entry[1])) return false;
                names.properties.push_back({ entry[0].get<std::string>(), entry[1].get<std::int8_t>(), 0 });
                return true;
            });
        if (!valid) return std::nullopt;
    }
    return projects;
}

// Room for `size` entries. moved(from, to) runs while the old storage is still allocated.
template <class T, class Allocator, class Moved = decltype([](const T*, T*) {})>
bool Reserve(HkArray<T>& array, std::int32_t size, Allocator& allocator, Moved moved = {})
{
    if (size <= array.Capacity()) return true;
    std::int32_t bytes = size * static_cast<std::int32_t>(sizeof(T));
    auto* buffer = static_cast<T*>(allocator.BufAlloc(bytes));  // `bytes` becomes what it gave
    if (!buffer) return false;
    if (array.size > 0) std::memcpy(buffer, array.data, array.size * sizeof(T));
    moved(array.data, buffer);
    if (array.capacityAndFlags >= 0 && array.data)
        allocator.BufFree(array.data, array.Capacity() * static_cast<std::int32_t>(sizeof(T)));
    array.data = buffer;
    array.capacityAndFlags = bytes / static_cast<std::int32_t>(sizeof(T));
    return true;
}

// Reserve first.
template <class T>
void Append(HkArray<T>& array, const T& value)
{
    array.data[array.size++] = value;
}

// hkStringPtr: bit 0 marks a string the pointer owns, so a name added without it is never freed by the engine.
inline const char* Text(const char* name)
{
    return reinterpret_cast<const char*>(reinterpret_cast<std::uintptr_t>(name) & ~std::uintptr_t{ 1 });
}

// A main graph's own tables; the arrays of a kind run in parallel.
struct Tables {
    HkArray<const char*>& eventNames;
    HkArray<std::uint32_t>& eventInfos;
    HkArray<const char*>& variableNames;
    HkArray<VariableInfo>& variableInfos;
    HkArray<std::uint32_t>& words;
    HkArray<void*>& variants;
    HkArray<const char*>& propertyNames;
    HkArray<VariableInfo>& propertyInfos;
};

struct Added {
    int events{}, variables{}, properties{};
};

// Appends the names the tables lack (case is ignored, as the engine does), so every index the file uses stays. nullopt with
// nothing changed when the tables do not match each other or memory runs out.
template <class Allocator>
std::optional<Added> Merge(Tables tables, const Names& names, Allocator& allocator)
{
    if (tables.eventNames.size != tables.eventInfos.size || tables.variableNames.size != tables.variableInfos.size ||
        tables.variableNames.size != tables.words.size || tables.propertyNames.size != tables.propertyInfos.size)
        return std::nullopt;
    const auto missing = [](const HkArray<const char*>& known, const auto& wanted, auto&& nameOf) {
        std::unordered_set<std::string> seen;
        for (const auto* name : std::span(known.data, known.size))
            if (const auto* text = Text(name)) seen.insert(catalog::LowerAscii(text));
        std::vector<const typename std::decay_t<decltype(wanted)>::value_type*> out;
        for (const auto& entry : wanted)
            if (seen.insert(catalog::LowerAscii(nameOf(entry))).second) out.push_back(&entry);
        return out;
    };
    const auto variableName = [](const Variable& variable) -> const std::string& { return variable.name; };
    const auto events = missing(tables.eventNames, names.events, [](const std::string& name) -> const std::string& { return name; });
    const auto variables = missing(tables.variableNames, names.variables, variableName);
    const auto properties = missing(tables.propertyNames, names.properties, variableName);
    const auto pointers = std::ranges::count_if(variables, [](const auto* variable) { return variable->type == kPointer; });
    const auto room = [&](auto& array, std::size_t count) {
        return !count || Reserve(array, array.size + static_cast<std::int32_t>(count), allocator);
    };
    if (!room(tables.eventNames, events.size()) || !room(tables.eventInfos, events.size()) ||
        !room(tables.variableNames, variables.size()) || !room(tables.variableInfos, variables.size()) ||
        !room(tables.words, variables.size()) || !room(tables.variants, pointers) ||
        !room(tables.propertyNames, properties.size()) || !room(tables.propertyInfos, properties.size()))
        return std::nullopt;
    // The engine keeps the pointers as long as the graph lives: the copies are never freed.
    const auto keep = [](const std::string& name) -> const char* { return _strdup(name.c_str()); };
    for (const auto* event : events) {
        Append(tables.eventNames, keep(*event));
        Append(tables.eventInfos, 0u);
    }
    for (const auto* variable : variables) {
        Append(tables.variableNames, keep(variable->name));
        Append(tables.variableInfos, VariableInfo{ .role{}, .type = variable->type, .pad{} });
        const bool pointer = variable->type == kPointer;
        Append(tables.words, pointer ? static_cast<std::uint32_t>(tables.variants.size) : variable->word);
        if (pointer) Append(tables.variants, static_cast<void*>(nullptr));
    }
    for (const auto* property : properties) {
        Append(tables.propertyNames, keep(property->name));
        Append(tables.propertyInfos, VariableInfo{ .role{}, .type = property->type, .pad{} });
    }
    return Added{ static_cast<int>(events.size()), static_cast<int>(variables.size()), static_cast<int>(properties.size()) };
}
}
