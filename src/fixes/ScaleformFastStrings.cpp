#include "fusionframework/Game.h"
#include "ScaleformFastStrings.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

namespace fusionfixes::faststrings
{
    namespace
    {
        struct Node
        {
            const char* data;
            void* manager;
            void* lower;
            std::uint32_t references;
            std::uint32_t flags;
            std::uint32_t size;
            std::string_view Text() const { return { data, size }; }
        };
        struct String { Node* node; };
        struct Value
        {
            std::uint32_t flags;
            std::byte reserved[12];
            union { Node* node; std::int32_t integer; } value;
            std::uint64_t extra;
        };
        static_assert(offsetof(Node, flags) == 0x1C && offsetof(Node, size) == 0x20);
        static_assert(offsetof(Value, value) == 0x10 && sizeof(Value) == 0x20);
        constexpr std::uint32_t kAsciiFlag = 0x08000000;
        using LengthCall = std::uint32_t (*)(String*);
        using CharCall = std::uint32_t (*)(String*, int);
        using SubstringCall = Node* (*)(String*, int, int);
        using IndexCall = void (*)(const void*, void*, const Value*, Value*, unsigned, const Value*);
        using CreateCall = Node* (*)(void*, const char*, std::size_t);
        using SetIntegerCall = void (*)(Value*, std::int32_t);
        std::array<std::uintptr_t, 4> g_original{};
        CreateCall g_create = nullptr;
        SetIntegerCall g_setInteger = nullptr;

        std::uint32_t LengthHook(String* a_string)
        {
            auto* node = a_string->node;
            if (node->flags & kAsciiFlag)
                return node->size;
            if (const auto size = Length(node->Text())) {
                node->flags |= kAsciiFlag;
                return *size;
            }
            return reinterpret_cast<LengthCall>(g_original[0])(a_string);
        }

        std::uint32_t CharHook(String* a_string, int a_index)
        {
            auto* node = a_string->node;
            if ((node->flags & kAsciiFlag) && a_index >= 0 && static_cast<std::uint32_t>(a_index) < node->size)
                return static_cast<unsigned char>(node->data[a_index]);
            if (const auto value = CharAt(node->Text(), a_index))
                return *value;
            return reinterpret_cast<CharCall>(g_original[1])(a_string, a_index);
        }

        Node* SubstringHook(String* a_string, int a_first, int a_last)
        {
            if (const auto text = Substring(a_string->node->Text(), a_first, a_last))
                return g_create(a_string->node->manager, text->data(), text->size());
            return reinterpret_cast<SubstringCall>(g_original[2])(a_string, a_first, a_last);
        }

        void IndexHook(const void* a_thunk, void* a_vm, const Value* a_this, Value* a_result,
            unsigned a_count, const Value* a_args)
        {
            if (a_count && (a_this->flags & 0x1F) == 10 && (a_args[0].flags & 0x1F) == 10 &&
                a_this->value.node && a_args[0].value.node && (a_count == 1 || (a_args[1].flags & 0x1F) == 2)) {
                if (const auto result = IndexOf(a_this->value.node->Text(), a_args[0].value.node->Text(),
                    a_count == 1 ? 0 : a_args[1].value.integer)) {
                    g_setInteger(a_result, *result);
                    return;
                }
            }
            reinterpret_cast<IndexCall>(g_original[3])(a_thunk, a_vm, a_this, a_result, a_count, a_args);
        }
    }

    void Install(bool a_enabled)
    {
        if (!a_enabled)
            return;
        const auto runtime = REX::FModule::GetExecutingModule().GetFileVersion();
        const bool og = runtime == REL::Version(1, 10, 163, 0);
        if (!og && runtime != REL::Version(1, 10, 984, 0) && runtime != REL::Version(1, 11, 221, 0) &&
            runtime != REL::Version(1, 11, 240, 0)) {
            spdlog::warn("Scaleform strings: runtime not verified; no hooks installed");
            return;
        }
        using namespace fusionframework::ids::ScaleformFastStrings;
        const std::array targets{
            REL::Relocation<std::uintptr_t>{ GetLength }.address(), REL::Relocation<std::uintptr_t>{ GetCharAt }.address(),
            REL::Relocation<std::uintptr_t>{ SubstringNode }.address(), REL::Relocation<std::uintptr_t>{ AS3IndexOf }.address() };
        const std::array hooks{ reinterpret_cast<std::uintptr_t>(&LengthHook), reinterpret_cast<std::uintptr_t>(&CharHook),
            reinterpret_cast<std::uintptr_t>(&SubstringHook), reinterpret_cast<std::uintptr_t>(&IndexHook) };
        const auto bytes = EntryBytes(og);
        for (std::size_t i = 0; i < targets.size(); ++i)
            if (!VerifySite("Scaleform strings", targets[i], bytes[i]))
                return;
        g_create = reinterpret_cast<CreateCall>(REL::Relocation<std::uintptr_t>{ CreateStringNode }.address());
        g_setInteger = reinterpret_cast<SetIntegerCall>(REL::Relocation<std::uintptr_t>{ SetInteger }.address());
        if (!Detour("Scaleform strings", targets, hooks, g_original))
            return;
        spdlog::info("Scaleform ASCII string fast paths installed");
    }
}
