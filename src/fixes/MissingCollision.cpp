#include "fusionframework/Game.h"

#include "MissingCollision.h"

#include <RE/B/bhkNPCollisionObject.h>
#include <RE/B/bhkPhysicsSystem.h>
#include <RE/H/hknpPhysicsSystemData.h>

#include <atomic>

namespace fusionfixes::missingcollision {
    namespace {
        // A model file whose collision the game cannot read still gets a collision object with a physics system, but the
        // system is empty. The engine reads and writes the body it never got and crashes when a cell with that model loads.
        // A node without collision is fine, so the object is taken off its node once the model file is linked.
        using PostLinkObject_t = void (*)(RE::bhkNPCollisionObject*, RE::NiStream&);
        PostLinkObject_t g_postLinkObject = nullptr;

        constexpr std::uint32_t kMaxReports = 50;

        void PostLinkObject(RE::bhkNPCollisionObject* a_object, RE::NiStream& a_stream)
        {
            const RE::NiPointer<RE::bhkNPCollisionObject> keep{ a_object };
            g_postLinkObject(a_object, a_stream);
            const auto* system = a_object->system.get();
            const auto* data = system ? system->systemData.get() : nullptr;
            auto* node = a_object->sceneObject;
            if (!system || (data && !data->m_bodyCinfos.empty()) || !node || node->collisionObject.get() != a_object)
                return;
            node->collisionObject = nullptr;
            static std::atomic<std::uint32_t> reports{};
            if (reports.fetch_add(1) < kMaxReports)
                spdlog::warn("missing collision: '{}' has collision data the game cannot read; it stays without collision", node->name.c_str());
        }
    }

    void Install()
    {
        REL::Relocation<std::uintptr_t> table{ RE::VTABLE::bhkNPCollisionObject[0] };
        g_postLinkObject = reinterpret_cast<PostLinkObject_t>(table.write_vfunc(0x21, PostLinkObject));
        spdlog::info("missing collision installed");
    }
}
