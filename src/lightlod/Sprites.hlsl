// Far lamps as small HDR sprites, added to the scene before upscaling, bloom and the tone map. Compiled behind Core.hlsl.
// UpdateCS follows how much of each lamp shows, 64 lamps (one chunk) a group; SpriteVS and SpritePS draw the chunks in view, six
// vertices a lamp. A lamp that shows nothing or is off screen collapses in the vertex shader.

cbuffer Frame : register(b0)
{
    row_major float4x4 gInvViewProj;  // render-relative world <- clip (decoded depth), jitter included
    row_major float4x4 gViewProj;     // clip <- render-relative world, jitter included
    float4 gCamera;                   // xyz camera, render-relative; w focal length (px)
    float4 gOrigin;                   // xyz render origin (absolute world)
    float4 gFull;                     // xy render size (px)
    float4 gFade;                     // x max distance, y fog extinction per unit, z fog start, w least light the fog lets through
    float4 gLook;                     // x brightness (night included), y size
    float4 gRates;                    // this frame's follow rates: x visibility, y presence
    int4 gGrid;                       // x, y the loaded grid's corner cell; z its dimension (0: no grid)
    uint4 gGridMask[2];               // the grid's attached cells, one bit each (LL_GridBit)
};

struct Lamp
{
    float3 pos;  // from its chunk's centre
    float radius;
    float3 color;
    uint on;
};
struct Chunk
{
    float3 centre;  // render-relative
    uint first;
    uint count;
    uint handsOver;  // the game draws these lamps itself in the cells it has attached
    uint2 unused;
};
StructuredBuffer<Lamp> Lamps : register(t0);
Texture2D<float> Depth : register(t1);
// Per lamp, followed over time: x how much of it the scene leaves visible (-1 until first seen on screen), y how much it is
// present (on, not drawn by the game, inside the max distance; -1 until first set).
StructuredBuffer<float2> Shown : register(t2);
StructuredBuffer<Chunk> Chunks : register(t3);
RWStructuredBuffer<float2> ShownRW : register(u0);

static const uint kChunkLamps = 64;
static const float kSkyDepth = 0.99999994;
static const float kTapPx = 1.5;
static const float2 kCorners[6] = { float2(-1, -1), float2(1, -1), float2(-1, 1), float2(-1, 1), float2(1, -1), float2(1, 1) };

float DecodeDepth(float raw)
{
    return raw <= 0.01 ? raw * 100.0 : raw * 1.01 - 0.01;
}

float SceneDistance(float2 pixel, float raw)
{
    float2 ndc = pixel / gFull.xy * float2(2.0, -2.0) + float2(-1.0, 1.0);
    float4 p = mul(float4(ndc, DecodeDepth(raw), 1.0), gInvViewProj);
    return length(p.xyz / (abs(p.w) > 1e-8 ? p.w : 1e-8) - gCamera.xyz);
}

// The game draws the lamps of its attached cells itself; a cell of the grid still loading is not drawn yet.
bool GameDrawsLamp(float3 pos)
{
    int bit = LL_GridBit((int)floor(pos.x / LL_kCellUnits), (int)floor(pos.y / LL_kCellUnits), gGrid.x, gGrid.y, gGrid.z);
    if (bit < 0)
        return false;
    if (bit >= LL_kGridMaskSide * LL_kGridMaskSide)
        return true;
    return ((gGridMask[bit >> 7][((uint)bit >> 5) & 3u] >> ((uint)bit & 31u)) & 1u) != 0u;
}

// Five taps against the scene depth, distant land included: a wire over one of them dims the lamp a fifth.
float TapVisibility(float2 pixel, float d)
{
    static const float2 taps[5] = { float2(0, 0), float2(kTapPx, 0), float2(-kTapPx, 0), float2(0, kTapPx), float2(0, -kTapPx) };
    float open = 0.0;
    [unroll]
    for (uint t = 0; t < 5; ++t) {
        float2 q = clamp(pixel + taps[t], 0.0, gFull.xy - 1.0);
        float raw = Depth.Load(int3(q, 0));
        open += raw < kSkyDepth && LL_TapBlocked(SceneDistance(floor(q) + 0.5, raw), d) ? 0.0 : 0.2;
    }
    return open;
}

