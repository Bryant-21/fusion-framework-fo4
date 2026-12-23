// Falling and blowing weather and far storms (docs/weather.md). FallVS/FallPS draw the bits near the camera, AirPS marches the
// closed air and the storms at a quarter of the resolution each way, ComposePS lays that over the scene. BoltVS/BoltPS draw
// lightning, FlashPS its light on the land.

cbuffer Frame : register(b0)
{
    row_major float4x4 gViewProj;     // clip <- render-relative world, jitter included
    row_major float4x4 gInvViewProj;
    row_major float4x4 gMask;         // the rain mask's clip <- position from the camera, column vectors
    float4 gEye;                      // xyz camera, render-relative; w focal length (px)
    float4 gScreen;                   // xy render size (px), zw its inverse
    float4 gForward;                  // xyz the way the camera looks; w 1 with a rain mask
    float4 gSun;                      // xyz toward the sun; w height of the camera over the ground
    float4 gSunColor;
    float4 gAmbient;                  // the fog's far color, what lit air looks like; w seconds
    float4 gMarch;                    // x steps through the air, y through a storm, z storms, w funnels
    float4 gCameraMotion;             // xyz units a second
    float4 gUp;                       // xyz the world's up in the camera's axes; w how much snow lies, 0 to 1
    float4 gPlace;                    // xyz the camera in the world, within one repeat of the noise
    float4 gSkylight;                 // the sky low over the land; w height of the camera in the world
    float4 gFogRange;                 // the land's fog: x nearest, y farthest
    float4 gFogHeights;               // xy middle and reach of its height near the camera, zw far away
    float4 gFogCurve;                 // x power, y most, z share of it high up
    float4 gRight;                    // xyz the camera's right in the world
    float4 gAbove;                    // xyz the camera's up in the world
};

struct AirLayer
{
    float4 color;    // rgb, w extinction a unit
    float4 scroll;   // xyz how far the wind has carried the gusts, w height the air thins out by
};
struct StormShape
{
    float4 place;    // xy centre, z ground, w radius; from the camera
    float4 heights;  // x base, y top, z extinction, w where in the noise its veil comes from
    float4 color;    // rgb, w share of cloud
    float4 parts;    // x share of the veil under the cloud, y share of a wall on the ground, zw lean over its own height
                     // or, for a hurricane, the cosine and sine of its turn
    float4 flash;    // xyz where, from the camera; w strength
    float4 scroll;   // xyz where in the noise its shape comes from, w 1 for a hurricane
    float4 cloud;    // rgb
};
struct Funnel
{
    float4 place;    // xy its foot, z the ground there, w half its width under the cloud; from the camera
    float4 shape;    // x its height, yz how far its top is from its foot, w extinction across it
    float4 color;    // rgb, w its turn
    float4 sway;     // xy where in its sway it is, z where in the noise it comes from, w the way the dust has risen
};

Texture2D<float> Depth : register(t0);
Texture2D<float> RainMask : register(t1);
Texture3D<float2> Noise : register(t2);
Texture2D<float4> Air : register(t3);
Texture2D<float> AirDepth : register(t4);
Texture2D<float2> Normal : register(t5);
SamplerState Wrap : register(s0);
SamplerState Clamp : register(s1);

static const float kSkyDepth = 0.99999994;
static const float kFar = 4e6;

// First-person models keep the first hundredth of the depth buffer.
float DecodeDepth(float raw) { return raw <= 0.01 ? 0.0 : raw * 1.0101010 - 0.010101; }

float LinearDepth(float raw)
{
    if (raw >= kSkyDepth) return kFar;
    return 1.0 / (DecodeDepth(raw) * gInvViewProj[2][3] + gInvViewProj[3][3]);
}

// 0 under a roof, 1 in the open or outside the mask. `p` from the camera.
float Open(float3 p)
{
    if (gForward.w == 0) return 1;
    float4 clip = mul(gMask, float4(p, 1));
    float2 uv = clip.xy * float2(0.5, -0.5) + 0.5;
    if (any(uv != saturate(uv))) return 1;
    return RainMask.SampleLevel(Clamp, uv, 0) < clip.z - 0.0015 ? 0 : 1;
}

float Phase(float cosine, float g)
{
    return (1 - g * g) / pow(abs(1 + g * g - 2 * g * cosine), 1.5) * 0.25;
}

// ---- Bits near the camera

cbuffer Fall : register(b1)
{
    float4 fColor;       // rgb, w alpha
    float4 fShape;       // x half box, y radius, z flutter, w shutter (s)
    float4 fCell;        // xyz the box centre's place in the wrapped box, w seconds
    float4 fTravel[4];   // xyz how far each speed class has gone, in boxes
    float4 fVelocity[4]; // xyz units a second
};

