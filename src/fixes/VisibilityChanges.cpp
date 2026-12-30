#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"

#include "VisibilityChanges.h"
#include "VisibilityChangesRules.h"
#include "../GameIDs.h"

namespace fusionfixes::visibilitychanges
{
    namespace
    {
        // The list of objects to check for visibility has a lock that its own thread cannot take twice, and the game
        // allocates memory while it holds it. When memory is short, that allocation unloads a cell, which changes the
        // same list: the thread then waits for itself for good. Such a change now waits until the lock is free.
        using Change_t = void (*)(void*, RE::NiAVObject*);
        using Update_t = void (*)(void*, bool);
        Change_t g_register = nullptr;
        Change_t g_unregister = nullptr;
        Update_t g_update = nullptr;

        struct Change
        {
            Change_t apply;
            void* visibility;
            RE::NiPointer<RE::NiAVObject> object;
        };
        thread_local OneAtATime<Change> t_changes;

        void Run(auto a_work)
        {
            t_changes.Run(a_work, [](const Change& a_change) { a_change.apply(a_change.visibility, a_change.object.get()); });
        }

        template <Change_t& Original>
        void ChangeObject(void* a_visibility, RE::NiAVObject* a_object)
        {
            if (a_object && !t_changes.Wait({ Original, a_visibility, RE::NiPointer<RE::NiAVObject>{ a_object } }))
                Run([&] { Original(a_visibility, a_object); });
        }

        void Update(void* a_visibility, bool a_wait)
        {
            Run([&] { g_update(a_visibility, a_wait); });
        }
    }

    void Install()
    {
        namespace ids = fusionframework::ids;
        const fusionframework::hooks::Hook hooks[]{
            { ids::MergedScenery::RegisterDynamicObject, reinterpret_cast<void*>(&ChangeObject<g_register>), reinterpret_cast<void**>(&g_register) },
            { ids::MergedScenery::UnregisterDynamicObject, reinterpret_cast<void*>(&ChangeObject<g_unregister>), reinterpret_cast<void**>(&g_unregister) },
            { ids::VisibilityChanges::Update, reinterpret_cast<void*>(&Update), reinterpret_cast<void**>(&g_update) }
        };
        if (fusionframework::hooks::Install(hooks, "visibility changes"))
            spdlog::info("visibility changes installed");
    }
}
