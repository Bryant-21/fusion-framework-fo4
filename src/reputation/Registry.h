#pragma once

namespace F4SE { class SerializationInterface; }
namespace RE::BSScript { class IVirtualMachine; }

namespace fusionframework::reputation::registry
{
    // kGameDataReady: reads every catalog and resolves its forms; wakes the module when any names a loaded plugin.
    void Install();
    // After a load and on a new game: adopts and mirrors karma, re-derives FNV threshold values, re-reads bounties.
    void Refresh();
    // kPreLoadGame: actor values the load restores are not changes.
    void BeforeLoad();
    // After the hostility setting changes: turn member factions hostile, or back, to match it.
    void ReconcileHostility();
    bool RegisterNatives(RE::BSScript::IVirtualMachine* vm);

    void Save(const F4SE::SerializationInterface* serialization);
    bool Load(const F4SE::SerializationInterface* serialization, std::uint32_t type, std::uint32_t version, std::uint32_t length);
    void Revert();
}