struct Bit
{
    float4 position : SV_Position;
    float2 corner : CORNER;
    nointerpolation float4 color : COLOR;
    nointerpolation float2 depth : DEPTH;  // x linear depth, y softness
};

float3 Hash3(uint n)
{
    uint3 v = uint3(n * 1664525u + 1013904223u, n * 22695477u + 1u, n * 134775813u + 97u);
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return (v >> 8) * (1.0 / 16777216.0);
}

Bit FallVS(uint vertex : SV_VertexID, uint bit : SV_InstanceID)
{
    Bit result = (Bit)0;
    result.position = float4(0, 0, -1, 1);
    const float3 random = Hash3(bit);
    const uint speed = bit & 3;
    const float halfBox = fShape.x;
    float3 p = (frac(random + fTravel[speed].xyz - fCell.xyz) * 2 - 1) * halfBox;
    const float edge = saturate((1 - max(max(abs(p.x), abs(p.y)), abs(p.z)) / halfBox) * 6);
    p += gForward.xyz * halfBox * 0.6;
    const float swing = fCell.w * (0.8 + random.x * 1.4) + random.y * 6.2831853;
    p.xy += float2(sin(swing), cos(swing * 0.83)) * fShape.z;

    const float distance = length(p);
    float alpha = fColor.a * edge * smoothstep(12, 60, distance);
    if (alpha < 0.004 || Open(p) == 0) return result;

    const float3 dash = (fVelocity[speed].xyz - gCameraMotion.xyz) * fShape.w * 0.5;
    const float reach = min(length(dash), 45);
    const float3 along = dash * (reach / max(length(dash), 1e-3));
    const float4 head = mul(float4(gEye.xyz + p + along, 1), gViewProj);
    const float4 tail = mul(float4(gEye.xyz + p - along, 1), gViewProj);
    if (head.w < 8 || tail.w < 8) return result;

    const float2 headPx = head.xy / head.w * gScreen.xy * float2(0.5, -0.5);
    const float2 tailPx = tail.xy / tail.w * gScreen.xy * float2(0.5, -0.5);
    const float size = fShape.y * (0.6 + 0.8 * random.z);
    const float truePx = size * gEye.w / head.w;
    const float px = clamp(truePx, 0.75, 24);
    // A bit smaller than a pixel keeps its light, not its size, and one drawn as a streak spreads over it.
    alpha *= min(truePx * truePx / (px * px) * 1.6, 1);
    float2 way = headPx - tailPx;
    const float streak = length(way);
    way = streak > 0.01 ? way / streak : float2(1, 0);
    alpha *= sqrt(px / (px + streak * 0.5));

    static const float2 corners[6] = {float2(-1, -1), float2(1, -1), float2(-1, 1), float2(-1, 1), float2(1, -1), float2(1, 1)};
    const float2 corner = corners[vertex];
    const float4 end = corner.x > 0 ? head : tail;
    const float2 offsetPx = way * corner.x * px + float2(-way.y, way.x) * corner.y * px;
    result.position = end;
    result.position.xy += offsetPx * gScreen.zw * float2(2, -2) * end.w;
    // The world draws behind the first-person models' share of the buffer.
    result.position.z = end.z * 0.99 + 0.01 * end.w;
    result.corner = corner;
    const float3 toBit = p / max(distance, 1);
    const float3 light = gAmbient.rgb + gSunColor.rgb * (0.35 + 1.4 * Phase(dot(toBit, gSun.xyz), 0.55));
    result.color = float4(fColor.rgb * light, alpha);
    result.depth = float2(head.w, max(size * 6, 10));
    return result;
}

float4 FallPS(Bit input) : SV_Target
{
    const float raw = Depth.Load(int3(input.position.xy, 0));
    const float soft = raw <= 0.01 ? 0 : saturate((LinearDepth(raw) - input.depth.x) / input.depth.y);
    const float shape = saturate(1.25 - dot(input.corner, input.corner) * 1.25);
    const float alpha = input.color.a * shape * soft;
    return float4(input.color.rgb * alpha, alpha);
}

// ---- Snow on whatever faces up, blended into the scene's albedo before it is lit

struct Screen
{
    float4 position : SV_Position;
    float2 uv : UV;
};

float3 AtDepth(float2 pixel, float linearDepth)
{
    const float2 ndc = pixel * gScreen.zw * float2(2, -2) + float2(-1, 1);
    const float4 at = mul(float4(ndc, 0.5, 1), gInvViewProj);
    const float3 ray = at.xyz / at.w - gEye.xyz;
    return ray * (linearDepth / dot(ray, gForward.xyz));
}

