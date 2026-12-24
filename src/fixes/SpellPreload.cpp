#include "fusionframework/Game.h"
#include "SpellPreload.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"
#include <REL/Trampoline.h>

namespace fusionfixes::spellpreload
{
    namespace
    {
        // The game's queued load task for a spell, potion or enchantment.
        struct QueuedMagicItem
        {
            std::byte pad000[0x30];
            volatile long refCount;    // 030
            std::byte pad034[0xB4];
            void* projectileModel;    // 0E8
        };
        static_assert(offsetof(QueuedMagicItem, refCount) == 0x30);
        static_assert(offsetof(QueuedMagicItem, projectileModel) == 0xE8);

        using AddRequestFn = void (*)(QueuedMagicItem*, void*, const void*);
        using QueueMeFn = void (*)(QueuedMagicItem*);
        AddRequestFn g_addRequest = nullptr;
        QueueMeFn g_queueMe = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_SpellPreload" };

        // The task's constructor queues the textures of the projectile while nothing holds the task yet. Each texture
        // task takes and releases a reference to it, so textures that are already loaded, or a model without any,
        // delete the task before MagicItem::Preload uses it. Held from here until Preload has queued it.
        void AddProjectileHeld(QueuedMagicItem* a_task, void* a_model, const void* a_args)
        {
            ::InterlockedIncrement(&a_task->refCount);
            g_addRequest(a_task, a_model, a_args);
        }

        // Preload still holds its own reference here, so this release is never the last one.
        void QueueAndRelease(QueuedMagicItem* a_task)
        {
            g_queueMe(a_task);
            if (a_task->projectileModel)
                ::InterlockedDecrement(&a_task->refCount);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("spell preload");
        if (!og)
            return;
        using namespace fusionframework::ids::SpellPreload;
        const auto preload = REL::Relocation<std::uintptr_t>{ MagicItemPreload }.address();
        const auto addSite = *og ? REL::Relocation<std::uintptr_t>{ QueuedMagicItemCtorOg }.address() + kAddRequestCallOffsetOg :
                                   preload + kAddRequestCallOffsetAe;
        const auto queueSite = preload + (*og ? kQueueMeCallOffsetOg : kQueueMeCallOffsetAe);
        const auto calls = [](std::uintptr_t a_site, REL::VariantID a_target) {
            return scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(a_site), a_site,
                REL::Relocation<std::uintptr_t>{ a_target }.address());
        };
        // One without the other would leak or free the task, so both or neither.
        if (!calls(addSite, AddRequest) || !calls(queueSite, QueueMe)) {
            spdlog::warn("spell preload unchanged: MagicItem::Preload does not hold the expected calls");
            return;
        }
        g_trampoline.create(32);
        g_queueMe = reinterpret_cast<QueueMeFn>(g_trampoline.write_call<5>(queueSite, &QueueAndRelease));
        g_addRequest = reinterpret_cast<AddRequestFn>(g_trampoline.write_call<5>(addSite, &AddProjectileHeld));
        spdlog::info("spell preload: a spell with a projectile keeps its load task until it is queued");
    }
}
