#include "fusionframework/Game.h"

#include "DrawPackets.h"
#include "DrawPacketsRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <RE/B/BSFadeNode.h>
#include <RE/B/BSGeometry.h>
#include <RE/B/BSRenderPass.h>
#include <RE/B/BSShader.h>
#include <RE/B/BSShaderProperty.h>
#include <RE/B/BSSkinInstance.h>

#include <mutex>
#include <set>

namespace fusionfixes::drawpackets {
    namespace {
        using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
        using MakeReady_t = std::uintptr_t (*)(RE::BSShaderProperty*, RE::BSGeometry*);
        using SetSkin_t = void (*)(RE::BSGeometry*, RE::BSSkin::Instance*);
        using RegisterPass_t = void (*)(void*, RE::BSRenderPass*, std::int32_t, bool);

        MakeReady_t g_makeLightingReady = nullptr;
        MakeReady_t g_makeEffectReady = nullptr;
        SetSkin_t g_setSkin = nullptr;
        RegisterPass_t g_registerPass = nullptr;
        bool g_installed = false;

        constexpr std::size_t kMaxReports = 50;

        struct Reported {
            std::mutex lock;
            std::set<std::string> names;
        };

        bool First(Reported& a_reported, const std::string& a_name)
        {
            const std::scoped_lock lock{ a_reported.lock };
            return a_reported.names.size() < kMaxReports && a_reported.names.insert(a_name).second;
        }

        std::string Name(const RE::BSGeometry& a_geometry, const RE::NiAVObject* a_model)
        {
            return std::format("'{}' of '{}'", a_geometry.name.c_str(), a_model ? a_model->name.c_str() : "");
        }

        // The game takes "is skinned" from the model file or the material, and the bones from the skin, and compares them nowhere.
        // SetFlag also has the shape's draws recorded again.
        void MatchSkin(RE::BSShaderProperty* a_property, const RE::BSGeometry* a_geometry, Reported& a_reported, std::string_view a_when)
        {
            if (!a_property || !a_geometry)
                return;
            const auto* skin = a_geometry->skinInstance.get();
            const bool skinned = skin && !skin->rawBones.empty();
            if (!WronglyMarked(a_property->flags.any(Flag::kSkinned), skinned, a_geometry->vertexDesc.HasFlag(RE::BSGraphics::Vertex::VF_SKINNED)))
                return;
            a_property->SetFlag(Flag::kSkinned, skinned);
            // Every head, beard and hair gets its skin before its mark: normal, so only the harmful case is reported.
            if (skinned)
                return;
            const RE::NiAVObject* model = a_geometry->parent;
            while (model && model->parent)
                model = model->parent;
            if (const auto name = Name(*a_geometry, model); First(a_reported, name))
                spdlog::info("draw packets: {} has no bones but was marked as skinned; corrected {}", name, a_when);
        }

        void MatchReadyShape(RE::BSShaderProperty* a_property, const RE::BSGeometry* a_geometry)
        {
            static Reported reported;
            MatchSkin(a_property, a_geometry, reported, "as it was loaded or copied");
        }

        std::uintptr_t MakeLightingReady(RE::BSShaderProperty* a_property, RE::BSGeometry* a_geometry)
        {
            const auto result = g_makeLightingReady(a_property, a_geometry);
            MatchReadyShape(a_property, a_geometry);
            return result;
        }

        std::uintptr_t MakeEffectReady(RE::BSShaderProperty* a_property, RE::BSGeometry* a_geometry)
        {
            const auto result = g_makeEffectReady(a_property, a_geometry);
            MatchReadyShape(a_property, a_geometry);
            return result;
        }

        // Severed limbs and some armor get their skin after they were made ready.
        void SetSkin(RE::BSGeometry* a_geometry, RE::BSSkin::Instance* a_skin)
        {
            static Reported reported;
            g_setSkin(a_geometry, a_skin);
            MatchSkin(static_cast<RE::BSShaderProperty*>(a_geometry->properties[1].get()), a_geometry, reported, "as its skin changed");
        }

        void ReportLeftOut(const RE::BSRenderPass& a_pass, const PacketHeader& a_packet)
        {
            static Reported reported;
            const auto* geometry = a_pass.geometry;
            if (const auto name = Name(*geometry, a_pass.shaderProperty->fadeNode); First(reported, name))
                spdlog::warn("draw packets: {} is left out: its recorded draw has no bones and {} bytes of constants (shader {}, technique {:X}, "
                             "marked as skinned {}, bones in its skin {})",
                    name, a_packet.constantBytes, a_pass.shader->shaderType, a_pass.passEnum, a_pass.shaderProperty->flags.any(Flag::kSkinned),
                    geometry->skinInstance ? geometry->skinInstance->rawBones.size() : 0);
        }

        // Runs on the render workers for every draw: it reads only what the game's function reads next.
        void RegisterPass(void* a_renderer, RE::BSRenderPass* a_pass, std::int32_t a_group, bool a_front)
        {
            if (const auto* packet = reinterpret_cast<const PacketHeader*>(a_pass->commandBuffer); packet && packet->boneBytes == 0) {
                const bool moved = a_pass->shaderProperty->flags.any(Flag::kTransformChanged);
                if (!BonesForTechnique(*packet, a_pass->passEnum) || !RoomForMatrices(*packet, moved, a_pass->shader->shaderType)) [[unlikely]] {
                    ReportLeftOut(*a_pass, *packet);
                    return;
                }
            }
            g_registerPass(a_renderer, a_pass, a_group, a_front);
        }
    }

    void Install()
    {
        constexpr auto name = "draw packets";
        const auto og = VerifiedRuntime(name);
        if (!og)
            return;
        using namespace fusionframework::ids::DrawPackets;
        const std::array targets{ REL::Relocation<std::uintptr_t>{ MakeLightingValid }.address(), REL::Relocation<std::uintptr_t>{ SetupEffectGeometry }.address(),
            REL::Relocation<std::uintptr_t>{ SetSkinInstance }.address(), REL::Relocation<std::uintptr_t>{ RegisterPassGeometryGroup }.address() };
        const std::array<std::span<const std::uint8_t>, 4> bytes{ kMakeLightingValid, *og ? kSetupEffectGeometryOg : kSetupEffectGeometryAe,
            kSetSkinInstance, *og ? kRegisterPassOg : kRegisterPassAe };
        for (std::size_t i = 0; i < targets.size(); ++i)
            if (!VerifySite(name, targets[i], bytes[i]))
                return;
        using fusionframework::hooks::Hook;
        const std::array hooks{ Hook{ targets[0], reinterpret_cast<void*>(&MakeLightingReady), reinterpret_cast<void**>(&g_makeLightingReady) },
            Hook{ targets[1], reinterpret_cast<void*>(&MakeEffectReady), reinterpret_cast<void**>(&g_makeEffectReady) },
            Hook{ targets[2], reinterpret_cast<void*>(&SetSkin), reinterpret_cast<void**>(&g_setSkin) },
            Hook{ targets[3], reinterpret_cast<void*>(&RegisterPass), reinterpret_cast<void**>(&g_registerPass) } };
        g_installed = fusionframework::hooks::Install(hooks, name);
        if (g_installed)
            spdlog::info("draw packets installed");
    }
}

// fusionframework/EngineFixes.h asks this by name, so a mod built on these headers still runs on an older DLL.
extern "C" __declspec(dllexport) bool FusionFramework_DrawPacketsGuarded()
{
    return fusionfixes::drawpackets::g_installed;
}
