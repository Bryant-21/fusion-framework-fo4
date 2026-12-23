#pragma once

#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "PatchGate.h"

#include <array>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionfixes {
    inline std::optional<bool> VerifiedRuntime(std::string_view a_feature)
    {
        const auto version = REX::FModule::GetExecutingModule().GetFileVersion();
        if (version == REL::Version(1, 10, 163, 0))
            return true;
        // NG 1.10.984's patched functions match AE 1.11.240 instruction for instruction (redb, 2026-12-20).
        if (version == REL::Version(1, 10, 984, 0) || version == REL::Version(1, 11, 221, 0) || version == REL::Version(1, 11, 240, 0))
            return false;
        spdlog::warn("{}: runtime not verified; unchanged", a_feature);
        return std::nullopt;
    }

    inline std::string JumpOwner(std::uintptr_t a_site)
    {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(a_site);
        std::int32_t displacement = 0;
        std::uintptr_t target = 0;
        if (bytes[0] == 0xE9) {
            std::memcpy(&displacement, bytes + 1, sizeof(displacement));
            target = a_site + 5 + displacement;
        }
        HMODULE module = nullptr;
        char path[MAX_PATH]{};
        if (!target || !::GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCSTR>(target), &module) || !::GetModuleFileNameA(module, path, MAX_PATH))
            return target ? "an unnamed allocation" : "none";
        const std::string_view name{ path };
        return std::string{ name.substr(name.find_last_of("\\/") + 1) };
    }

    // An entry another plugin already rewrote (Addictol, a hook library's jump) fails the exact match, so the fix
    // steps aside and that plugin keeps the site; patches inside the function body are left alone.
    inline bool VerifySite(std::string_view a_feature, std::uintptr_t a_site, std::span<const std::uint8_t> a_bytes)
    {
        const auto* found = reinterpret_cast<const std::uint8_t*>(a_site);
        if (SameBytes(found, a_bytes))
            return true;
        std::string text;
        for (std::size_t i = 0; i < a_bytes.size(); ++i)
            text += std::format("{:02X} ", found[i]);
        spdlog::warn("{} unchanged: {:X} holds {}; jump owner={}", a_feature, a_site, text, JumpOwner(a_site));
        return false;
    }

    template <std::size_t N>
    bool Detour(std::string_view a_feature, const std::array<std::uintptr_t, N>& a_targets,
        const std::array<std::uintptr_t, N>& a_hooks, std::array<std::uintptr_t, N>& a_original, std::size_t a_count = N)
    {
        std::vector<fusionframework::hooks::Hook> hooks;
        for (std::size_t i = 0; i < a_count; ++i)
            hooks.emplace_back(a_targets[i], reinterpret_cast<void*>(a_hooks[i]), reinterpret_cast<void**>(&a_original[i]));
        return fusionframework::hooks::Install(hooks, a_feature);
    }
}
