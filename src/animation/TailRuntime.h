#pragma once

namespace RE
{
    class Actor;
}

namespace bridge::beasttail
{
    // From the Actor::UpdateMagic detour (actor-update job threads), for every actor. Actors whose 3D carries no
    // TailBone01 skin bone only get a cheap rescan every few seconds; the pose is written on the F4SE task thread.
    void Tick(RE::Actor* actor, bool bridged);
    // Main thread, before a save loads or a new game starts: drops every entry and the 3D it holds.
    void Reset();
}
