#ifndef FUSIONFRAMEWORK_LIGHT_LOD_CORE
#define FUSIONFRAMEWORK_LIGHT_LOD_CORE

// The per-sprite rules, shared word for word by Sprites.hlsl and the tests.

#ifdef __cplusplus
#include <cmath>
namespace fusionframework::lightlod {
using std::exp;
#define LL_INLINE inline
#else
#define LL_INLINE
#endif

// The sprites fade out over the last fifth of the user's max distance.
static const float LL_kFarBandShare = 0.2f;
// A bulb's size, and the halo's share of the light's radius (the lit area around it, seen from far away). A quarter
// made 30-40 px clouds of a few lamps at 30k units, wider than the lit ground they stand for.
static const float LL_kBulbUnits = 12.0f;
static const float LL_kHaloShare = 0.125f;
// Never sub-pixel: a point smaller than this twinkles under TAA and the upscalers.
static const float LL_kMinSigmaPx = 0.7f;
static const float LL_kMaxHaloSigmaPx = 48.0f;
// A halo wider than this angle (as a share of the focal length) is a near lamp's lit surroundings: its light spreads
// instead of covering more screen at the same brightness.
static const float LL_kHaloRefRadians = 0.0026f;
// Peaks in scene-linear units at brightness 1, before the light's own colour and fade. At 8 the nearest sprites peaked at
// 8-50 where the game's own distant emitters reach 0.4, and the bloom spread each into a ball; at 2 the brightest adds 2.2
// and the far ones stay clear points.
static const float LL_kCorePeak = 2.0f;
static const float LL_kHaloPeak = 0.12f;
// The quad covers three sigmas of the wider Gaussian.
static const float LL_kExtentSigmas = 3.0f;
static const float LL_kCellUnits = 4096.0f;
// The loaded-cell mask holds a grid up to this wide; cells of a wider grid past it count as attached.
static const int LL_kGridMaskSide = 16;
// A sprite whose peak adds less than this to the darkest night changes no pixel.
static const float LL_kFaint = 2e-4f;

LL_INLINE float LL_Sat(float a_value)
{
    return a_value < 0.0f ? 0.0f : (a_value > 1.0f ? 1.0f : a_value);
}

LL_INLINE float LL_Smooth(float a_edge0, float a_edge1, float a_x)
{
    float t = LL_Sat((a_x - a_edge0) / (a_edge1 - a_edge0 > 1e-6f ? a_edge1 - a_edge0 : 1e-6f));
    return t * t * (3.0f - 2.0f * t);
}

// 1 out to the last fifth of a_maxDistance from the camera, 0 at it.
LL_INLINE float LL_DistanceFade(float a_distance, float a_maxDistance)
{
    return 1.0f - LL_Smooth(a_maxDistance * (1.0f - LL_kFarBandShare), a_maxDistance, a_distance);
}

// The bit of exterior cell (a_cellX, a_cellY) in the loaded grid's mask, row by row from its corner cell; -1 outside
// the grid, LL_kGridMaskSide squared or more for a cell of a wider grid that the mask cannot hold.
LL_INLINE int LL_GridBit(int a_cellX, int a_cellY, int a_minX, int a_minY, int a_dimension)
{
    int x = a_cellX - a_minX;
    int y = a_cellY - a_minY;
    if (x < 0 || y < 0 || x >= a_dimension || y >= a_dimension)
        return -1;
    if (x >= LL_kGridMaskSide || y >= LL_kGridMaskSide)
        return LL_kGridMaskSide * LL_kGridMaskSide;
    return y * LL_kGridMaskSide + x;
}

// A lamp's shown amount follows its target over time, so a lamp fades instead of popping and a target that flips
// frame to frame (foliage under the TAA jitter) settles to its average; a_rate is this frame's share of the way,
// 1 - exp(-dt / tau). Below 0 the value was never set: it takes the target at once, so a lamp seen for the first time
// is not faded in. The last thousandth snaps, so a lamp that faded out reaches 0 and stops being drawn.
static const float LL_kFollowSnap = 1e-3f;

LL_INLINE float LL_Follow(float a_current, float a_target, float a_rate)
{
    if (a_current < 0.0f)
        return a_target;
    float next = a_current + (a_target - a_current) * a_rate;
    return (next > a_target ? next - a_target : a_target - next) < LL_kFollowSnap ? a_target : next;
}

// The Gaussians end at the quad's edge instead of being cut there: three sigmas leave 1% of a peak that can stand
// 1000 times over the night scene, a visible square.
LL_INLINE float LL_EdgeWindow(float a_radiusPx, float a_extentPx)
{
    float e2 = a_extentPx * a_extentPx > 1e-6f ? a_extentPx * a_extentPx : 1e-6f;
    float t = LL_Sat(1.0f - a_radiusPx * a_radiusPx / e2);
    return t * t;
}

// A Gaussian's sigma in pixels for a_units of world size at a_distance; a_focalPx is half the render height times
// the projection's P11.
LL_INLINE float LL_TrueSigmaPx(float a_units, float a_focalPx, float a_distance)
{
    return a_units * a_focalPx / (a_distance > 1.0f ? a_distance : 1.0f);
}

LL_INLINE float LL_ClampedSigmaPx(float a_trueSigmaPx, float a_maxPx)
{
    float s = a_trueSigmaPx > LL_kMinSigmaPx ? a_trueSigmaPx : LL_kMinSigmaPx;
    return s < a_maxPx ? s : a_maxPx;
}

// A sprite's light grows as 1/d at every distance (an artistic choice: 1/d^2 makes the far city vanish). Held at the
// minimum size it dims by the sigma ratio; wider than a_refSigmaPx its peak falls as it grows, so a near lamp gets
// wider, not brighter (a constant peak made near lamps 1/d^2 bright balls that Lamp Glow then scattered).
LL_INLINE float LL_SizeDim(float a_trueSigmaPx, float a_clampedSigmaPx, float a_refSigmaPx)
{
    float unresolved = a_clampedSigmaPx > 0.0f ? LL_Sat(a_trueSigmaPx / a_clampedSigmaPx) : 0.0f;
    float resolved = a_trueSigmaPx > a_refSigmaPx ? a_refSigmaPx / a_trueSigmaPx : 1.0f;
    return unresolved * resolved;
}

LL_INLINE float LL_Gaussian(float a_radiusPx, float a_sigmaPx)
{
    float s = a_sigmaPx > 1e-3f ? a_sigmaPx : 1e-3f;
    return exp(-0.5f * a_radiusPx * a_radiusPx / (s * s));
}

// A depth tap hides the lamp when the scene there is clearly nearer: the bias keeps a lamp on coarse LOD ground from being
// swallowed by it.
LL_INLINE bool LL_TapBlocked(float a_sceneDistance, float a_lampDistance)
{
    float bias = 0.03f * a_lampDistance > 50.0f ? 0.03f * a_lampDistance : 50.0f;
    return a_sceneDistance < a_lampDistance - bias;
}

// The weather's distance fog as a uniform medium of extinction a_sigma that starts a_start units out. It never hides more
// than the game's own fog does to distant land, which stops at a set amount.
LL_INLINE float LL_FogTransmittance(float a_distance, float a_sigma, float a_start, float a_floor)
{
    float tau = a_sigma * (a_distance > a_start ? a_distance - a_start : 0.0f);
    float open = exp(-(tau < 30.0f ? tau : 30.0f));
    return open > a_floor ? open : a_floor;
}

#ifdef __cplusplus
}
#endif

#endif
