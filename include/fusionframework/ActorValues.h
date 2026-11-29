#pragma once
// Compiled into each consumer (fusionframework_use()); needs RE/Fallout.h from the pch.
#include <functional>

// CommonLibF4 lays ActorValueInfo out as AE does. OG 1.10.163 was built with VS2012, whose std::function is 0x20
// bytes, not 0x40, so modifiedCallback, formEditorID and every member after them sit elsewhere on OG. Reach those
// members through these (the EditorID through the GetFormEditorID virtual), never through CommonLib's fields.
namespace fusionframework::actorvalues {
using ModifiedCallback = std::function<void(RE::Actor*, const RE::ActorValueInfo&, float, float, RE::Actor*)>;

// Runs `callback` after the value's existing modified callback, on both runtimes. It is never removed.
void ChainModifiedCallback(RE::ActorValueInfo& value, ModifiedCallback callback);

REX::TEnumSet<RE::ActorValue::Flags, std::int32_t> Flags(const RE::ActorValueInfo& value);
REX::TEnumSet<RE::ActorValue::AVType, std::int32_t> Type(const RE::ActorValueInfo& value);
float DefaultValue(const RE::ActorValueInfo& value);
std::int32_t FullCacheIndex(const RE::ActorValueInfo& value);
std::int32_t PermanentCacheIndex(const RE::ActorValueInfo& value);
}