static const float kNoiseTile = 5200;

float4 SettlePS(Screen input) : SV_Target
{
    const int3 pixel = int3(input.position.xy, 0);
    const float raw = Depth.Load(pixel);
    clip(min(raw - 0.01, kSkyDepth - raw));
    const float2 packed = Normal.Load(pixel) * 4 - 2;
    const float squared = dot(packed, packed);
    const float up = dot(float3(packed * sqrt(saturate(1 - squared / 4)), squared / 2 - 1), gUp.xyz);
    const float3 p = AtDepth(input.position.xy, LinearDepth(raw));
    const float3 at = (p + gPlace.xyz) / kNoiseTile;
    const float patches = Noise.SampleLevel(Wrap, at * 2, 0).x * 0.6 + Noise.SampleLevel(Wrap, at * 17, 0).y * 0.4;
    // It gathers on the flat first and in patches, then closes over all but the steep.
    const float need = lerp(1.35, 0.25, gUp.w);
    const float cover = smoothstep(need, need + 0.22, up + (patches - 0.5) * 0.6) * saturate(gUp.w * 8);
    clip(cover - 0.004);
    float open = 0;
    [unroll] for (uint i = 0; i < 4; ++i) open += Open(p + float3(float(i & 1) * 36 - 18, float(i >> 1) * 36 - 18, 6)) * 0.25;
    return float4(0.46, 0.49, 0.54, cover * open * 0.94);
}

// ---- The air, a quarter of the resolution each way

cbuffer Volumes : register(b2)
{
    AirLayer vAir[4];
    StormShape vStorms[24];
    Funnel vFunnels[8];
};

