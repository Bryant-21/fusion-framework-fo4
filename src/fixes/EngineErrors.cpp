#include "fusionframework/Game.h"
#include "EngineErrors.h"

#include "../GameIDs.h"
#include "EngineErrorsRules.h"
#include "FixSettings.h"
#include "PatchRuntime.h"

#include <atomic>
#include <cmath>
#include <limits>
#include <mutex>
#include <optional>
#include <utility>

namespace fusionfixes::engineerrors {
    namespace {
        namespace ids = fusionframework::ids::EngineErrors;

        constexpr std::string_view kShine = "see-through shine";
        constexpr std::string_view kLayers = "layer order";
        constexpr std::string_view kLines = "line resets";

        // The game asks for max(min(smoothness, 0), 1), which is always 1. The code put in its place has the right lower limit in
        // a register, and one byte that chooses it or 1 as the last limit, so the switch is a single write while others draw.
        std::uintptr_t g_shineLimit = 0;
        std::uint8_t g_shineFixed = 0;
        std::uint8_t g_shineStock = 0;
        bool g_shineOn = false;

        void SetShine(bool a_on)
        {
            if (!g_shineLimit || std::exchange(g_shineOn, a_on) == a_on)
                return;
            if (!REL::WriteSafe(g_shineLimit, a_on ? &g_shineFixed : &g_shineStock, 1)) {
                g_shineOn = !a_on;
                spdlog::error("{}: could not write the game's code", kShine);
                return;
            }
            spdlog::info("{}: see-through things {}", kShine, a_on ? "use the smoothness of their material" : "shine as if polished, as in the game");
        }

        std::uintptr_t g_compare = 0;
        std::atomic_bool g_layersOn{ false };
        std::atomic_uint64_t g_layersMoved{ 0 };

        int CompareLayers(const void* a_left, const void* a_right)
        {
            const int stock = reinterpret_cast<int (*)(const void*, const void*)>(g_compare)(a_left, a_right);
            if (!g_layersOn.load(std::memory_order_relaxed))
                return stock;
            const auto depth = [](const void* a_layer) { return *reinterpret_cast<const float*>(static_cast<const std::byte*>(a_layer) + ids::kLayerDepth); };
            const int order = LayerOrder(depth(a_left), depth(a_right));
            if (order != (stock > 0) - (stock < 0))
                g_layersMoved.fetch_add(1, std::memory_order_relaxed);
            return order;
        }

        std::array<std::uintptr_t, 2> g_reset{};
        std::atomic_bool g_linesOn{ false };
        std::atomic_uint32_t g_linesFreed{ 0 };
        std::atomic_uint32_t g_challengesFreed{ 0 };
        // Set for the frame in which the game's clock reaches a new minute; the game calls both functions in turn on one thread.
        std::optional<GameDate> g_checkAt;

        std::optional<GameDate> NewMinute()
        {
            static int last = -1;
            const auto* calendar = RE::Calendar::GetSingleton();
            if (!g_linesOn || !calendar || !calendar->gameYear || !calendar->gameMonth || !calendar->gameDay || !calendar->gameHour)
                return std::nullopt;
            const GameDate now{ static_cast<int>(calendar->gameYear->value), static_cast<int>(calendar->gameMonth->value),
                static_cast<int>(calendar->gameDay->value), calendar->gameHour->value };
            const int minute = now.day * 1440 + static_cast<int>(now.hour * 60.0F);
            if (std::exchange(last, minute) == minute)
                return std::nullopt;
            return now;
        }

        using Lines = decltype(RE::PlayerCharacter::currentSayOnceInfosMap);

        // Only the stamp changes; the game takes the entry out itself, in the same frame.
        template <class ResetHours>
        void FreeOverdue(Lines& a_lines, const GameDate& a_now, std::atomic_uint32_t& a_freed, std::string_view a_what, ResetHours a_resetHours)
        {
            if (a_lines.empty())
                return;
            for (auto& [form, stamp] : a_lines) {
                const std::optional<float> reset = a_resetHours(form);
                if (!reset || !LineOverdue(GameDate::Unpack(stamp.date, stamp.hour), *reset, a_now))
                    continue;
                stamp = { 0, FreedHour(*reset, a_now.hour) };
                constexpr std::uint32_t kNamed = 20;
                if (a_freed.fetch_add(1) < kNamed)
                    spdlog::info("{}: {} {:08X} is free again after {:.1f} hours; the game would have kept it", kLines, a_what, form, *reset);
            }
        }

        std::optional<float> ResetHours(std::uint32_t a_form)
        {
            const auto* info = RE::TESForm::GetFormByID<RE::TESTopicInfo>(a_form);
            if (!info)
                return std::nullopt;
            return info->resetGlobal ? info->resetGlobal->value * 24.0F : info->data.timeUntilReset * (24.0F / 65535.0F);
        }

        void UpdateLines(RE::PlayerCharacter* a_player)
        {
            // Other threads add lines. The game's lock lets the same thread in twice.
            static REL::Relocation<RE::BSSpinLock*> lock{ ids::SayOnceLock };
            g_checkAt = NewMinute();
            if (g_checkAt) {
                const std::scoped_lock guard{ *lock };
                FreeOverdue(a_player->currentSayOnceInfosMap, *g_checkAt, g_linesFreed, "line", ResetHours);
            }
            reinterpret_cast<void (*)(RE::PlayerCharacter*)>(g_reset[0])(a_player);
        }