[numthreads(64, 1, 1)]
void UpdateCS(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    Chunk chunk = Chunks[group.x];
    if (index >= chunk.count)
        return;
    uint i = chunk.first + index;
    Lamp lamp = Lamps[i];
    float3 p = lamp.pos + chunk.centre;
    float d = length(p - gCamera.xyz);
    float2 shown = ShownRW[i];
    bool on = lamp.on != 0u && !(chunk.handsOver != 0u && GameDrawsLamp(p + gOrigin.xyz));
    shown.y = LL_Follow(shown.y, on ? LL_DistanceFade(d, gFade.x) : 0.0, gRates.y);
    // Off screen the taps cannot be read: the visibility is held until the lamp comes back.
    float4 clip = mul(float4(p, 1.0), gViewProj);
    if (clip.w > 1e-4) {
        float2 ndc = clip.xy / clip.w;
        if (all(abs(ndc) <= 1.0)) {
            float2 pixel = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5) * gFull.xy;
            shown.x = LL_Follow(shown.x, TapVisibility(pixel, d), gRates.x);
        }
    }
    ShownRW[i] = shown;
}

struct VSOut
{
    float4 position : SV_Position;
    float2 offsetPx : TEXCOORD0;
    nointerpolation float2 sigmas : TEXCOORD1;  // core, halo (px)
    nointerpolation float3 core : TEXCOORD2;    // peak colours
    nointerpolation float3 halo : TEXCOORD3;
    nointerpolation float3 geo : TEXCOORD4;  // x quad extent (px), y lamp distance, z halo reach (units)
};

VSOut Culled()
{
    VSOut o = (VSOut)0;
    o.position = float4(0.0, 0.0, -1.0, 1.0);  // behind the near plane: clipped
    return o;
}

VSOut SpriteVS(uint vertex : SV_VertexID, uint instance : SV_InstanceID)
{
    Chunk chunk = Chunks[instance / kChunkLamps];
    uint index = instance % kChunkLamps;
    if (index >= chunk.count)
        return Culled();
    uint i = chunk.first + index;
    float2 shown = Shown[i];
    float amount = max(shown.x, 0.0) * max(shown.y, 0.0);
    if (!(amount > 0.0))
        return Culled();
    Lamp lamp = Lamps[i];
    float3 p = lamp.pos + chunk.centre;
    float d = length(p - gCamera.xyz);
    float4 clip = mul(float4(p, 1.0), gViewProj);
    if (!(clip.w > 1e-4))
        return Culled();
    float2 ndc = clip.xy / clip.w;

    float coreTrue = LL_TrueSigmaPx(LL_kBulbUnits * gLook.y, gCamera.w, d);
    float coreSigma = LL_ClampedSigmaPx(coreTrue, LL_kMaxHaloSigmaPx);
    float haloUnits = LL_kHaloShare * lamp.radius * gLook.y;
    float haloTrue = LL_TrueSigmaPx(haloUnits, gCamera.w, d);
    float haloSigma = LL_ClampedSigmaPx(haloTrue, LL_kMaxHaloSigmaPx);
    float extent = LL_kExtentSigmas * max(coreSigma, haloSigma);
    // The whole quad, not just its centre, decides: a halo does not pop as its lamp crosses the screen's edge.
    if (any(abs(ndc) > 1.0 + extent * 2.0 / gFull.xy))
        return Culled();

    float weight = amount * LL_FogTransmittance(d, gFade.y, gFade.z, gFade.w) * gLook.x;
    VSOut o;
    o.core = lamp.color * (weight * LL_kCorePeak * LL_SizeDim(coreTrue, coreSigma, LL_kMinSigmaPx));
    o.halo = lamp.color * (weight * LL_kHaloPeak * LL_SizeDim(haloTrue, haloSigma, LL_kHaloRefRadians * gCamera.w));
    float3 peak = o.core + o.halo;
    if (max(peak.x, max(peak.y, peak.z)) < LL_kFaint)
        return Culled();
    float2 corner = kCorners[vertex];
    o.offsetPx = corner * extent;
    // Depth is not tested here (UpdateCS's taps and the halo's own test do it), so z only has to stay inside the clip volume.
    o.position = float4(ndc + corner * extent * 2.0 / gFull.xy, 0.5, 1.0);
    o.sigmas = float2(coreSigma, haloSigma);
    o.geo = float3(extent, d, LL_kExtentSigmas * haloUnits);
    return o;
}

float4 SpritePS(VSOut i) : SV_Target
{
    float r = length(i.offsetPx);
    float3 halo = i.halo * LL_Gaussian(r, i.sigmas.y);
    // The halo is the lit ground around the lamp: where the scene stands clearly in front of that ground (a leaf before the
    // lamp) it hides the halo. The core is a point: the lamp's own visibility (UpdateCS) covers it.
    float raw = Depth.Load(int3(i.position.xy, 0));
    if (raw < kSkyDepth && LL_TapBlocked(SceneDistance(i.position.xy, raw) + i.geo.z, i.geo.y))
        halo = 0.0;
    return float4((i.core * LL_Gaussian(r, i.sigmas.x) + halo) * LL_EdgeWindow(r, i.geo.x), 0.0);
}