Screen ScreenVS(uint vertex : SV_VertexID)
{
    Screen result;
    result.uv = float2(vertex & 1, vertex >> 1) * 2;
    result.position = float4(result.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return result;
}

struct AirOut
{
    float4 light : SV_Target0;  // rgb scattered in, a what is left of the scene
    float depth : SV_Target1;
};

float Bayer(uint2 p)
{
    static const uint order[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    return (order[(p.y & 3) * 4 + (p.x & 3)] + 0.5) / 16.0;
}

// The closed air around the camera.
void MarchAir(float3 ray, float far, float jitter, float cosine, inout float3 light, inout float left)
{
    float thickest = 0, overhead = 0;
    [unroll] for (uint i = 0; i < 4; ++i) {
        thickest += vAir[i].color.a;
        overhead += vAir[i].color.a * vAir[i].scroll.w;
    }
    if (thickest <= 0) return;
    // What hangs above keeps the sun out.
    const float shade = exp(-0.5 * min(overhead, 2.6));
    const float3 sunLight = gAmbient.rgb * lerp(0.7, 1, shade) + gSunColor.rgb * (0.12 + 0.9 * Phase(cosine, 0.6)) * shade;
    const float reach = min(far, 3.5 / thickest);
    const uint steps = (uint)gMarch.x;
    float before = 0;
    [loop] for (uint s = 0; s < steps && left > 0.02; ++s) {
        // Steps grow with distance: the near gusts are the ones seen moving.
        const float share = (s + jitter) / steps;
        const float t = reach * share * share;
        const float end = reach * (s + 1.0) * (s + 1.0) / (steps * steps);
        const float3 p = ray * t;
        const float open = t < 4000 ? Open(p) : 1;
        const float height = max(p.z + gSun.w, 0);
        float3 scatter = 0;
        float sigma = 0;
        [unroll] for (uint k = 0; k < 4; ++k) {
            const float2 n = Noise.SampleLevel(Wrap, (p + vAir[k].scroll.xyz) * float3(1, 1, 2) / kNoiseTile, 0);
            const float gust = 0.35 + 1.9 * n.x * n.x + 0.5 * (n.y - 0.5);
            const float amount = vAir[k].color.a * max(gust, 0.05) * exp(-height / max(vAir[k].scroll.w, 1));
            sigma += amount;
            scatter += amount * vAir[k].color.rgb;
        }
        sigma *= open;
        scatter *= open;
        const float through = exp(-sigma * (end - before));
        if (sigma > 0) light += left * (1 - through) * scatter / sigma * sunLight;
        left *= through;
        before = end;
    }
}

float Lumps(float broad, float3 at, bool fine)
{
    if (!fine) return broad - 0.5;
    return broad - 0.5 + 0.42 * (Noise.SampleLevel(Wrap, at * 3.1 + 0.31, 0).x - 0.5) + 0.20 * (Noise.SampleLevel(Wrap, at * 9.7 + 0.77, 0).y - 0.5);
}

float2 Turned(float2 p, float2 turn) { return float2(p.x * turn.x - p.y * turn.y, p.x * turn.y + p.y * turn.x); }

// Arms wound around a clear eye.
float HurricaneDensity(StormShape storm, float3 q, float height, bool fine, out float cloudy)
{
    const float up = (height - storm.heights.x) / (storm.heights.y - storm.heights.x);
    const float r = length(q.xy);
    // The farther out, the more it trails behind. That winds the arms and draws the cloud out along them.
    float2 trail;
    sincos(3.4 * log(r + 0.05), trail.y, trail.x);
    const float2 wound = Turned(Turned(q.xy, storm.parts.zw), trail);
    const float3 at = float3(wound * 2, q.z * 3) + storm.scroll.xyz;
    const float lumps = Lumps(Noise.SampleLevel(Wrap, at, 0).x, at, fine);
    const float along = wound.x / max(r, 1e-3);
    const float arms = 0.5 + 0.5 * along * (4 * along * along - 3);
    const float body = lerp(1, arms, smoothstep(0.14, 0.42, r)) * smoothstep(0, 0.35, 1 - r);
    // The wall of the eye leans outward, and is the highest part of it.
    const float eye = smoothstep(0, 0.03, r - 0.075 - 0.04 * saturate(up) + 0.03 * lumps);
    const float cover = smoothstep(0.34, 0.52, body + 0.9 * lumps) * eye;
    const float crown = lerp(1, 0.4, smoothstep(0.08, 0.8, r)) * (0.55 + 0.45 * cover);
    const float cloud = up > -0.15 ? cover * smoothstep(0, 0.05, up + 0.3 * lumps) * smoothstep(0, 0.08, crown - up + 0.8 * lumps) * storm.color.w : 0;
    float veil = 0;
    if (height < storm.heights.x) {
        const float2 streaks = Noise.SampleLevel(Wrap, float3(wound * 11 + storm.scroll.xy, storm.heights.w + q.z), 0);
        veil = cover * (0.15 + 1.3 * streaks.y * streaks.y) * storm.parts.x;
    }
    cloudy = cloud / max(cloud + veil, 1e-4);
    return cloud + veil;
}

// How thick a storm is at a place, 0 to 1 and a little over. `q` from its foot, in its radii; `cloudy` 1 in its cloud.
float StormDensity(StormShape storm, float3 q, float height, bool fine, out float cloudy)
{
    [branch] if (storm.scroll.w > 0) return HurricaneDensity(storm, q, height, fine, cloudy);
    const float base = storm.heights.x, top = storm.heights.y;
    q.xy -= storm.parts.zw * q.z;
    const float r = length(q.xy);
    const float3 at = q * float3(1, 1, 1.3) * 0.68 + storm.scroll.xyz;
    const float lumps = Lumps(Noise.SampleLevel(Wrap, at, 0).x, at, fine);
    cloudy = 1;

    // A flat dark underside, a waist and an anvil.
    const float up = (height - base) / (top - base);
    const float girth = 0.84 - 0.26 * smoothstep(0, 0.5, up) + 0.36 * smoothstep(0.62, 0.95, up);
    const float cloud = up > -0.15 ? smoothstep(0, 0.16, girth - r + 0.7 * lumps) * smoothstep(0, 0.05, up + 0.16 * lumps) *
                                     smoothstep(0, 0.10, 1 - up + 0.35 * lumps) * storm.color.w : 0;

    // The veil hangs from it in streaks that fray toward the ground.
    float veil = 0;
    if (height < base && storm.parts.x > 0) {
        const float down = saturate((height - storm.place.z) / (base - storm.place.z));
        const float2 streaks = Noise.SampleLevel(Wrap, float3(q.xy * 1.9 + storm.scroll.xy, storm.heights.w + q.z * 0.15), 0);
        veil = smoothstep(0, 0.3, 0.74 - r + 0.7 * (streaks.x - 0.5)) * (0.25 + 1.3 * streaks.y * streaks.y) * lerp(0.7, 1, down) * storm.parts.x;
    }

    // A wall boils up at its rim and thins out above.
    float wall = 0;
    if (storm.parts.y > 0) {
        const float high = saturate((height - storm.place.z) / (top - storm.place.z));
        wall = smoothstep(0, 0.14, 0.92 - 0.20 * high - r + 0.6 * lumps) * smoothstep(0, 0.22, 0.86 - high + 0.75 * lumps) * storm.parts.y;
    }

    const float sum = cloud + veil + wall;
    cloudy = cloud / max(sum, 1e-4);
    return sum;
}

// How much of what stands there the land's own fog hides.
float LandFog(float distance, float height)
{
    const float share = saturate((distance - gFogRange.x) / max(gFogRange.y - gFogRange.x, 1));
    const float2 high = saturate((height - gFogHeights.xz) / max(2 * gFogHeights.yw, 1) + 0.5);
    const float most = lerp(gFogCurve.y, 1, saturate((share - 0.75) * 4));
    return min(pow(share, gFogCurve.x), most) * lerp(1, gFogCurve.z, lerp(high.x, high.y, share));
}

// What the funnels in a ray's way make of it: rgb their light, a what they let through.
struct Veil
{
    float4 light;
    float at;  // how far away they are
};

// The middle of a funnel at a share of its height, and its half width there: never thinner than the eye still sees.
float3 Ring(Funnel funnel, float up)
{
    const float2 sway = float2(sin(funnel.sway.x + up * 5.3), sin(funnel.sway.y + up * 4.1)) * funnel.place.w * 0.7 * up * (1.3 - up);
    return float3(funnel.place.xy + funnel.shape.yz * up * up + sway, max(funnel.place.w * (0.13 + 0.2 * up + 0.67 * up * up * up * up), 0.003 * length(funnel.place.xy)));
}

Veil MarchFunnels(float3 ray, float far, float jitter)
{
    Veil veil;
    veil.light = float4(0, 0, 0, 1);
    veil.at = 0;
    float weights = 0;
    const float flat = max(dot(ray.xy, ray.xy), 1e-6);
    const float3 pale = lerp(gSkylight.rgb, dot(gSkylight.rgb, 1 / 3.0), 0.7);  // dirt stays brown under a blue sky
    [loop] for (uint i = 0; i < (uint)gMarch.w; ++i) {
        const Funnel funnel = vFunnels[i];
        const float width = funnel.place.w, tall = funnel.shape.x;
        // Where the ray comes closest to it. Its middle there depends on the height, so once more.
        float t = dot(ray.xy, funnel.place.xy) / flat;
        float3 ring = Ring(funnel, saturate((ray.z * t - funnel.place.z) / tall));
        t = max(dot(ray.xy, ring.xy) / flat, 0);
        const float level = saturate((ray.z * t - funnel.place.z) / tall);
        ring = Ring(funnel, level);
        const float2 miss = ray.xy * t - ring.xy;
        const float wide = max(ring.z * 1.6, width * 0.75 * smoothstep(0.14, 0.1, level)), chord = wide * wide - dot(miss, miss);
        if (chord <= 0) continue;
        const float reach = sqrt(chord / flat);
        const float2 slab = float2(funnel.place.z - 200, funnel.place.z + tall) / (abs(ray.z) < 1e-5 ? 1e-5 : ray.z);
        const float from = max(t - reach, max(min(slab.x, slab.y), 0)), to = min(t + reach, min(max(slab.x, slab.y), far));
        if (to <= from) continue;
        const uint steps = 12;
        const float stride = (to - from) / steps;
        [loop] for (uint s = 0; s < steps && veil.light.a > 0.02; ++s) {
            const float at = from + (s + jitter) * stride;
            const float3 p = ray * at;
            const float up = saturate((p.z - funnel.place.z) / tall);
            const float3 middle = Ring(funnel, up);
            const float2 off = (p.xy - middle.xy) / middle.z;
            const float out01 = length(off);
            float2 turn;
            sincos(funnel.color.w * (1.6 - up) + up * 7, turn.y, turn.x);
            const float2 streaks = Noise.SampleLevel(Wrap, float3(Turned(off, turn) * 0.23 + funnel.sway.z, up * tall / 9000 - funnel.sway.w), 0);
            const float body = smoothstep(1.25, 0.6, out01 + 1.2 * (streaks.x - 0.5)) * (0.2 + 2 * streaks.y * streaks.y) * smoothstep(1, 0.78, up);
            // Dust whirls around its foot.
            const float dust = 0.4 * smoothstep(1, 0.2, out01 * middle.z / (0.7 * width) + 1.1 * (streaks.y - 0.5)) * smoothstep(0.1, 0, up);
            const float density = (body + dust) * smoothstep(20, 260, at);
            const float clear = exp(-density * funnel.shape.w / middle.z * stride * (dust > body ? 0.4 : 1));
            const float share = veil.light.a * (1 - clear);
            const float lit = 0.5 + 0.5 * dot(off / max(out01, 0.2), gSun.xy) * saturate(out01);
            const float3 incoming = pale * lerp(0.24, 0.1, up) + gSunColor.rgb * 0.05 * lit;
            // Half the fog is enough for something that has to be seen coming.
            const float seen = 1 - 0.5 * LandFog(at * lerp(1, 0.05, saturate((p.z - funnel.place.z) / 10000)), gSkylight.w + p.z);
            veil.light.rgb += share * seen * funnel.color.rgb * incoming;
            veil.light.a -= share * seen;
            veil.at += share * at;
            weights += share;
        }
    }
    veil.at = weights > 0 ? veil.at / weights : 1e9;
    return veil;
}

void MarchStorm(StormShape storm, float3 ray, float far, float jitter, float cosine, inout Veil veil, inout float3 light, inout float left)
{
    const float R = storm.place.w, reach = R * 1.2;
    const float2 centre = storm.place.xy;
    const float a = max(dot(ray.xy, ray.xy), 1e-6), b = dot(ray.xy, centre), c = dot(centre, centre) - reach * reach;
    const float root = b * b - a * c;
    if (root <= 0) return;
    const float2 slab = float2(storm.place.z - 600, storm.heights.y) / (abs(ray.z) < 1e-5 ? 1e-5 : ray.z);
    const float from = max((b - sqrt(root)) / a, max(min(slab.x, slab.y), 0));
    const float to = min((b + sqrt(root)) / a, min(max(slab.x, slab.y), far));
    if (to <= from) return;

    // A hurricane is so wide that its near side takes most of the steps.
    const bool wide = storm.scroll.w > 0;
    const uint steps = (uint)gMarch.y * (wide ? 2 : 1);
    const float bend = wide ? 1.8 : 1, sunward = wide ? 0.045 : 0.16;
    // Thick cloud sends the sun back out whichever way it came in, brightest around the sun itself.
    const float forward = 0.16 + 0.5 * Phase(cosine, 0.7);
    float3 glow = 0;
    float through = 1, where = 0, weight = 0, before = 0;
    [loop] for (uint s = 0; s < steps && through > 0.02; ++s) {
        const float share01 = (s + jitter) / steps, t = from + (to - from) * pow(share01, bend), stride = (to - from) * bend * pow(share01, bend - 1) / steps;
        if (before == 0 && t > veil.at) {
            before = through;
            through *= veil.light.a;
        }
        const float3 p = ray * t;
        float cloudy, unused;
        float density = StormDensity(storm, float3(p.xy - centre, p.z - storm.place.z) / R, p.z, true, cloudy);
        // The air right around the camera is the weather's own business.
        density *= smoothstep(1500, 9000, t);
        if (density <= 0.002) continue;
        const float3 toSun = p + gSun.xyz * R * sunward;
        const float shade = StormDensity(storm, float3(toSun.xy - centre, toSun.z - storm.place.z) / R, toSun.z, false, unused);
        const float up = saturate((p.z - storm.heights.x) / (storm.heights.y - storm.heights.x));
        const float lit = exp(-3.5 * shade) * lerp(0.35, 1, up) + 0.05;
        // Under the cloud it is dark, whatever hangs there.
        float3 incoming = gSkylight.rgb * lerp(0.24, 0.95, up) + gSunColor.rgb * lit * forward;
        const float3 off = p - storm.flash.xyz;
        incoming += float3(0.72, 0.82, 1) * storm.flash.w * exp(-dot(off, off) / (0.02 * R * R));
        const float clear = exp(-density * storm.heights.z * stride);
        const float share = through * (1 - clear);
        glow += share * lerp(storm.color.rgb, storm.cloud.rgb, cloudy) * incoming;
        where += share * t;
        weight += share;
        through *= clear;
    }
    if (weight <= 0) return;
    // Its foot stands in the land's haze and its top above most of it. It fades into the horizon behind it, whatever the weather.
    const float at = where / weight, height = ray.z * at;
    // From within a hurricane its walls are the horizon.
    const float hidden = wide ? smoothstep(0.6, 1.1, length(centre) / R) : 1;
    const float seen = 1 - hidden * LandFog(at * lerp(1, 0.05, saturate((height - storm.place.z) / 10000)), gSkylight.w + height);
    light += left * (glow * seen + before * veil.light.rgb);
    left *= saturate(1 - weight * seen - before * (1 - veil.light.a));
    if (before == 0) return;
    veil.light = float4(0, 0, 0, 1);
    veil.at = 1e9;
}

AirOut AirPS(Screen input)
{
    AirOut result;
    const uint2 pixel = input.position.xy;
    const float raw = Depth.Load(int3(min(pixel * 4 + 2, (uint2)gScreen.xy - 1), 0));
    const float depth = LinearDepth(raw <= 0.01 ? 1 : raw);
    const float2 ndc = (pixel * 4 + 2.5) * gScreen.zw * float2(2, -2) + float2(-1, 1);
    const float4 at = mul(float4(ndc, 0.5, 1), gInvViewProj);
    float3 ray = at.xyz / at.w - gEye.xyz;
    ray = normalize(ray);
    const float far = min(depth / max(dot(ray, gForward.xyz), 0.05), kFar);
    const float cosine = dot(ray, gSun.xyz);
    float3 light = 0;
    float left = 1;
    MarchAir(ray, far, Bayer(pixel), cosine, light, left);
    Veil veil = MarchFunnels(ray, far, Bayer(pixel));
    [loop] for (uint i = 0; i < (uint)gMarch.z && left > 0.02; ++i) MarchStorm(vStorms[i], ray, far, Bayer(pixel), cosine, veil, light, left);
    result.light = float4(light + left * veil.light.rgb, left * veil.light.a);
    result.depth = depth;
    return result;
}

// Takes the 4 x 4 jitter pattern out, keeping edges in depth.
AirOut SmoothPS(Screen input)
{
    const int2 pixel = input.position.xy;
    const int2 last = (int2)ceil(gScreen.xy / 4) - 1;
    const float depth = AirDepth.Load(int3(pixel, 0));
    float4 sum = 0;
    float weights = 0;
    [unroll] for (int y = -2; y <= 1; ++y)
        [unroll] for (int x = -2; x <= 1; ++x) {
            const int3 q = int3(clamp(pixel + int2(x, y), 0, last), 0);
            const float other = AirDepth.Load(q);
            const float weight = 1 / (1 + 60 * abs(other - depth) / min(other, depth));
            sum += Air.Load(q) * weight;
            weights += weight;
        }
    AirOut result;
    result.light = sum / weights;
    result.depth = depth;
    return result;
}

float4 ComposePS(Screen input) : SV_Target
{
    const float raw = Depth.Load(int3(input.position.xy, 0));
    clip(raw - 0.01);
    const float depth = LinearDepth(raw);
    const int2 last = (int2)ceil(gScreen.xy / 4) - 1;
    const float2 at = input.position.xy / 4 - 0.5;
    const int2 corner = floor(at);
    const float2 f = at - corner;
    const float4 share = float4((1 - f.x) * (1 - f.y), f.x * (1 - f.y), (1 - f.x) * f.y, f.x * f.y);
    float4 sum = 0;
    float weights = 0;
    [unroll] for (int i = 0; i < 4; ++i) {
        const int3 q = int3(clamp(corner + int2(i & 1, i >> 1), 0, last), 0);
        const float other = AirDepth.Load(q);
        const float weight = (share[i] + 0.001) / (1 + 60 * abs(other - depth) / min(other, depth));
        sum += Air.Load(q) * weight;
        weights += weight;
    }
    return sum / weights;
}

// ---- Lightning

cbuffer Bolt : register(b1)
{
    float4 bFoot;   // xyz where it strikes, render-relative; w how high it begins above that
    float4 bLight;  // rgb
    float4 bShape;  // x its seed, y half its width, z how bright it is, w the sparks at its foot before it comes
};
Texture2D<float4> Albedo : register(t3);

// -1 to 1, in straight lines from one whole number to the next.
float2 Jag(float at, uint strand)
{
    const uint n = (uint)at + strand * 977u + (uint)bShape.x;
    return lerp(Hash3(n).xy, Hash3(n + 1).xy, frac(at)) * 2 - 1;
}

float2 Lean() { return (Hash3((uint)bShape.x).xy - 0.5) * 0.5; }

// The way of the bolt at a share of its height.
float3 Channel(float up)
{
    float2 off = Lean() * up;
    float size = 0.055, often = 4;
    [unroll] for (uint i = 0; i < 5; ++i) {
        off += Jag(up * often, i) * size * min(up * often, 1);
        size *= 0.52;
        often *= 2.3;
    }
    return bFoot.xyz + float3(off, up) * bFoot.w;
}

static const uint kPieces = 96;

struct Spark
{
    float4 position : SV_Position;
    float side : SIDE;
    nointerpolation float2 size : SIZE;  // x half width of the core (px), y linear depth
    float strength : STRENGTH;
};

// Line 0 is the bolt, the next six its branches, the last four the sparks that rise where it will strike.
float3 Along(uint strand, float share, out float strength)
{
    if (strand == 0) {
        strength = smoothstep(1, 0.7, share);
        return Channel(share);
    }
    const float3 random = Hash3((uint)bShape.x + strand * 131u);
    float2 aside;
    sincos(random.x * 6.2831853, aside.y, aside.x);
    const bool spark = strand > 6;
    strength = (1 - share) * (spark ? 1 : 0.45);
    const float reach = spark ? 90 + 140 * random.y : bFoot.w * (0.08 + 0.16 * random.y);
    const float3 from = spark ? bFoot.xyz + float3(aside * 60 * random.z, 0) : Channel(0.25 + 0.6 * random.z);
    const float3 way = spark ? float3(aside * 0.35, 1) : float3(aside * 0.75, -0.8);
    const float often = spark ? 9 : 14;
    return from + (way * share + float3(Jag(share * often, strand + 8), 0) * 0.11 * min(share * often, 1)) * reach;
}

Spark BoltVS(uint vertex : SV_VertexID, uint strand : SV_InstanceID)
{
    Spark result = (Spark)0;
    result.position = float4(0, 0, -1, 1);
    const float glow = strand > 6 ? bShape.w : bShape.z;
    if (glow <= 0) return result;
    static const float2 corners[6] = {float2(0, -1), float2(1, -1), float2(0, 1), float2(0, 1), float2(1, -1), float2(1, 1)};
    const float2 corner = corners[vertex % 6];
    const uint piece = vertex / 6;
    float ignored;
    const float4 tail = mul(float4(Along(strand, float(piece) / kPieces, ignored), 1), gViewProj);
    const float4 head = mul(float4(Along(strand, float(piece + 1) / kPieces, ignored), 1), gViewProj);
    if (head.w < 8 || tail.w < 8) return result;
    float2 way = (head.xy / head.w - tail.xy / tail.w) * gScreen.xy * float2(0.5, -0.5);
    way /= max(length(way), 1e-3);
    const float4 end = corner.x > 0 ? head : tail;
    Along(strand, (piece + corner.x) / kPieces, result.strength);
    // Never thinner than the eye still sees, however far away.
    const float core = clamp((strand == 0 ? 1 : strand > 6 ? 0.1 : 0.5) * bShape.y * gEye.w / end.w, 0.55, 40);
    result.strength *= glow;
    result.size = float2(core, end.w);
    result.side = corner.y * (core + 1);
    result.position = end;
    result.position.xy += float2(-way.y, way.x) * result.side * gScreen.zw * float2(2, -2) * end.w;
    result.position.z = end.z * 0.99 + 0.01 * end.w;
    return result;
}

float4 BoltPS(Spark input) : SV_Target
{
    const float raw = Depth.Load(int3(input.position.xy, 0));
    if (raw <= 0.01 || LinearDepth(raw) < input.size.y) discard;
    return float4(bLight.rgb * input.strength * saturate(input.size.x + 0.5 - abs(input.side)) * min(input.size.x, 1), 0);
}

// What the bolt lights: the land around it, the clouds, and the air close to it.
float4 FlashPS(Screen input) : SV_Target
{
    const int3 pixel = int3(input.position.xy, 0);
    const float raw = Depth.Load(pixel);
    clip(raw - 0.01);
    const float depth = LinearDepth(raw);
    const float3 p = AtDepth(input.position.xy, min(depth, kFar));
    const float distance = length(p);
    const float3 ray = p / distance, foot = bFoot.xyz - gEye.xyz;

    // The nearest the ray comes to the bolt, as an angle.
    const float3 way = float3(Lean(), 1);
    const float turned = dot(ray, way), size = dot(way, way);
    const float up = clamp((turned * dot(ray, foot) - dot(way, foot)) / max(size - turned * turned, 1e-4), 0, bFoot.w);
    const float3 nearest = Channel(up / bFoot.w) - gEye.xyz;
    const float along = dot(ray, nearest), away = length(nearest);
    const float aside = along > 0 ? length(cross(ray, nearest / away)) : 9;
    const float3 flash = bLight.rgb * bShape.z;
    const float halo = along < distance ? 0.03 * exp(-aside * 16) + 0.012 * exp(-aside * 5) : 0;
    if (raw >= kSkyDepth) return float4(flash * (halo + 0.004 * saturate(ray.z * 4)), 0);
    const float3 to = float3(foot.xy, clamp(p.z + 1500, foot.z, foot.z + bFoot.w)) - p;
    const float reach = length(to);
    const float2 packed = Normal.Load(pixel) * 4 - 2;
    const float squared = dot(packed, packed);
    const float3 normal = float3(packed * sqrt(saturate(1 - squared / 4)), squared / 2 - 1);
    const float facing = saturate(0.35 + 0.65 * dot(normal, float3(dot(to, gRight.xyz), dot(to, gAbove.xyz), dot(to, gForward.xyz)) / reach));
    const float3 land = Albedo.Load(pixel).rgb * facing * 0.35 / (1 + reach * reach / (5200.0 * 5200.0));
    return float4(flash * (halo + land * (1 - LandFog(distance, gSkylight.w + p.z))), 0);
}