        void UpdateChallenges(RE::PlayerCharacter* a_player)
        {
            if (g_checkAt)
                FreeOverdue(a_player->currentSpeechRepeatMap, *g_checkAt, g_challengesFreed, "speech challenge", [](std::uint32_t) { return std::optional{ 24.0F }; });
            reinterpret_cast<void (*)(RE::PlayerCharacter*)>(g_reset[1])(a_player);
        }

        constexpr std::array<std::uint8_t, 14> kCompare{ 0xF3, 0x0F, 0x10, 0x41, 0x18, 0xF3, 0x0F, 0x5C, 0x42, 0x18, 0xF3, 0x0F, 0x2C, 0xC0 };
        using Entry = std::array<std::uint8_t, 18>;
        constexpr std::array<Entry, 2> kResetOg{ {
            { 0x48, 0x8B, 0xC4, 0x41, 0x55, 0x48, 0x81, 0xEC, 0xB0, 0x00, 0x00, 0x00, 0x48, 0x89, 0x58, 0x18, 0x48, 0x89 },
            { 0x40, 0x53, 0x56, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x68, 0x4C, 0x8B, 0x81 },
        } };
        constexpr std::array<Entry, 2> kResetAe{ {
            { 0x48, 0x8B, 0xC4, 0x41, 0x55, 0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00, 0x48, 0x89, 0x58, 0x18, 0x48, 0x89 },
            { 0x40, 0x53, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00, 0x4C },
        } };
    }

    void InstallShine(bool a_on)
    {
        const auto og = VerifiedRuntime(kShine);
        if (!og)
            return;
        const auto site = REL::Relocation<std::uintptr_t>{ ids::LightingSetupGeometry }.address() + (*og ? ids::kShineOg : ids::kShineAe);
        // xorps xmm1, xmm1; comiss xmm0, xmm1; ja; comiss xmm0, xmm6; jae; movaps xmm0, xmm6 (xmm6 = 1)
        constexpr std::array<std::uint8_t, 16> kStockOg{ 0x0F, 0x57, 0xC9, 0x0F, 0x2F, 0xC1, 0x77, 0x05, 0x0F, 0x2F, 0xC6, 0x73, 0x03, 0x0F, 0x28, 0xC6 };
        // minss xmm0, xmm6; xorps xmm1, xmm1 (read further on); maxss xmm0, xmm6 or xmm1
        constexpr std::array<std::uint8_t, 16> kNewOg{ 0xF3, 0x0F, 0x5D, 0xC6, 0x0F, 0x57, 0xC9, 0xF3, 0x0F, 0x5F, 0xC6, 0x90, 0x90, 0x90, 0x90, 0x90 };
        // minss xmm0, xmm10; maxss xmm0, xmm11 (xmm10 = 0, xmm11 = 1)
        constexpr std::array<std::uint8_t, 10> kStockAe{ 0xF3, 0x41, 0x0F, 0x5D, 0xC2, 0xF3, 0x41, 0x0F, 0x5F, 0xC3 };
        constexpr std::array<std::uint8_t, 10> kNewAe{ 0xF3, 0x41, 0x0F, 0x5D, 0xC3, 0xF3, 0x41, 0x0F, 0x5F, 0xC3 };
        const std::span<const std::uint8_t> stock = *og ? std::span<const std::uint8_t>{ kStockOg } : kStockAe;
        const std::span<const std::uint8_t> changed = *og ? std::span<const std::uint8_t>{ kNewOg } : kNewAe;
        if (!VerifySite(kShine, site, stock))
            return;
        if (!REL::WriteSafe(site, changed.data(), changed.size())) {
            spdlog::error("{}: could not write the game's code", kShine);
            return;
        }
        g_shineLimit = site + (*og ? 10 : 9);
        g_shineStock = *og ? 0xC6 : 0xC3;
        g_shineFixed = *og ? 0xC1 : 0xC2;
        SetShine(a_on);
    }

    void Install()
    {
        const auto og = VerifiedRuntime("engine errors");
        if (!og)
            return;
        using fusionframework::hooks::Hook;
        const auto address = [](const REL::VariantID& a_id) { return REL::Relocation<std::uintptr_t>{ a_id }.address(); };

        if (const auto compare = address(ids::CompareLayers); VerifySite(kLayers, compare, kCompare))
            fusionframework::hooks::Install(Hook{ compare, reinterpret_cast<void*>(&CompareLayers), reinterpret_cast<void**>(&g_compare) }, kLayers);

        const std::array targets{ address(ids::UpdateSayOnce), address(ids::UpdateSpeechRepeat) };
        const auto& entries = *og ? kResetOg : kResetAe;
        if (VerifySite(kLines, targets[0], entries[0]) && VerifySite(kLines, targets[1], entries[1]))
            Detour(kLines, targets, std::array{ reinterpret_cast<std::uintptr_t>(&UpdateLines), reinterpret_cast<std::uintptr_t>(&UpdateChallenges) }, g_reset);
    }

    void Apply(const Settings& a_settings)
    {
        SetShine(a_settings.seeThroughShine);
        if (g_compare && g_layersOn.exchange(a_settings.layerOrder) != a_settings.layerOrder)
            spdlog::info("{} ({}): {} pairs of see-through layers put in another order than the game's so far", kLayers,
                a_settings.layerOrder ? "on" : "off", g_layersMoved.load());
        if (g_reset[1] && g_linesOn.exchange(a_settings.lineResets) != a_settings.lineResets)
            spdlog::info("{} ({}): {} lines and {} speech challenges freed that the game would have kept so far", kLines,
                a_settings.lineResets ? "on" : "off", g_linesFreed.load(), g_challengesFreed.load());
    }
}
