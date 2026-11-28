#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

namespace bridge::flight
{
    // FO4 combat AI never chooses flight for a creature: flight is directed (packages, scenes, scripts). This is the director
    // Tales' ScorchbeastRaceScript proved in game, made native for bridged races that both fly and walk: a random dwell per
    // state, an early flip after losing a share of health, land out of combat, no flight indoors.
    struct Cadence
    {
        float groundMin{ 20 }, groundMax{ 60 };
        float flightMin{ 25 }, flightMax{ 75 };
        float damageFlip{ 0.25F };  // fraction of max health lost within one state
    };

    // A rider steers a cruising flyer (API SetFlightSteer): it turns toward the wanted heading the short way round, faster
    // the further off, and never tighter than a dragon banks.
    struct Steer
    {
        float heading{};  // radians, the game's heading
        float speed{};    // u/s along the flyer's own heading
        float climb{};    // u/s, negative sinks
    };

    inline float SteerTurnRate(float wanted, float heading, float gain = 2.0F, float limit = 1.2F)
    {
        return std::clamp(std::remainder(wanted - heading, 6.2831853F) * gain, -limit, limit);
    }

    enum class Order
    {
        None,
        TakeOff,
        Land
    };

    struct Director
    {
        float dwell{ -1 };  // < 0: no state entered yet
        float elapsed{};
        float healthAtEntry{};

        // random01 in [0, 1) rolls the next dwell. canTakeOff: Actor::CanFly on the flying race, and not in an interior.
        // hold: another plugin keeps the flyer in the air (true) or on the ground (false) whatever the fight, e.g. a ridden
        // dragon that waits for its rider's order.
        Order Update(float seconds, bool inCombat, bool airborne, bool canTakeOff, float health, float random01,
            const Cadence& cadence = {}, std::optional<bool> hold = {})
        {
            if (airborne && health <= 0) {
                return Order::Land;  // race FlightDeferKill holds the death until the (crash) landing ends
            }
            if (hold) {
                dwell = -1;
                if (*hold) {
                    return !airborne && canTakeOff ? Order::TakeOff : Order::None;
                }
                return airborne ? Order::Land : Order::None;
            }
            if (!inCombat) {
                dwell = -1;
                return airborne ? Order::Land : Order::None;
            }
            if (dwell < 0) {
                dwell = airborne ? std::lerp(cadence.flightMin, cadence.flightMax, random01) :
                                   std::lerp(cadence.groundMin, cadence.groundMax, random01);
                elapsed = 0;
                healthAtEntry = health;
                return Order::None;
            }
            elapsed += seconds;
            if (elapsed < dwell && healthAtEntry - health < cadence.damageFlip) {
                return Order::None;
            }
            dwell = -1;
            return airborne ? Order::Land : canTakeOff ? Order::TakeOff : Order::None;
        }

        // A playing action (breath, bite) holds the order back, not the dwell: a dragon breathing nonstop took 2 to 4
        // minutes to leave the ground on a 20 to 60 s dwell (11-15).
        void Wait(float seconds)
        {
            if (dwell >= 0) {
                elapsed += seconds;
            }
        }
    };

    // A living flyer's landing (no PathingRequestFlyLand brought it down): sink in flight clips, start the land clip near the
    // ground and time the sink so it ends there, touch down (FlightLanded) only on the ground.
    struct DescentSettings
    {
        float landClipHeight{ 400 };  // feet above ground when the land clip starts
        float touchdownHeight{ 48 };
        float sinkRate{ 700 };        // u/s before the land clip, and the cap after it
        float timeout{ 20 };          // no ground found (water, a gap): land where it is
    };

    struct DescentStep
    {
        bool touchdown{};
        bool startLandClip{};
        float sinkRate{};  // u/s down
    };

    // height: feet above ground, none when no ground was found. landClip: the land clip started (landLeft = its seconds left).
    inline DescentStep Descent(std::optional<float> height, bool flying, bool landClip, float landLeft, float elapsed,
        const DescentSettings& settings = {})
    {
        const bool grounded = (height && *height <= settings.touchdownHeight) || !flying;
        if ((grounded && (!landClip || landLeft <= 0)) || elapsed > settings.timeout) {
            return { true, false, 0 };
        }
        const bool start = !landClip && height && *height <= settings.landClipHeight;
        // shortcut: the clip's length is unknown until it starts, so the first frame of it sinks at the full rate.
        const float rate = landClip && height ? std::min(settings.sinkRate, *height / std::max(landLeft, 0.25F)) : settings.sinkRate;
        return { false, start, rate };
    }
}
