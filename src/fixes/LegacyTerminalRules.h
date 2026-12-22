#pragma once

#include <algorithm>
#include <cmath>

namespace fusionfixes::legacyterminals {
    // From the furniture marker to the screen: 55 units for vanilla's desk terminals, 46 for its wall terminals.
    inline constexpr float kMarkerToScreen = 50.0F;

    // The marker in the reference's space; heading 0 looks along +Y and turns clockwise, as reference angles do.
    struct Marker {
        float x, y, heading;
    };

    struct Reference {
        float x, y, angleZ, scale;
    };

    // The engine's facing test, taken from the screen the marker's user looks at: the player is at most
    // acos(a_minDot) off straight in front of it, seen from above.
    inline bool InFrontOfScreen(const Reference& a_ref, const Marker& a_marker, float a_playerX, float a_playerY, float a_minDot)
    {
        const float sine = std::sin(a_marker.heading);
        const float cosine = std::cos(a_marker.heading);
        const float localX = (a_marker.x + sine * kMarkerToScreen) * a_ref.scale;
        const float localY = (a_marker.y + cosine * kMarkerToScreen) * a_ref.scale;
        const float refSine = std::sin(a_ref.angleZ);
        const float refCosine = std::cos(a_ref.angleZ);
        const float toPlayerX = a_playerX - (a_ref.x + localX * refCosine + localY * refSine);
        const float toPlayerY = a_playerY - (a_ref.y - localX * refSine + localY * refCosine);
        const float lookX = std::sin(a_marker.heading + a_ref.angleZ);
        const float lookY = std::cos(a_marker.heading + a_ref.angleZ);
        const float distance = std::hypot(toPlayerX, toPlayerY);
        return distance > 0.0F && -(toPlayerX * lookX + toPlayerY * lookY) >= a_minDot * distance;
    }

    // How far down (radians) to look straight at a screen, from the z of its outward direction: 0 for an upright one.
    inline float LookDown(float a_outwardZ)
    {
        return std::asin(std::clamp(a_outwardZ, 0.0F, 0.9F));
    }

    inline constexpr float kLookSpeed = 2.0F;  // radians a second: 45 degrees in 0.4 s

    inline float EaseLook(float a_shown, float a_target, float a_seconds)
    {
        const float step = kLookSpeed * a_seconds;
        return a_shown + std::clamp(a_target - a_shown, -step, step);
    }
}
