#include "fusionframework/Game.h"
#include "fusionframework/ActorValues.h"

#include <cstddef>
#include <typeinfo>

namespace fusionframework::actorvalues {
namespace {
// OG offsets, from ActorValueInfo::ActorValueInfo (OG 0x69F210). AE (0x6FD1E0 on 1.11.240) matches CommonLib.
constexpr std::size_t kOGCallbackImpl = 0x60;
constexpr std::size_t kOGFlags = 0x16C;
constexpr std::size_t kOGType = 0x170;
constexpr std::size_t kOGFullCacheIndex = 0x17C;
constexpr std::size_t kOGPermanentCacheIndex = 0x180;
constexpr std::size_t kOGDefaultValue = 0x184;

template <class T>
T ReadOG(const RE::ActorValueInfo& value, std::size_t offset)
{
    return *reinterpret_cast<const T*>(reinterpret_cast<const std::byte*>(&value) + offset);
}

// VS2012's std::_Func_base, slot for slot. OG's ActorValueInfo::CallModifiedCallback (0x69FD40) calls _Do_call
// (slot 2) with every argument by reference; SetModifiedCallback (0x6A18F0) frees through _Delete_this (slot 4).
struct OGFuncBase {
    virtual OGFuncBase* Copy(void*) = 0;
    virtual OGFuncBase* Move(void*) = 0;
    virtual void DoCall(RE::Actor*& actor, const RE::ActorValueInfo& value, float& original, float& delta, RE::Actor*& source) = 0;
    virtual const std::type_info& TargetType() const = 0;
    virtual void DeleteThis(bool) = 0;
    virtual ~OGFuncBase() = default;
    virtual const void* Get() const = 0;
};

// Lives for the session: a copy the engine makes shares it, and freeing it does nothing.
struct OGChained final : OGFuncBase {
    OGChained(OGFuncBase* a_previous, ModifiedCallback a_callback) : previous(a_previous), callback(std::move(a_callback)) {}
    OGFuncBase* Copy(void*) override { return this; }
    OGFuncBase* Move(void*) override { return this; }
    void DoCall(RE::Actor*& actor, const RE::ActorValueInfo& value, float& original, float& delta, RE::Actor*& source) override
    {
        if (previous) previous->DoCall(actor, value, original, delta, source);
        callback(actor, value, original, delta, source);
    }
    const std::type_info& TargetType() const override { return typeid(void); }
    void DeleteThis(bool) override {}
    const void* Get() const override { return nullptr; }

    OGFuncBase* previous;
    ModifiedCallback callback;
};
}

void ChainModifiedCallback(RE::ActorValueInfo& value, ModifiedCallback callback)
{
    if (REX::FModule::IsRuntimeOG()) {
        // Only the impl pointer changes: the engine's own callback stays in the function's inline storage.
        auto*& impl = *reinterpret_cast<OGFuncBase**>(reinterpret_cast<std::byte*>(&value) + kOGCallbackImpl);
        auto* previous = impl;
        impl = new OGChained(previous, std::move(callback));
        return;
    }
    auto previous = value.modifiedCallback;
    value.modifiedCallback = [previous, callback = std::move(callback)](RE::Actor* actor, const RE::ActorValueInfo& info, float original,
                                 float delta, RE::Actor* source) {
        if (previous) previous(actor, info, original, delta, source);
        callback(actor, info, original, delta, source);
    };
}

REX::TEnumSet<RE::ActorValue::Flags, std::int32_t> Flags(const RE::ActorValueInfo& value)
{
    return REX::FModule::IsRuntimeOG() ? ReadOG<decltype(value.flags)>(value, kOGFlags) : value.flags;
}

REX::TEnumSet<RE::ActorValue::AVType, std::int32_t> Type(const RE::ActorValueInfo& value)
{
    return REX::FModule::IsRuntimeOG() ? ReadOG<decltype(value.avType)>(value, kOGType) : value.avType;
}

float DefaultValue(const RE::ActorValueInfo& value)
{
    return REX::FModule::IsRuntimeOG() ? ReadOG<float>(value, kOGDefaultValue) : value.defaultValue;
}

std::int32_t FullCacheIndex(const RE::ActorValueInfo& value)
{
    return REX::FModule::IsRuntimeOG() ? ReadOG<std::int32_t>(value, kOGFullCacheIndex) : value.fullCacheIndex;
}

std::int32_t PermanentCacheIndex(const RE::ActorValueInfo& value)
{
    return REX::FModule::IsRuntimeOG() ? ReadOG<std::int32_t>(value, kOGPermanentCacheIndex) : value.permanentCacheIndex;
}
}
