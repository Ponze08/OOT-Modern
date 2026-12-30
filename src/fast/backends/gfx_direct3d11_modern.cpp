#ifdef ENABLE_DX11

// Modern renderer for the Direct3D 11 backend (see fast/modern_render.h):
// - sun shadow map: two orthographic cascades rendered from the world triangles of the previous pass;
// - per-pixel lighting: done by the world shaders (o_modern in default.shader.hlsl) with the constants set here;
// - screen-space effects at the end of the world pass: ambient occlusion, bloom, sharpening and colour grading.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

#include <windows.h>
#include <wrl/client.h>

#include <d3d11.h>
#include <d3dcompiler.h>

#ifndef _LANGUAGE_C
#define _LANGUAGE_C
#endif

#include "fast/backends/gfx_window_manager_api.h"
#include "fast/backends/gfx_direct3d_common.h"
#define DECLARE_GFX_DXGI_FUNCTIONS
#include "fast/backends/gfx_dxgi.h"
#include "ship/Context.h"
#include "spdlog/spdlog.h"

using Microsoft::WRL::ComPtr;

namespace Fast {

namespace {

// Colour of the scene's light, brightest channel 1: dividing by it gives back the colour of the surface
void LightTint(const ModernSceneParams& params, float tint[4]) {
    float most = 0.0f;
    for (int i = 0; i < 3; i++) {
        tint[i] = params.skyColor[i] + params.sunColor[i] * 0.7f;
        most = std::max(most, tint[i]);
    }
    for (int i = 0; i < 3; i++) {
        tint[i] = most > 0.0f ? tint[i] / most : 1.0f;
    }
    tint[3] = 0.0f;
}

// Matches cbuffer ModernCB in default.shader.hlsl
struct ModernWorldCB {
    float sunDir[4];
    float sunColor[4];
    float skyColor[4];
    float groundColor[4];
    float eye[4];
    float lighting[4];
    float shadowRow[6][4];
    float shadowParams[4];
    float skyZenith[4];
    float skyHorizon[4];
    float water[16][4];
    float waterY[4][4];
    float waterInfo[4];
    float pointPos[8][4];
    float pointColor[8][4];
    float pointInfo[4];
    float debug[4];
    float gameLight[5][4];
};

struct ModernShadowCB {
    float rows[4][4];
    float wind[4];
};

// Matches cbuffer PostCB in kPostShader
struct ModernPostCB {
    float invRow[4][4];
    float clipRow[4][4];
    float viewport[4];
    float target[4];
    float eye[4];
    float ao[4];
    float bloom[4];
    float grade[4];
    float misc[4];
    float ssr[4]; // floor shine, wetness, reflection texture width, height
    float shafts[4];     // strength, light position (uv x, y), visibility
    float exposure[4];   // key (0 off), lowest, highest, adaptation step
    float prerender[4];  // pre-rendered background rectangle (uv)
    float shaftColor[4]; // rgb, w: brightness above which pixels give shafts besides the sky
    float dof[4];        // strength (0 off), focus distance (0: autofocus on the centre of the shot)
};

struct ModernPassCB {
    float texel[4];
    float params[4];
};

constexpr int kBloomLevels = 5;

const char* kShadowShader = R"(
cbuffer ShadowCB : register(b0) {
    float4 rows[4];
    float4 wind; // x, z: wind direction; y: sway of the leaves in world units; w: time
};

float4 VSShadow(float3 pos : POSITION) : SV_Position {
    float4 p = float4(pos, 1.0);
    return float4(dot(rows[0], p), dot(rows[1], p), dot(rows[2], p), 1.0);
}

// Surfaces with holes: only the opaque part of their texture casts
Texture2D g_cutout : register(t0);
SamplerState g_cutoutSampler : register(s0);

struct CutoutVertex {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float2 limit : TEXCOORD1; // highest texture coordinates, 0: the texture repeats
};

CutoutVertex VSCutout(float3 pos : POSITION, float2 uv : TEXCOORD0, float2 limit : TEXCOORD1, float leaves : TEXCOORD2) {
    if (leaves > 0.5) {
        // The same sway as in the world shader
        float t = wind.w;
        float phase = dot(pos.xz, float2(0.021, 0.017)) + pos.y * 0.013;
        float sway = sin(t * 1.7 + phase) * 0.6 + sin(t * 3.1 + phase * 2.3) * 0.25 + sin(t * 7.0 + phase * 5.0) * 0.15;
        pos += float3(wind.x, sin(t * 2.3 + phase * 1.7) * 0.3, wind.z) * sway * wind.y;
    }
    CutoutVertex o;
    o.pos = VSShadow(pos);
    o.uv = uv;
    o.limit = limit;
    return o;
}

void PSCutout(CutoutVertex i) {
    float2 size;
    g_cutout.GetDimensions(size.x, size.y);
    float2 uv = i.uv;
    if (i.limit.x > 0.0) uv.x = clamp(uv.x, 0.5 / size.x, i.limit.x);
    if (i.limit.y > 0.0) uv.y = clamp(uv.y, 0.5 / size.y, i.limit.y);
    clip(g_cutout.Sample(g_cutoutSampler, uv).a - 0.35);
}
)";

const char* kPostShader = R"(
cbuffer PostCB : register(b0) {
    float4 invRow[4];  // (ndc x, ndc y, depth, 1) -> homogeneous world position
    float4 clipRow[4]; // world -> clip
    float4 viewport;   // 3D viewport: x, top, width, height in target pixels
    float4 target;     // width, height, 1 / width, 1 / height
    float4 eye;        // camera position
    float4 ao;         // strength, radius, fade start, fade end (world units)
    float4 bloom;      // threshold, knee, intensity
    float4 grade;      // amount, saturation, contrast, vignette
    float4 misc;       // sharpening, ambient occlusion texture size
    float4 ssr;        // floor shine, wetness, reflection texture size
    float4 shafts;     // strength, light position (uv), visibility
    float4 exposure;   // key (0 off), lowest, highest, adaptation step
    float4 prerender;  // pre-rendered background rectangle (uv x0, y0, x1, y1); empty when x1 <= x0
    float4 shaftColor; // rgb, w: brightness above which pixels give shafts besides the sky
    float4 dof;        // strength (0 off), focus distance (0: autofocus on the centre of the shot)
};

cbuffer PassCB : register(b1) {
    float4 passTexel;  // xy: source texel size, zw: blur step
    float4 passParams; // x: weight
};

Texture2D g_scene : register(t0);
#if MODERN_MSAA
Texture2DMS<float> g_depth : register(t1);
#else
Texture2D<float> g_depth : register(t1);
#endif
Texture2D g_aux : register(t2);
Texture2D g_src : register(t3);
Texture2D g_refl : register(t4);
Texture2D g_blur : register(t5);
Texture2D g_exposure : register(t6);
Texture2D g_shafts : register(t7);
Texture2D g_dofNear : register(t8); // quarter size copy of the frame
Texture2D g_dofFar : register(t9);  // eighth size
SamplerState g_linear : register(s0);
SamplerState g_point : register(s1);

struct VSOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOut VSFull(uint id : SV_VertexID) {
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    o.uv = uv;
    return o;
}

float LoadDepth(int2 p) {
    p = clamp(p, int2(0, 0), int2(target.xy) - 1);
#if MODERN_MSAA
    return g_depth.Load(p, 0);
#else
    return g_depth.Load(int3(p, 0));
#endif
}

float3 WorldPos(float2 px, float d) {
    float2 ndc = float2((px.x - viewport.x) / viewport.z * 2.0 - 1.0, 1.0 - (px.y - viewport.y) / viewport.w * 2.0);
    float4 c = float4(ndc, d, 1.0);
    float4 w = float4(dot(invRow[0], c), dot(invRow[1], c), dot(invRow[2], c), dot(invRow[3], c));
    return w.xyz / w.w;
}

float Ign(float2 p) {
    return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}

// Ambient occlusion (half resolution): hemisphere samples around the surface tested against the depth buffer.
// Output: r = visibility, g = distance from the camera (for depth-aware blur and upsampling).
float4 PSAo(VSOut i) : SV_Target {
    int2 p = int2(i.uv * target.xy);
    float d = LoadDepth(p);
    if (d >= 0.99999) {
        return float4(1.0, 60000.0, 0.0, 0.0);
    }
    float3 P = WorldPos(p + 0.5, d);
    float3 Pr = WorldPos(p + int2(1, 0) + 0.5, LoadDepth(p + int2(1, 0)));
    float3 Pl = WorldPos(p - int2(1, 0) + 0.5, LoadDepth(p - int2(1, 0)));
    float3 Pd = WorldPos(p + int2(0, 1) + 0.5, LoadDepth(p + int2(0, 1)));
    float3 Pu = WorldPos(p - int2(0, 1) + 0.5, LoadDepth(p - int2(0, 1)));
    float3 dx = dot(Pr - P, Pr - P) < dot(P - Pl, P - Pl) ? Pr - P : P - Pl;
    float3 dy = dot(Pd - P, Pd - P) < dot(P - Pu, P - Pu) ? Pd - P : P - Pu;
    float3 N = cross(dy, dx);
    float nl = length(N);
    float3 toEye = eye.xyz - P;
    float dist = length(toEye);
    N = nl > 1e-8 ? N / nl : toEye / dist;
    N = dot(N, toEye) < 0.0 ? -N : N;

    float ang = Ign(float2(p)) * 6.2831853;
    float3 up = abs(N.y) < 0.99 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    float3 T = normalize(cross(up, N));
    float3 B = cross(N, T);
    float3 T2 = T * cos(ang) + B * sin(ang);
    float3 B2 = cross(N, T2);

    float radius = ao.y;
    float occ = 0.0;
    [unroll] for (int k = 0; k < 12; k++) {
        float f = (k + 0.5) / 12.0;
        float phi = k * 2.3999632;
        float3 dir = float3(sqrt(f) * cos(phi), sqrt(f) * sin(phi), sqrt(1.0 - f)) * lerp(0.15, 1.0, f * f);
        float4 S = float4(P + (T2 * dir.x + B2 * dir.y + N * dir.z) * radius, 1.0);
        float4 c = float4(dot(clipRow[0], S), dot(clipRow[1], S), dot(clipRow[2], S), dot(clipRow[3], S));
        if (c.w > 0.0) {
            float2 ndc = c.xy / c.w;
            float2 px = float2(viewport.x + (ndc.x * 0.5 + 0.5) * viewport.z,
                               viewport.y + (0.5 - ndc.y * 0.5) * viewport.w);
            float sceneDist = length(WorldPos(px, LoadDepth(int2(px))) - eye.xyz);
            float sampleDist = length(S.xyz - eye.xyz);
            float range = smoothstep(0.0, 1.0, radius / max(abs(dist - sceneDist), 0.001));
            occ += (sceneDist < sampleDist - radius * 0.04) ? range : 0.0;
        }
    }
    return float4(1.0 - occ / 12.0, dist, 0.0, 0.0);
}

float4 PSAoBlur(VSOut i) : SV_Target {
    float2 c = g_src.SampleLevel(g_point, i.uv, 0).rg;
    float sum = c.r;
    float wsum = 1.0;
    [unroll] for (int k = -4; k <= 4; k++) {
        if (k != 0) {
            float2 s = g_src.SampleLevel(g_point, i.uv + passTexel.zw * k, 0).rg;
            float w = exp(-k * k / 10.0) * saturate(1.0 - abs(s.g - c.g) / (c.g * 0.04 + 2.0));
            sum += s.r * w;
            wsum += w;
        }
    }
    return float4(sum / wsum, c.g, 0.0, 0.0);
}

// Bloom: bright areas with a soft threshold, then a chain of downsamples and tent-filtered upsamples
float4 PSPrefilter(VSOut i) : SV_Target {
    float2 t = passTexel.xy;
    float3 c = g_scene.SampleLevel(g_linear, i.uv + t * float2(-1.0, -1.0), 0).rgb +
               g_scene.SampleLevel(g_linear, i.uv + t * float2(1.0, -1.0), 0).rgb +
               g_scene.SampleLevel(g_linear, i.uv + t * float2(-1.0, 1.0), 0).rgb +
               g_scene.SampleLevel(g_linear, i.uv + t * float2(1.0, 1.0), 0).rgb;
    c *= 0.25;
    float br = max(c.r, max(c.g, c.b));
    float knee = bloom.y;
    float soft = clamp(br - bloom.x + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee + 1e-4);
    float w = max(soft, br - bloom.x) / max(br, 1e-4);
    return float4(c * w, 1.0);
}

float4 PSDown(VSOut i) : SV_Target {
    float2 t = passTexel.xy;
    float3 c = g_src.SampleLevel(g_linear, i.uv + t * float2(-1.0, -1.0), 0).rgb +
               g_src.SampleLevel(g_linear, i.uv + t * float2(1.0, -1.0), 0).rgb +
               g_src.SampleLevel(g_linear, i.uv + t * float2(-1.0, 1.0), 0).rgb +
               g_src.SampleLevel(g_linear, i.uv + t * float2(1.0, 1.0), 0).rgb;
    return float4(c * 0.25, 1.0);
}

float4 PSUp(VSOut i) : SV_Target {
    float2 t = passTexel.xy;
    float3 c = g_src.SampleLevel(g_linear, i.uv + t * float2(-1.0, -1.0), 0).rgb +
               g_src.SampleLevel(g_linear, i.uv + t * float2(0.0, -1.0), 0).rgb * 2.0 +
               g_src.SampleLevel(g_linear, i.uv + t * float2(1.0, -1.0), 0).rgb +
               g_src.SampleLevel(g_linear, i.uv + t * float2(-1.0, 0.0), 0).rgb * 2.0 +
               g_src.SampleLevel(g_linear, i.uv, 0).rgb * 4.0 +
               g_src.SampleLevel(g_linear, i.uv + t * float2(1.0, 0.0), 0).rgb * 2.0 +
               g_src.SampleLevel(g_linear, i.uv + t * float2(-1.0, 1.0), 0).rgb +
               g_src.SampleLevel(g_linear, i.uv + t * float2(0.0, 1.0), 0).rgb * 2.0 +
               g_src.SampleLevel(g_linear, i.uv + t * float2(1.0, 1.0), 0).rgb;
    return float4(c * (passParams.x / 16.0), 1.0);
}

)"
// (split: MSVC limits each string literal to 16 KB)
R"(
float3 Grade(float3 c, float2 uv) {
    float amount = grade.x;
    // Contrast on the mid-tones; the darks keep their detail instead of sinking into black, the lights theirs
    // instead of burning to white
    float3 s = c * c * (3.0 - 2.0 * c);
    c = lerp(c, max(s, c * 0.85), grade.z * amount * smoothstep(0.06, 0.4, c) * (1.0 - 0.7 * smoothstep(0.6, 0.95, c)));
    float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    float sat = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
    c = lerp(float3(l, l, l), c, 1.0 + grade.y * amount * (1.0 - sat));
    float3 tint = lerp(float3(0.96, 0.985, 1.04), float3(1.025, 1.0, 0.965), smoothstep(0.15, 0.85, l));
    c *= lerp(float3(1.0, 1.0, 1.0), tint, amount);
    float2 q = uv - 0.5;
    c *= saturate(1.0 - dot(q, q) * grade.w);
    return saturate(c);
}

float AoAt(float2 uv, float dist) {
    float2 size = misc.yz;
    float2 hp = uv * size - 0.5;
    int2 b = int2(floor(hp));
    float2 f = hp - b;
    float sum = 0.0;
    float wsum = 0.0;
    [unroll] for (int k = 0; k < 4; k++) {
        int2 o = int2(k & 1, k >> 1);
        int2 q = clamp(b + o, int2(0, 0), int2(size) - 1);
        float2 v = g_aux.Load(int3(q, 0)).rg;
        float wb = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y);
        float wd = 1.0 / (1e-3 + abs(v.g - dist) / (dist * 0.02 + 1.0));
        float w = wb * wd + 1e-5;
        sum += v.r * w;
        wsum += w;
    }
    return sum / wsum;
}

float3 SceneAt(int2 p) {
    return g_scene.Load(int3(clamp(p, int2(0, 0), int2(target.xy) - 1), 0)).rgb;
}

float3 NormalAt(int2 p, float3 P) {
    float3 Pr = WorldPos(p + int2(1, 0) + 0.5, LoadDepth(p + int2(1, 0)));
    float3 Pl = WorldPos(p - int2(1, 0) + 0.5, LoadDepth(p - int2(1, 0)));
    float3 Pd = WorldPos(p + int2(0, 1) + 0.5, LoadDepth(p + int2(0, 1)));
    float3 Pu = WorldPos(p - int2(0, 1) + 0.5, LoadDepth(p - int2(0, 1)));
    float3 dx = dot(Pr - P, Pr - P) < dot(P - Pl, P - Pl) ? Pr - P : P - Pl;
    float3 dy = dot(Pd - P, Pd - P) < dot(P - Pu, P - Pu) ? Pd - P : P - Pu;
    float3 N = cross(dy, dx);
    float nl = length(N);
    float3 toEye = eye.xyz - P;
    N = nl > 1e-8 ? N / nl : normalize(toEye);
    return dot(N, toEye) < 0.0 ? -N : N;
}

float2 PixelOf(float4 c) {
    float2 ndc = c.xy / c.w;
    return float2(viewport.x + (ndc.x * 0.5 + 0.5) * viewport.z, viewport.y + (0.5 - ndc.y * 0.5) * viewport.w);
}

// Screen-space reflections on polished and wet floors (half resolution): the reflected ray is marched through the
// depth buffer and the colour of what it meets is taken from the frame. Output: rgb colour, a weight.
float4 PSReflect(VSOut i) : SV_Target {
    int2 p = int2(i.uv * target.xy);
    float d = LoadDepth(p);
    if (d >= 0.99999) {
        return float4(0.0, 0.0, 0.0, 0.0);
    }
    float3 P = WorldPos(p + 0.5, d);
    float3 N = NormalAt(p, P);
    if (N.y < 0.85) {
        return float4(0.0, 0.0, 0.0, 0.0);
    }
    // Polished look on low-saturation surfaces (stone, marble, wood), not on carpets, grass or painted parts
    float3 base = g_scene.Load(int3(p, 0)).rgb;
    float mx = max(base.r, max(base.g, base.b));
    float sat = (mx - min(base.r, min(base.g, base.b))) / max(mx, 0.05);
    float shine = ssr.x * (1.0 - smoothstep(0.15, 0.4, sat));
    float wet = ssr.y * smoothstep(0.92, 0.99, N.y) * (1.0 - smoothstep(0.35, 0.6, sat));
    float amount = saturate(shine + wet * 0.7);
    if (amount < 0.01) {
        return float4(0.0, 0.0, 0.0, 0.0);
    }
    float3 V = normalize(P - eye.xyz);
    float3 R = reflect(V, N);
    float t = 6.0;
    float prev = 0.0;
    float3 col = float3(0.0, 0.0, 0.0);
    float hit = 0.0;
    [loop] for (int k = 0; k < 40; k++) {
        float4 c = float4(dot(clipRow[0], float4(P + R * t, 1.0)), dot(clipRow[1], float4(P + R * t, 1.0)),
                          dot(clipRow[2], float4(P + R * t, 1.0)), dot(clipRow[3], float4(P + R * t, 1.0)));
        if (c.w <= 1.0) {
            break;
        }
        float2 ndc = c.xy / c.w;
        if (abs(ndc.x) > 1.0 || abs(ndc.y) > 1.0) {
            break;
        }
        float2 px = PixelOf(c);
        float3 Q = WorldPos(px, LoadDepth(int2(px)));
        float sampleDist = length(P + R * t - eye.xyz);
        float sceneDist = length(Q - eye.xyz);
        if (sceneDist < sampleDist - 1.0 && sampleDist - sceneDist < t * 0.3 + 12.0) {
            // Refine between the last two steps
            float lo = prev;
            float hi = t;
            [unroll] for (int r = 0; r < 5; r++) {
                float mid = (lo + hi) * 0.5;
                float4 cm = float4(dot(clipRow[0], float4(P + R * mid, 1.0)), dot(clipRow[1], float4(P + R * mid, 1.0)),
                                   dot(clipRow[2], float4(P + R * mid, 1.0)), dot(clipRow[3], float4(P + R * mid, 1.0)));
                float2 pm = PixelOf(cm);
                float3 Qm = WorldPos(pm, LoadDepth(int2(pm)));
                if (length(Qm - eye.xyz) < length(P + R * mid - eye.xyz)) {
                    hi = mid;
                } else {
                    lo = mid;
                }
            }
            float4 ch = float4(dot(clipRow[0], float4(P + R * hi, 1.0)), dot(clipRow[1], float4(P + R * hi, 1.0)),
                               dot(clipRow[2], float4(P + R * hi, 1.0)), dot(clipRow[3], float4(P + R * hi, 1.0)));
            float2 ph = clamp(PixelOf(ch), float2(0.0, 0.0), target.xy - 1.0);
            col = g_scene.Load(int3(int2(ph), 0)).rgb;
            float2 nh = ch.xy / ch.w;
            hit = (1.0 - smoothstep(0.8, 1.0, max(abs(nh.x), abs(nh.y)))) * (1.0 - smoothstep(1200.0, 2400.0, hi));
            break;
        }
        prev = t;
        t *= 1.2;
    }
    float F = 0.04 + 0.96 * pow(1.0 - saturate(dot(-V, N)), 5.0);
    return float4(col, saturate(amount * (0.3 + 0.7 * F) * hit));
}

)"
// (split: MSVC limits each string literal to 16 KB)
R"(
// Light shafts (quarter resolution): the sky, and very bright openings indoors, smeared towards the light.
// x: the light that comes from there, y: how much it counts. Something held up to the camera (an item just found)
// shades too little air to leave a dark trail across the sky, so outdoors what is that near does not count.
float2 ShaftSource(float2 uv, float threshold, bool outdoors) {
    float3 c = g_scene.SampleLevel(g_linear, uv, 0).rgb;
    float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    int2 p = int2(uv * target.xy);
    float d = LoadDepth(p);
    float sky = d >= 0.99999 ? smoothstep(0.2, 0.6, l) : 0.0;
    float counts = 1.0;
    if (outdoors && d < 0.99999) {
        counts = smoothstep(120.0, 320.0, length(WorldPos(p + 0.5, d) - eye.xyz));
    }
    return float2(max(sky, smoothstep(threshold, threshold + 0.12, l)), counts);
}

float4 PSShafts(VSOut i) : SV_Target {
    const int kSteps = 48;
    float2 lightUv = shafts.yz;
    float visibility = shafts.w;
    float sourceThreshold = shaftColor.w;
    bool outdoors = shafts.y >= -5.0;
    if (!outdoors) {
        // Indoors: rays leave the bright openings (windows, doors), from the centre of what is bright on screen
        float4 e = g_aux.Load(int3(0, 0, 0));
        float4 o = g_aux.Load(int3(1, 0, 0));
        lightUv = e.ba;
        visibility = saturate(o.r * 8.0);
        sourceThreshold = o.g;
    }
    float2 stepUv = (lightUv - i.uv) * (0.85 / kSteps);
    float2 uv = i.uv + stepUv * Ign(i.pos.xy);
    float weight = 1.0;
    float sum = 0.0;
    float counted = 0.0;
    float total = 1e-4;
    [loop] for (int k = 0; k < kSteps; k++) {
        if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) {
            break;
        }
        float2 source = ShaftSource(uv, sourceThreshold, outdoors);
        sum += source.x * source.y * weight;
        counted += source.y * weight;
        total += weight;
        weight *= 0.96;
        uv += stepUv;
    }
    // The part of the way that did not count is taken as the rest of it
    sum *= total / max(counted, total * 0.3);
    return float4(sum * (1.0 / 18.0) * shafts.x * visibility, 0.0, 0.0, 1.0);
}

// Eye adaptation (1x1): log-average brightness of the 3D view, eased towards the exposure that brings it to the key
// 2x1 output. Pixel 0: exposure, average brightness, centre of the bright openings (uv).
// Pixel 1: share of the view taken by bright openings, brightness above which a pixel counts as an opening.
float4 PSExposure(VSOut i) : SV_Target {
    float sum = 0.0;
    float wsum = 0.0;
    [loop] for (int y = 0; y < 16; y++) {
        [loop] for (int x = 0; x < 16; x++) {
            float2 cell = (float2(x, y) + 0.5) / 16.0;
            float2 uv = (viewport.xy + cell * viewport.zw) * target.zw;
            float l = dot(g_src.SampleLevel(g_linear, uv, 0).rgb, float3(0.2126, 0.7152, 0.0722));
            float2 q = cell - 0.5;
            float w = (l > 0.004 ? 1.0 : 0.0) * (1.0 - dot(q, q) * 1.5);
            sum += log(max(l, 0.004)) * w;
            wsum += w;
        }
    }
    float avg = wsum > 0.0 ? exp(sum / wsum) : 0.3;
    // Openings are much brighter than the room around them (a white wall is not a window)
    float threshold = min(max(shaftColor.w, avg * 2.2), 0.95);
    float bright = 0.0;
    float2 centre = float2(0.0, 0.0);
    [loop] for (int y2 = 0; y2 < 16; y2++) {
        [loop] for (int x2 = 0; x2 < 16; x2++) {
            float2 cell = (float2(x2, y2) + 0.5) / 16.0;
            float2 uv = (viewport.xy + cell * viewport.zw) * target.zw;
            float l = dot(g_src.SampleLevel(g_linear, uv, 0).rgb, float3(0.2126, 0.7152, 0.0722));
            float b = smoothstep(threshold, threshold + 0.15, l);
            bright += b;
            centre += uv * b;
        }
    }
    if (i.pos.x >= 1.0) {
        return float4(bright / 256.0, threshold, 0.0, 1.0);
    }
    // Views full of light (pale sand, white walls) close the eye further, so what is bright keeps its detail
    float lowest = lerp(exposure.y, 0.7, smoothstep(0.42, 0.68, avg));
    float wanted = exposure.x > 0.0 ? clamp(exposure.x / max(avg, 0.004), lowest, exposure.z) : 1.0;
    float prev = g_aux.Load(int3(0, 0, 0)).r;
    prev = prev > 0.0 ? prev : wanted;
    float2 c2 = bright > 0.0 ? centre / bright : float2(0.5, 0.5);
    return float4(lerp(prev, wanted, exposure.w > 0.0 ? exposure.w : 1.0), avg, c2);
}

// Distance the depth of field focuses on: given, or what lies at the centre of the shot (harmonic mean of a few
// samples, so a character in front of a far background wins)
float FocusDistance() {
    if (dof.y > 0.0) {
        return dof.y;
    }
    float inv = 0.0;
    [unroll] for (int y = -1; y <= 1; y++) {
        [unroll] for (int x = -1; x <= 1; x++) {
            float2 px = viewport.xy + viewport.zw * (0.5 + float2(x * 0.1, y * 0.12));
            float d = LoadDepth(int2(px));
            float dist = d >= 0.99999 ? 1e5 : length(WorldPos(px + 0.5, d) - eye.xyz);
            inv += 1.0 / max(dist, 10.0);
        }
    }
    return 9.0 / inv;
}

float4 PSComposite(VSOut i) : SV_Target {
    int2 p = int2(i.pos.xy);
    float3 c = SceneAt(p);
    // Pre-rendered rooms: beside the 4:3 picture, a blurred and darker extension of it instead of black bars
    bool bar = prerender.z > prerender.x && (i.uv.x < prerender.x || i.uv.x > prerender.z);
    if (bar) {
        float2 suv = float2(lerp(prerender.x, prerender.z, i.uv.x), lerp(prerender.y, prerender.w, i.uv.y));
        float2 t = target.zw * 24.0;
        float3 fill = g_blur.SampleLevel(g_linear, suv + float2(-t.x, -t.y), 0).rgb +
                      g_blur.SampleLevel(g_linear, suv + float2(t.x, -t.y), 0).rgb +
                      g_blur.SampleLevel(g_linear, suv + float2(-t.x, t.y), 0).rgb +
                      g_blur.SampleLevel(g_linear, suv + float2(t.x, t.y), 0).rgb;
        float edge = i.uv.x < prerender.x ? prerender.x - i.uv.x : i.uv.x - prerender.z;
        c = fill * 0.25 * 0.62 * lerp(0.7, 1.0, smoothstep(0.0, 0.05, edge));
    }
    if (!bar && misc.x > 0.0) {
        // Contrast-adaptive sharpening
        float3 n = SceneAt(p + int2(0, -1));
        float3 s = SceneAt(p + int2(0, 1));
        float3 e = SceneAt(p + int2(1, 0));
        float3 w = SceneAt(p + int2(-1, 0));
        float3 mn = min(c, min(min(n, s), min(e, w)));
        float3 mx = max(c, max(max(n, s), max(e, w)));
        float3 amp = sqrt(saturate(min(mn, 1.0 - mx) / max(mx, 1e-4)));
        float3 wgt = -amp * lerp(0.125, 0.2, misc.x);
        c = saturate((c + (n + s + e + w) * wgt) / (1.0 + 4.0 * wgt));
    }
    float d = LoadDepth(p);
    if (!bar && d < 0.99999 && ao.x > 0.0) {
        float dist = length(WorldPos(p + 0.5, d) - eye.xyz);
        float fade = 1.0 - smoothstep(ao.z, ao.w, dist);
        c *= lerp(1.0, AoAt(i.uv, dist), ao.x * fade);
    }
    if (!bar && (ssr.x > 0.0 || ssr.y > 0.0)) {
        float4 r = g_refl.SampleLevel(g_linear, i.uv, 0);
        c = lerp(c, r.rgb, r.a);
    }
    if (!bar && dof.x > 0.0) {
        // Cinematic depth of field: the subject stays sharp, the background melts away and what passes very close to
        // the lens softens. Close shots get the full effect; wide shots of a landscape keep it in view, only the far
        // distance softens a little.
        float focus = FocusDistance();
        float strength = dof.x * lerp(1.0, 0.3, smoothstep(250.0, 1500.0, focus));
        float dist = d >= 0.99999 ? 1e6 : length(WorldPos(p + 0.5, d) - eye.xyz);
        float behind = saturate((dist - focus * 1.3) / max(focus * 2.0, 400.0));
        float before = saturate((focus * 0.4 - dist) / max(focus * 0.3, 1.0));
        float coc = saturate(max(behind, before * 0.5)) * strength;
        if (coc > 0.01) {
            float3 nearBlur = g_dofNear.SampleLevel(g_linear, i.uv, 0).rgb;
            float3 farBlur = g_dofFar.SampleLevel(g_linear, i.uv, 0).rgb;
            float3 blurred = lerp(nearBlur, farBlur, saturate(coc * 1.6 - 0.6));
            c = lerp(c, blurred, smoothstep(0.0, 1.0, coc));
        }
    }
    if (bloom.z > 0.0) {
        // The brighter a surface already is the less it gains: pale ground and walls keep their texture
        c += g_src.SampleLevel(g_linear, i.uv, 0).rgb * bloom.z * saturate(1.0 - c);
    }
    if (shafts.x > 0.0) {
        // Every texel starts its march at another point: the average of 4 x 4 of them hides the grain
        float sw, sh;
        g_shafts.GetDimensions(sw, sh);
        float2 st = 1.0 / float2(sw, sh);
        float s = 0.25 * (g_shafts.SampleLevel(g_linear, i.uv - st, 0).r + g_shafts.SampleLevel(g_linear, i.uv + st, 0).r +
                          g_shafts.SampleLevel(g_linear, i.uv + float2(st.x, -st.y), 0).r +
                          g_shafts.SampleLevel(g_linear, i.uv + float2(-st.x, st.y), 0).r);
        // Between the eye and what is near there is little air to light up: characters keep their colours
        if (d < 0.99999) {
            s *= lerp(0.35, 1.0, smoothstep(100.0, 900.0, length(WorldPos(p + 0.5, d) - eye.xyz)));
        }
        c += shaftColor.rgb * s * (1.0 - 0.5 * saturate(dot(c, float3(0.333, 0.333, 0.333))));
    }
    if (exposure.x > 0.0) {
        // Exposure that keeps white white: dark rooms and nights open up, highlights do not clip
        float e = g_exposure.Load(int3(0, 0, 0)).r;
        e = e > 0.0 ? e : 1.0;
        c = c * e / (1.0 + c * (e - 1.0));
    }
    c = Grade(c, i.uv);
    c += (Ign(i.pos.xy) - 0.5) / 255.0;
    return float4(c, 1.0);
}
)";

bool Invert4x4(const float m[16], float out[16]) {
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
             m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
             m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
             m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
              m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
             m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
             m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
             m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
              m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] +
             m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
             m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
              m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
              m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] -
             m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] +
             m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] -
              m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] +
              m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

    const float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (std::fabs(det) < 1e-20f) {
        return false;
    }
    for (int i = 0; i < 16; i++) {
        out[i] = inv[i] / det;
    }
    return true;
}

void Normalize3(float v[3]) {
    const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-6f) {
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    }
}

void Cross3(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

float Dot3(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void SetRow(float row[4], const float axis[3], float scale, float offset) {
    row[0] = axis[0] * scale;
    row[1] = axis[1] * scale;
    row[2] = axis[2] * scale;
    row[3] = offset;
}

// World -> clip rows of the game's 3D view (as the interpreter produced them for DirectX: widescreen scale on x,
// depth in 0..1), their inverse, and the viewport (x, top, width, height) in render target pixels.
bool BuildViewRows(const ModernViewInfo& view, uint32_t targetHeight, float clip[16], float inv[16], float vp[4]) {
    for (int i = 0; i < 4; i++) {
        clip[0 * 4 + i] = view.viewProj[i][0] * view.aspectScale;
        clip[1 * 4 + i] = view.viewProj[i][1];
        clip[2 * 4 + i] = (view.viewProj[i][2] + view.viewProj[i][3]) * 0.5f;
        clip[3 * 4 + i] = view.viewProj[i][3];
    }
    vp[0] = (float)view.viewport[0];
    vp[1] = (float)((int)targetHeight - view.viewport[1] - view.viewport[3]);
    vp[2] = (float)std::max(view.viewport[2], 1);
    vp[3] = (float)std::max(view.viewport[3], 1);
    return Invert4x4(clip, inv);
}

float Smoothstep(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

void Lerp3(const float a[3], const float b[3], float t, float out[3]) {
    for (int i = 0; i < 3; i++) {
        out[i] = a[i] + (b[i] - a[i]) * t;
    }
}

// Matches cbuffer SkyCB in kSkyShader
struct ModernSkyCB {
    float right[4];    // camera right * tan(horizontal half fov)
    float up[4];       // camera up * tan(vertical half fov)
    float forward[4];  // w: time
    float sun[4];      // towards the sun, w: daylight
    float horizon[4];  // w: overcast
    float zenith[4];
    float sunColor[4];
    float clouds[4];   // x: coverage, y/z: drift, w: night sky brightness
};

// Matches cbuffer GrassCB in kGrassShader
struct ModernGrassCB {
    float clipRow[4][4];
    float invRow[4][4];
    float viewport[4];
    float target[4];
    float mapRect[4]; // min x, min z, 1 / size, top height
    float grid[4];    // first cell x, first cell z, cell size, cells per row
    float params[4];  // blades per cell, height, radius, time
    float wind[4];
    float player[4];
    float eye[4];
    float centre[4];  // x, z, map texels
    float fallback[4]; // w: 1 in rooms
    float tint[4];     // colour of the scene light (to tell grass from dirt by the ground's colour)
    float visible[4];  // part of the target the world is drawn in: left, top, right, bottom
};

constexpr uint32_t kGrassMapSize = 512;

// Animation clock of the renderer: advances every rendered frame (also between game frames with frame
// interpolation), so waves, grass and clouds move smoothly
float AnimationTime() {
    static const auto start = std::chrono::steady_clock::now();
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
    return (float)std::fmod(elapsed.count(), 3600.0);
}

struct SkyColors {
    float zenith[3];
    float horizon[3];
    float sun[3];
    float day;
    float overcast;
};

// Sky colours through the day; the horizon is the scene's fog colour so fogged terrain meets the sky
SkyColors ComputeSkyColors(const ModernSceneParams& params) {
    SkyColors sky;
    const float sunY = params.sunPos[1];
    sky.day = Smoothstep(-0.12f, 0.2f, sunY);
    sky.overcast = std::clamp(params.sky[2], 0.0f, 1.0f);
    const float dayZenith[3] = { 0.24f, 0.45f, 0.80f };
    const float duskZenith[3] = { 0.13f, 0.15f, 0.34f };
    const float nightZenith[3] = { 0.006f, 0.010f, 0.032f };
    const float greyZenith[3] = { 0.42f, 0.45f, 0.5f };
    float dayPart[3];
    Lerp3(duskZenith, dayZenith, Smoothstep(0.0f, 0.5f, sunY), dayPart);
    Lerp3(nightZenith, dayPart, sky.day, sky.zenith);
    const float g = 0.15f + 0.85f * sky.day;
    const float grey[3] = { greyZenith[0] * g, greyZenith[1] * g, greyZenith[2] * g };
    Lerp3(sky.zenith, grey, sky.overcast * 0.8f, sky.zenith);
    const float fog[3] = { params.fogColor[0], params.fogColor[1], params.fogColor[2] };
    Lerp3(fog, sky.zenith, 0.12f, sky.horizon);
    const float warm[3] = { 1.0f, 0.5f, 0.24f };
    const float white[3] = { 1.0f, 0.95f, 0.86f };
    Lerp3(warm, white, Smoothstep(0.0f, 0.45f, sunY), sky.sun);
    return sky;
}

const char* kSkyShader = R"(
cbuffer SkyCB : register(b0) {
    float4 camRight;
    float4 camUp;
    float4 camForward;
    float4 sunDir;
    float4 horizon;
    float4 zenith;
    float4 sunColor;
    float4 clouds;
};

struct VSOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

float Hash2(float2 p) {
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
}

float Noise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0 - 2.0 * f);
    float a = Hash2(i);
    float b = Hash2(i + float2(1.0, 0.0));
    float c = Hash2(i + float2(0.0, 1.0));
    float d = Hash2(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float Fbm(float2 p) {
    float v = 0.0;
    float a = 0.5;
    [unroll] for (int i = 0; i < 6; i++) {
        v += Noise(p) * a;
        p = p * 2.03 + float2(17.1, 9.3);
        a *= 0.5;
    }
    return v;
}

uint3 Random3(uint3 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return v;
}

// At most one star per cell of a grid on the faces of a cube around the camera: they stay round and evenly spread from
// the horizon to the zenith. pixel: size of a pixel on the unit sphere
float3 Stars(float3 dir, float pixel, float time) {
    float3 a = abs(dir);
    uint face = a.y >= max(a.x, a.z) ? 0u : (a.x >= a.z ? 2u : 4u);
    float3 d = face == 0u ? dir.xzy : (face == 2u ? dir.yzx : dir.xyz);
    float2 cell = floor(d.xy / abs(d.z) * 48.0);
    float3 r = float3(Random3(uint3(uint2(int2(cell) + 64), face + (d.z < 0.0 ? 1u : 0u))) >> 8u) / 16777216.0;
    if (r.z > 0.4) {
        return float3(0.0, 0.0, 0.0);
    }
    float3 star = normalize(float3((cell + 0.1 + 0.8 * r.xy) / 48.0, d.z < 0.0 ? -1.0 : 1.0));
    float bright = pow(1.0 - r.z / 0.4, 5.0); // many faint stars, few bright ones
    float size = max(0.0011 + 0.0012 * bright, pixel);
    float light = (0.16 + 0.95 * bright) * (0.85 + 0.15 * sin(time * 2.0 + r.x * 60.0));
    float3 tint = lerp(float3(1.0, 0.88, 0.76), float3(0.78, 0.87, 1.0), frac(r.y * 37.0));
    return tint * light * smoothstep(1.0, 0.25, length(d - star) / size);
}

float4 PSSky(VSOut i) : SV_Target {
    float2 ndc = float2(i.uv.x * 2.0 - 1.0, 1.0 - i.uv.y * 2.0);
    float3 dir = normalize(camForward.xyz + camRight.xyz * ndc.x + camUp.xyz * ndc.y);
    float pixel = length(ddy(dir));
    float h = dir.y;
    float day = sunDir.w;
    float overcast = horizon.w;

    // Sky gradient from the scene's fog colour at the horizon (so distant terrain blends in) to the zenith
    float3 col = lerp(horizon.rgb, zenith.rgb, pow(saturate(h), 0.5));
    col = h < 0.0 ? horizon.rgb * (1.0 + h * 0.4) : col;
    // The night sky is clearest low down: far hills and buildings stand out dark against it
    float night = 1.0 - day;
    col += float3(0.012, 0.045, 0.13) * night * night * exp(-5.0 * saturate(h)) * (1.0 - overcast * 0.7);

    // Sun glow (stronger near the horizon at dawn and dusk) and disc
    float cs = dot(dir, sunDir.xyz);
    float glow = pow(saturate(cs), 6.0) * 0.25 + pow(saturate(cs), 48.0) * 0.45 + pow(saturate(cs), 600.0) * 0.8;
    col += sunColor.rgb * glow * (1.0 - overcast * 0.7) * saturate(day * 1.5);
    float disc = smoothstep(0.99935, 0.99965, cs) * saturate(day * 3.0) * (1.0 - overcast);
    col = lerp(col, sunColor.rgb * 1.3 + 0.35, disc);

    // Moon and stars at night
    float cm = dot(dir, -sunDir.xyz);
    float moon = smoothstep(0.99955, 0.99975, cm) * night * (1.0 - overcast);
    float moonShade = 0.75 + 0.25 * Noise(dir.xz * 900.0);
    col = lerp(col, float3(0.86, 0.88, 0.93) * moonShade, moon);
    col += float3(0.5, 0.55, 0.7) * pow(saturate(cm), 200.0) * 0.25 * night;
    if (h > 0.0 && night > 0.05) {
        col += Stars(dir, pixel, camForward.w) * night * night * clouds.w * smoothstep(0.0, 0.3, h) * (1.0 - overcast) *
               (1.0 - moon);
    }

    // Clouds on a plane above the world, lit by the sun from the side
    if (h > 0.0) {
        float2 p = dir.xz / (h + 0.06) * 1.2 + clouds.yz;
        float n = Fbm(p);
        float cover = smoothstep(1.0 - clouds.x, 1.0 - clouds.x + 0.35, n);
        float detail = Fbm(p * 2.7 + 3.0);
        float lit = saturate(0.55 + (detail - 0.5) * 1.4 + dot(normalize(float3(dir.x, 0.0, dir.z) + 1e-4), sunDir.xyz) * 0.25);
        float3 shadowSide = lerp(horizon.rgb, zenith.rgb, 0.45) * lerp(0.75, 0.55, overcast);
        float3 sunSide = lerp(float3(1.0, 1.0, 1.0), sunColor.rgb, 0.35) * lerp(1.0, 0.75, overcast) * (0.25 + 0.75 * day);
        sunSide = lerp(float3(0.10, 0.13, 0.23), sunSide, saturate(day * 4.0)); // by the light of the moon
        float3 cloudCol = lerp(shadowSide, sunSide, lit);
        cloudCol += sunColor.rgb * pow(saturate(cs), 12.0) * 0.5 * day * (1.0 - cover * 0.5);
        col = lerp(col, cloudCol, cover * smoothstep(0.0, 0.12, h) * 0.95);
    }
    return float4(col, 1.0);
}
)";

const char* kGrassShader = R"(
cbuffer GrassCB : register(b0) {
    float4 clipRow[4];
    float4 invRow[4];
    float4 viewport;
    float4 target;
    float4 mapRect;
    float4 grid;
    float4 params;
    float4 wind;
    float4 player;
    float4 eye;
    float4 centre;
    float4 fallback;
    float4 tint;
    float4 visible;
};

cbuffer ModernCB : register(b3) {
    float4 m_sunDir;
    float4 m_sunColor;
    float4 m_skyColor;
    float4 m_groundColor;
    float4 m_eye;
    float4 m_lighting;
    float4 m_shadowRow[6];
    float4 m_shadowParams;
};

Texture2D<float2> g_map : register(t0);
Texture2D g_color : register(t1);
#if MODERN_MSAA
Texture2DMS<float> g_depth : register(t2);
#else
Texture2D<float> g_depth : register(t2);
#endif
Texture2D<float> g_shadowMap : register(t6);
SamplerComparisonState g_shadowSampler : register(s6);

// Samples compared with the plane of the ground, as in the world shader (default.shader.hlsl)
float2 ModernShadowSlope(float3 N, float4 rowU, float4 rowV, float4 rowZ) {
    float depthScale = length(rowZ.xyz);
    float facing = -dot(N, rowZ.xyz) / depthScale; // cosine between the surface and the light
    if (facing <= 0.0) {
        return float2(0.0, 0.0);
    }
    return depthScale / max(facing, 0.06) *
           float2(dot(N, rowU.xyz) / dot(rowU.xyz, rowU.xyz), dot(N, rowV.xyz) / dot(rowV.xyz, rowV.xyz));
}

float ModernPcf(float3 s, float2 texel, float2 slope) {
    float sum = 0.0;
    [unroll] for (int y = -1; y <= 1; y++) {
        [unroll] for (int x = -1; x <= 1; x++) {
            float2 d = float2(x, y) * texel;
            sum += g_shadowMap.SampleCmpLevelZero(g_shadowSampler, s.xy + d, s.z + dot(d, slope));
        }
    }
    return sum / 9.0;
}

float ModernShadow(float3 P) {
    if (m_shadowParams.x < 0.5) {
        return 1.0;
    }
    float2 texel = float2(m_shadowParams.y * 0.5, m_shadowParams.y);
    float4 p0 = float4(P + float3(0.0, m_shadowParams.z, 0.0), 1.0);
    float3 s0 = float3(dot(m_shadowRow[0], p0), dot(m_shadowRow[1], p0), dot(m_shadowRow[2], p0));
    float e0 = max(abs(s0.x * 4.0 - 1.0), abs(s0.y * 2.0 - 1.0));
    float4 p1 = float4(P + float3(0.0, m_shadowParams.w, 0.0), 1.0);
    float3 s1 = float3(dot(m_shadowRow[3], p1), dot(m_shadowRow[4], p1), dot(m_shadowRow[5], p1));
    float e1 = max(abs(s1.x * 4.0 - 3.0), abs(s1.y * 2.0 - 1.0));
    float farShadow = 1.0;
    if (e1 < 0.97 && s1.z < 1.0) {
        float2 slope1 = ModernShadowSlope(float3(0.0, 1.0, 0.0), m_shadowRow[3], m_shadowRow[4], m_shadowRow[5]);
        farShadow = lerp(ModernPcf(s1, texel, slope1), 1.0, smoothstep(0.8, 0.97, e1));
    }
    if (e0 < 0.95 && s0.z < 1.0) {
        float2 slope0 = ModernShadowSlope(float3(0.0, 1.0, 0.0), m_shadowRow[0], m_shadowRow[1], m_shadowRow[2]);
        return lerp(ModernPcf(s0, texel, slope0), farShadow, smoothstep(0.8, 0.95, e0));
    }
    return farShadow;
}

// Top-down map of the ground around the camera: height of the highest surface and whether it is grass
struct MapOut {
    float4 pos : SV_Position;
    float2 value : TEXCOORD0;
};

MapOut VSMap(float4 v : POSITION) {
    MapOut o;
    float u = (v.x - mapRect.x) * mapRect.z;
    float w = (v.z - mapRect.y) * mapRect.z;
    o.pos = float4(u * 2.0 - 1.0, 1.0 - w * 2.0, saturate((mapRect.w - v.y) / 16000.0), 1.0);
    o.value = float2(v.y, v.w);
    return o;
}

float2 PSMap(MapOut i) : SV_Target {
    return i.value;
}

uint Hash(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float Rand(inout uint s) {
    s = Hash(s + 0x9e3779b9u);
    return (s & 0xFFFFFFu) / 16777216.0;
}

float LoadDepth(int2 p) {
    p = clamp(p, int2(0, 0), int2(target.xy) - 1);
#if MODERN_MSAA
    return g_depth.Load(p, 0);
#else
    return g_depth.Load(int3(p, 0));
#endif
}

float4 ClipOf(float3 p) {
    float4 q = float4(p, 1.0);
    return float4(dot(clipRow[0], q), dot(clipRow[1], q), dot(clipRow[2], q), dot(clipRow[3], q));
}

float3 WorldPos(float2 px, float d) {
    float2 ndc = float2((px.x - viewport.x) / viewport.z * 2.0 - 1.0, 1.0 - (px.y - viewport.y) / viewport.w * 2.0);
    float4 c = float4(ndc, d, 1.0);
    float4 w = float4(dot(invRow[0], c), dot(invRow[1], c), dot(invRow[2], c), dot(invRow[3], c));
    return w.xyz / w.w;
}

// Height (x) and grass coverage (y) at a world position, bilinear over the map texels that have ground at about the
// level of the nearest one: a mix of the two levels of a ledge leaves blades hanging in front of its wall
float2 SampleMap(float2 xz) {
    int n = (int)centre.z;
    float2 t = (xz - mapRect.xy) * mapRect.z * centre.z - 0.5;
    int2 b = int2(floor(t));
    float2 f = t - b;
    float level = g_map.Load(int3(clamp(b + int2(f + 0.5), int2(0, 0), int2(n - 1, n - 1)), 0)).x;
    float jump = 2.5 / (mapRect.z * centre.z);
    float hs = 0.0;
    float ws = 0.0;
    float g = 0.0;
    [unroll] for (int k = 0; k < 4; k++) {
        int2 o = int2(k & 1, k >> 1);
        float2 v = g_map.Load(int3(clamp(b + o, int2(0, 0), int2(n - 1, n - 1)), 0));
        float w = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y);
        if (v.x > -50000.0 && abs(v.x - level) < jump) {
            hs += v.x * w;
            ws += w;
        }
        g += v.y * w;
    }
    return float2(ws > 0.0 ? hs / ws : -100000.0, g);
}

// Colour (rgb) and height (w) of the ground the frame shows at p, if it does: p can be off the screen, under the
// bars of a cutscene, hidden behind something or against the sky, and those pixels say nothing about the ground
bool GroundAt(float3 p, float slack, float slackY, out float4 ground) {
    ground = float4(0.0, 0.0, 0.0, 0.0);
    float4 c = ClipOf(p);
    if (c.w <= 1.0) {
        return false;
    }
    float2 ndc = c.xy / c.w;
    float2 px = float2(viewport.x + (ndc.x * 0.5 + 0.5) * viewport.z, viewport.y + (0.5 - ndc.y * 0.5) * viewport.w);
    if (px.x < visible.x || px.y < visible.y || px.x >= visible.z || px.y >= visible.w) {
        return false;
    }
    float d = LoadDepth(int2(px));
    if (d >= 0.99999) {
        return false;
    }
    float3 vis = WorldPos(px, d);
    if (abs(vis.y - p.y) > slackY || length(vis.xz - p.xz) > slack) {
        return false;
    }
    ground = float4(g_color.Load(int3(int2(px), 0)).rgb, vis.y);
    return true;
}

struct GrassOut {
    float4 pos : SV_Position;
    float3 color : COLOR0;
    float3 world : TEXCOORD0;
    float t : TEXCOORD1;
};

GrassOut Hidden() {
    GrassOut o = (GrassOut)0;
    o.pos = float4(2.0, 2.0, 2.0, 1.0);
    return o;
}

GrassOut VSGrass(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    uint perCell = max((uint)params.x, 1u);
    uint cell = iid / perCell;
    uint n = (uint)grid.w;
    int2 wc = int2(grid.xy) + int2(cell % n, cell / n);
    uint seed = Hash(uint(wc.x) * 73856093u ^ uint(wc.y) * 19349663u ^ (iid % perCell) * 83492791u);
    float2 xz = (float2(wc) + float2(Rand(seed), Rand(seed))) * grid.z;
    float radius = params.z;
    float dist = length(xz - eye.xz);
    float fromCentre = length(xz - centre.xy);
    if (fromCentre > radius || dist > radius * 1.3) {
        return Hidden();
    }
    // Blades shrink towards the edge of the area so it has no visible border, and right in front of the camera
    // (low cutscene cameras) so they never fill the view
    float edge = min(smoothstep(radius, radius * 0.65, fromCentre), smoothstep(radius * 1.3, radius * 0.8, dist));
    if (Rand(seed) > saturate(1.7 - 1.5 * dist / (radius * 1.3))) {
        return Hidden();
    }
    float2 m = SampleMap(xz);
    if (m.y < 0.6 || m.x < -50000.0) {
        return Hidden();
    }
    // Grass coverage around the blade: borders of grass areas taper instead of ending in a wall
    float cover = m.y;
    [unroll] for (int c = 0; c < 8; c++) {
        float ang = c * 0.785398 + 0.4;
        cover += SampleMap(xz + float2(cos(ang), sin(ang)) * (c < 4 ? 14.0 : 30.0)).y;
    }
    cover /= 9.0;
    edge *= smoothstep(0.2, 1.0, cover);
    float3 root = float3(xz.x, m.x, xz.y);
    float camDist = length(root - eye.xyz);
    edge *= smoothstep(30.0, 110.0, camDist);
    if (edge <= 0.0) {
        return Hidden();
    }

    // Colour and height of the visible ground under the blade, from the frame drawn so far: the blade matches
    // the terrain texture, its lighting, shadows and fog exactly
    float4 ground;
    bool known = GroundAt(root, 10.0 + camDist * 0.01, 10.0, ground);
    if (known) {
        root.y = ground.w;
    } else {
        // Root hidden or out of the picture: the nearest visible grass, first towards the camera, then away from it
        float2 toCam = normalize(eye.xz - root.xz + float2(0.001, 0.0));
        [loop] for (int k = 0; k < 7 && !known; k++) {
            float2 q = xz + toCam * (k < 3 ? 12.0 * (k + 1) : -20.0 * (1 << (k - 3)));
            float2 qm = SampleMap(q);
            if (qm.y > 0.5) {
                known = GroundAt(float3(q.x, qm.x, q.y), 14.0 + camDist * 0.02, 14.0, ground);
            }
        }
        // Ground drawn a little away from where its collision is ("known || GroundAt" would lose the colour just
        // found: here both sides are always evaluated)
        if (!known) {
            known = GroundAt(root, 60.0 + camDist * 0.05, 60.0, ground);
        }
    }
    if (!known && fallback.w > 0.5) {
        return Hidden();
    }
    float3 col = known ? ground.rgb : fallback.rgb;

    // Grass only where the drawn ground looks like grass, not on dirt paths and sand: the ground colour is
    // compared after removing the colour of the scene's light
    float3 albedo = col / max(tint.rgb, 0.05);
    float greenness = (albedo.g - albedo.r) / (albedo.g + albedo.r + 0.05);
    float grassLike = smoothstep(-0.07, 0.03, greenness);
    if (fallback.w > 0.5) {
        // Rooms: beds and rugs sound like grass underfoot, and so does the snow of the ice cavern (coloured only
        // once the blue of its light is removed: the colour has to be there in the picture too)
        float colourful = (max(albedo.r, albedo.g) - albedo.b) / max(max(albedo.r, albedo.g), 0.02);
        colourful = min(colourful, (max(col.r, col.g) - col.b) / max(max(col.r, col.g), 0.02));
        grassLike *= smoothstep(0.22, 0.38, colourful) * smoothstep(-0.06, 0.02, greenness);
    }
    // Taller and shorter patches
    float patch = 0.5 + 0.5 * sin(xz.x * 0.011 + sin(xz.y * 0.007) * 2.0) * sin(xz.y * 0.013 + 1.7);
    float height = params.y * lerp(0.55, 1.35, Rand(seed)) * edge * lerp(0.35, 1.0, grassLike) *
                   lerp(0.65, 1.25, patch);
    if (grassLike < Rand(seed) * 0.8) {
        return Hidden();
    }
    float angle = Rand(seed) * 6.2831853;
    float2 facing = float2(cos(angle), sin(angle));
    float leanAngle = Rand(seed) * 6.2831853;
    float2 bend = float2(cos(leanAngle), sin(leanAngle)) * 0.35 * Rand(seed);
    float time = params.w;
    float gust = 0.5 + 0.5 * sin(time * 1.3 + dot(xz, float2(0.011, 0.017)));
    bend += wind.xy * wind.z * (0.25 + 0.75 * gust) * (0.85 + 0.3 * sin(time * 4.0 + Rand(seed) * 6.2831853));
    float2 away = xz - player.xz;
    float pd = length(away);
    if (pd < player.w && abs(root.y - player.y) < 40.0) {
        bend += (away / max(pd, 0.01)) * (1.0 - pd / player.w) * 1.6;
    }
    float bendLen = length(bend);
    bend = bendLen > 1.5 ? bend * (1.5 / bendLen) : bend;
    float widthScale = lerp(0.75, 1.15, Rand(seed));
    float shade = lerp(0.82, 1.12, Rand(seed));

    uint seg = vid / 2;
    float t = vid >= 6 ? 1.0 : seg / 3.0;
    float side = (vid & 1) ? 0.5 : -0.5;
    float width = 1.25 * (1.0 - t) * widthScale;
    float rise = height * t * (1.0 - 0.35 * min(dot(bend, bend), 1.0));
    float3 p = root + float3(0.0, rise, 0.0) + float3(bend.x, 0.0, bend.y) * height * t * t;
    p += float3(-facing.y, 0.0, facing.x) * width * side;

    GrassOut o;
    o.pos = ClipOf(p);
    o.color = col * shade;
    o.world = p;
    o.t = t;
    return o;
}

float4 PSGrass(GrassOut i) : SV_Target {
    float shadow = lerp(1.0, ModernShadow(i.world), m_sunColor.a);
    float3 c = i.color * lerp(0.86, 1.1, i.t);
    // Lighter, slightly warmer tips, sky light from above and sun through the blades when backlit
    c = lerp(c, c * float3(1.12, 1.1, 0.88), i.t * 0.6);
    c += m_skyColor.rgb * 0.06 * i.t;
    float3 V = normalize(eye.xyz - i.world);
    float back = pow(saturate(dot(-V, m_sunDir.xyz)), 4.0);
    c += i.color * m_sunColor.rgb * (0.12 + 0.5 * back) * i.t * i.t * shadow;
    return float4(c, 1.0);
}
)";

// Matches cbuffer ViewCB in the world shaders (register b4)
struct ModernViewCB {
    float clipRow[4][4];
    float wind[4]; // x, z: wind direction; y: sway; w: time
};

// Matches cbuffer LeafCB in kLeafShader
struct ModernLeafCB {
    float clipRow[4][4];
    float invRow[4][4];
    float viewport[4];
    float target[4];
    float eye[4];    // w: time
    float wind[4];   // x, z: direction; y: sway
    float params[4]; // leaves per triangle, leaf half length, crown area per leaf, farthest leaf
    float tint[4];   // colour of the scene light
};

const char* kLeafShader = R"(
cbuffer LeafCB : register(b0) {
    float4 clipRow[4];
    float4 invRow[4];
    float4 viewport;
    float4 target;
    float4 eye;
    float4 wind;
    float4 params;
    float4 tint;
};

cbuffer ModernCB : register(b3) {
    float4 m_sunDir;
    float4 m_sunColor;
    float4 m_skyColor;
    float4 m_groundColor;
    float4 m_eye;
    float4 m_lighting;
    float4 m_shadowRow[6];
    float4 m_shadowParams;
};

Buffer<float4> g_tris : register(t0);
Texture2D g_color : register(t1);
#if MODERN_MSAA
Texture2DMS<float> g_depth : register(t2);
#else
Texture2D<float> g_depth : register(t2);
#endif
Texture2D<float> g_shadowMap : register(t6);
SamplerComparisonState g_shadowSampler : register(s6);

float ModernPcf(float3 s, float2 texel) {
    float sum = 0.0;
    [unroll] for (int y = -1; y <= 1; y++) {
        [unroll] for (int x = -1; x <= 1; x++) {
            sum += g_shadowMap.SampleCmpLevelZero(g_shadowSampler, s.xy + float2(x, y) * texel, s.z);
        }
    }
    return sum / 9.0;
}

float ModernShadow(float3 P) {
    if (m_shadowParams.x < 0.5) {
        return 1.0;
    }
    float2 texel = float2(m_shadowParams.y * 0.5, m_shadowParams.y);
    float4 p0 = float4(P, 1.0);
    float3 s0 = float3(dot(m_shadowRow[0], p0), dot(m_shadowRow[1], p0), dot(m_shadowRow[2], p0));
    float e0 = max(abs(s0.x * 4.0 - 1.0), abs(s0.y * 2.0 - 1.0));
    float3 s1 = float3(dot(m_shadowRow[3], p0), dot(m_shadowRow[4], p0), dot(m_shadowRow[5], p0));
    float e1 = max(abs(s1.x * 4.0 - 3.0), abs(s1.y * 2.0 - 1.0));
    float farShadow = 1.0;
    if (e1 < 0.97 && s1.z < 1.0) {
        farShadow = lerp(ModernPcf(s1, texel), 1.0, smoothstep(0.8, 0.97, e1));
    }
    if (e0 < 0.95 && s0.z < 1.0) {
        return lerp(ModernPcf(s0, texel), farShadow, smoothstep(0.8, 0.95, e0));
    }
    return farShadow;
}

uint Hash(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float Rand(inout uint s) {
    s = Hash(s + 0x9e3779b9u);
    return (s & 0xFFFFFFu) / 16777216.0;
}

float LoadDepth(int2 p) {
    p = clamp(p, int2(0, 0), int2(target.xy) - 1);
#if MODERN_MSAA
    return g_depth.Load(p, 0);
#else
    return g_depth.Load(int3(p, 0));
#endif
}

float4 ClipOf(float3 p) {
    float4 q = float4(p, 1.0);
    return float4(dot(clipRow[0], q), dot(clipRow[1], q), dot(clipRow[2], q), dot(clipRow[3], q));
}

float3 WorldPos(float2 px, float d) {
    float2 ndc = float2((px.x - viewport.x) / viewport.z * 2.0 - 1.0, 1.0 - (px.y - viewport.y) / viewport.w * 2.0);
    float4 c = float4(ndc, d, 1.0);
    float4 w = float4(dot(invRow[0], c), dot(invRow[1], c), dot(invRow[2], c), dot(invRow[3], c));
    return w.xyz / w.w;
}

// Same sway as the crown's vertices in the world shaders
float3 Sway(float3 p) {
    float t = eye.w;
    float phase = dot(p.xz, float2(0.021, 0.017)) + p.y * 0.013;
    float s = sin(t * 1.7 + phase) * 0.6 + sin(t * 3.1 + phase * 2.3) * 0.25 + sin(t * 7.0 + phase * 5.0) * 0.15;
    return float3(wind.x, sin(t * 2.3 + phase * 1.7) * 0.3, wind.z) * s * wind.y;
}

struct LeafOut {
    float4 pos : SV_Position;
    float3 color : COLOR0;
    float2 uv : TEXCOORD0;
    float3 world : TEXCOORD1;
};

LeafOut Hidden() {
    LeafOut o = (LeafOut)0;
    o.pos = float4(2.0, 2.0, 2.0, 1.0);
    return o;
}

// Colour of the crown where it is visible at p, if it is (the frame drawn so far)
bool CrownColour(float3 p, out float3 col) {
    col = float3(0.0, 0.0, 0.0);
    float4 c = ClipOf(p);
    if (c.w <= 1.0) {
        return false;
    }
    float2 ndc = c.xy / c.w;
    float2 px = float2(viewport.x + (ndc.x * 0.5 + 0.5) * viewport.z, viewport.y + (0.5 - ndc.y * 0.5) * viewport.w);
    if (px.x < 0.0 || px.y < 0.0 || px.x >= target.x || px.y >= target.y) {
        return false;
    }
    float d = LoadDepth(int2(px));
    if (d >= 0.99999) {
        return false;
    }
    float3 vis = WorldPos(px, d);
    if (length(vis - p) > 30.0) {
        return false;
    }
    col = g_color.Load(int3(int2(px), 0)).rgb;
    return true;
}

LeafOut VSLeaf(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    uint per = max((uint)params.x, 1u);
    uint tri = iid / per;
    uint k = iid % per;
    float3 a = g_tris.Load(tri * 3).xyz;
    float3 b = g_tris.Load(tri * 3 + 1).xyz;
    float3 c = g_tris.Load(tri * 3 + 2).xyz;
    float3 n = cross(b - a, c - a);
    float area = length(n) * 0.5;
    if (area < 0.5 || (k + 0.5) > area / params.z) {
        return Hidden();
    }
    n = normalize(n);
    // Seeded by the triangle's own position so a leaf stays in place from frame to frame
    uint3 q = uint3(int3(round(a * 2.0)));
    uint seed = Hash(q.x * 73856093u ^ q.y * 19349663u ^ q.z * 83492791u ^ k * 2654435761u);
    float r1 = Rand(seed);
    float r2 = Rand(seed);
    if (r1 + r2 > 1.0) {
        r1 = 1.0 - r1;
        r2 = 1.0 - r2;
    }
    float3 P = a + (b - a) * r1 + (c - a) * r2 + n * (Rand(seed) - 0.5) * 4.0;
    float dist = length(P - eye.xyz);
    if (dist > params.w || dist < 25.0) {
        return Hidden();
    }
    // Colour of the crown where the leaf is, else in the middle of its triangle (with "&&" both calls always run and
    // the colour of the second one stays)
    float3 col;
    if (!CrownColour(P, col)) {
        if (!CrownColour((a + b + c) / 3.0, col)) {
            return Hidden();
        }
    }
    // Only green crowns grow leaves: the colour of the light is removed first, the greenish light of the night
    // makes grey rock look green
    float3 albedo = col / max(tint.rgb, 0.05);
    if (!(albedo.g > albedo.r * 1.07 && albedo.g >= albedo.b * 0.9 && col.g > 0.04)) {
        return Hidden();
    }
    P += Sway(P);

    float size = params.y * lerp(0.6, 1.35, Rand(seed)) * smoothstep(params.w, params.w * 0.75, dist);
    float3 d1 = normalize(float3(Rand(seed) - 0.5, Rand(seed) - 0.5, Rand(seed) - 0.5) + n * 0.3);
    float3 d2 = normalize(cross(d1, normalize(float3(Rand(seed) - 0.5, Rand(seed) - 0.5, Rand(seed) - 0.5) + 0.01)));
    float2 corner = float2((vid & 1) ? 1.0 : -1.0, (vid & 2) ? 1.0 : -1.0);
    float3 pos = P + d1 * corner.x * size + d2 * corner.y * size * 0.55;

    LeafOut o;
    o.pos = ClipOf(pos);
    o.color = col * lerp(0.78, 1.12, Rand(seed));
    o.uv = corner;
    o.world = pos;
    return o;
}

float4 PSLeaf(LeafOut i) : SV_Target {
    // Leaf silhouette: pointed at both ends, with a lighter middle vein
    float w = (1.0 - i.uv.x * i.uv.x) * 0.95;
    if (abs(i.uv.y) > w) {
        discard;
    }
    float vein = 1.0 + 0.12 * (1.0 - smoothstep(0.0, 0.12, abs(i.uv.y)));
    float shadow = lerp(1.0, ModernShadow(i.world), m_sunColor.a);
    float3 V = normalize(eye.xyz - i.world);
    float back = pow(saturate(dot(-V, m_sunDir.xyz)), 3.0);
    float3 c = i.color * vein * (0.88 + 0.12 * i.uv.x);
    c += i.color * m_sunColor.rgb * back * 0.6 * shadow;
    return float4(c, 1.0);
}
)";

// Matches cbuffer DustCB in kDustShader
struct ModernDustCB {
    float clipRow[4][4];
    float eye[4];    // xyz: camera; w: time
    float right[4];  // xyz: camera right; w: speck size
    float up[4];     // xyz: camera up; w: size of the volume around the camera
    float params[4]; // brightness, nearest, farthest, unused
    float light[4];  // rgb: key light colour; w: share of the light also in shadow
};

// Floating dust indoors: specks drifting in a volume that wraps around the camera, bright where the room's main
// light reaches them (shadow map), so they show up in the light coming through windows and doors
const char* kDustShader = R"(
cbuffer DustCB : register(b0) {
    float4 clipRow[4];
    float4 eye;
    float4 right;
    float4 up;
    float4 params;
    float4 light;
};

cbuffer ModernCB : register(b3) {
    float4 m_sunDir;
    float4 m_sunColor;
    float4 m_skyColor;
    float4 m_groundColor;
    float4 m_eye;
    float4 m_lighting;
    float4 m_shadowRow[6];
    float4 m_shadowParams;
};

Texture2D<float> g_shadowMap : register(t6);
SamplerComparisonState g_shadowSampler : register(s6);

float ModernShadow(float3 P) {
    if (m_shadowParams.x < 0.5) {
        return 1.0;
    }
    float4 p0 = float4(P, 1.0);
    float3 s0 = float3(dot(m_shadowRow[0], p0), dot(m_shadowRow[1], p0), dot(m_shadowRow[2], p0));
    float e0 = max(abs(s0.x * 4.0 - 1.0), abs(s0.y * 2.0 - 1.0));
    if (e0 < 0.95 && s0.z < 1.0) {
        return g_shadowMap.SampleCmpLevelZero(g_shadowSampler, s0.xy, s0.z);
    }
    float3 s1 = float3(dot(m_shadowRow[3], p0), dot(m_shadowRow[4], p0), dot(m_shadowRow[5], p0));
    float e1 = max(abs(s1.x * 4.0 - 3.0), abs(s1.y * 2.0 - 1.0));
    if (e1 < 0.97 && s1.z < 1.0) {
        return g_shadowMap.SampleCmpLevelZero(g_shadowSampler, s1.xy, s1.z);
    }
    return 1.0;
}

uint Hash(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float Rand(inout uint s) {
    s = Hash(s + 0x9e3779b9u);
    return (s & 0xFFFFFFu) / 16777216.0;
}

struct DustOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float3 world : TEXCOORD1;
    float3 color : COLOR0;
};

DustOut VSDust(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    DustOut o;
    uint seed = Hash(iid * 9781u + 17u);
    float3 r = float3(Rand(seed), Rand(seed), Rand(seed));
    float box = up.w;
    float t = eye.w;
    float3 drift = float3(sin(t * 0.21 + r.x * 6.283) * 7.0 + t * 0.6, -t * (1.2 + r.y * 1.6),
                          cos(t * 0.17 + r.z * 6.283) * 7.0);
    float3 local = frac(r + (drift - eye.xyz) / box) - 0.5;
    float3 center = eye.xyz + local * box;
    float2 corner = float2(vid & 1, vid >> 1) * 2.0 - 1.0;
    float size = right.w * (0.55 + 0.9 * Rand(seed));
    float3 p = center + (right.xyz * corner.x + up.xyz * corner.y) * size;
    float4 q = float4(p, 1.0);
    o.pos = float4(dot(clipRow[0], q), dot(clipRow[1], q), dot(clipRow[2], q), dot(clipRow[3], q));
    o.uv = corner;
    float dist = length(center - eye.xyz);
    float fade = smoothstep(params.y, params.y * 2.0, dist) * (1.0 - smoothstep(params.z * 0.6, params.z, dist));
    float twinkle = 0.65 + 0.35 * sin(t * (1.5 + r.x * 2.0) + r.z * 40.0);
    o.world = center;
    o.color = light.rgb * params.x * fade * twinkle;
    return o;
}

float4 PSDust(DustOut i) : SV_Target {
    float r2 = dot(i.uv, i.uv);
    float a = exp(-r2 * 4.5) * saturate(1.0 - r2);
    float lit = light.w + (1.0 - light.w) * ModernShadow(i.world);
    return float4(i.color * a * lit, 0.0);
}
)";

} // namespace

FilteringMode GfxRenderingAPIDX11::EffectiveFilterMode() const {
    return mModernTextureQuality > 0 ? FILTER_LINEAR : mCurrentFilterMode;
}

bool GfxRenderingAPIDX11::ModernSetTextureQuality(int quality) {
    quality = std::clamp(quality, 0, 1);
    if (quality == mModernTextureQuality) {
        return false;
    }
    mModernTextureQuality = quality;
    return true;
}

namespace {

// Shaders already compiled, kept in a file next to the settings: compiling one takes a good part of a second, and the
// game would stop at every new kind of surface each time it is played. Records one after the other:
// { u32 magic; u32 bytes; u64 key; } and the compiled shader. The key is that of the source, so an old file does no harm.
class ShaderCache {
  public:
    const std::vector<uint8_t>* Find(uint64_t key) {
        Open();
        const auto it = mShaders.find(key);
        return it != mShaders.end() ? &it->second : nullptr;
    }

    void Add(uint64_t key, const void* data, size_t size) {
        const uint8_t* bytes = (const uint8_t*)data;
        mShaders[key].assign(bytes, bytes + size);
        if (std::ofstream file(mPath, std::ios::binary | std::ios::app); file) {
            const Record record = { MAGIC, (uint32_t)size, key };
            file.write((const char*)&record, sizeof(record));
            file.write((const char*)bytes, size);
        }
    }

  private:
    static constexpr uint32_t MAGIC = 0x31444853; // SHD1
    static constexpr size_t TOO_BIG = 64 * 1024 * 1024;
    struct Record {
        uint32_t magic;
        uint32_t bytes;
        uint64_t key;
    };

    void Open() {
        if (!mPath.empty()) {
            return;
        }
        mPath = Ship::Context::GetPathRelativeToAppDirectory("oot-modern-shaders.bin");
        std::error_code error;
        const auto size = std::filesystem::file_size(mPath, error);
        if (error) {
            return;
        }
        std::vector<uint8_t> all;
        if (size <= TOO_BIG) {
            all.resize((size_t)size);
            std::ifstream file(mPath, std::ios::binary);
            file.read((char*)all.data(), all.size());
            all.resize((size_t)file.gcount());
        }
        size_t at = 0;
        while (at + sizeof(Record) <= all.size()) {
            Record record;
            memcpy(&record, &all[at], sizeof(record));
            const size_t start = at + sizeof(record);
            uint32_t inside = 0; // a compiled shader tells its own length
            if (record.magic != MAGIC || record.bytes < 32 || record.bytes > all.size() - start ||
                memcmp(&all[start], "DXBC", 4) != 0 ||
                (memcpy(&inside, &all[start + 24], sizeof(inside)), inside != record.bytes)) {
                break;
            }
            mShaders[record.key].assign(all.begin() + start, all.begin() + start + record.bytes);
            at = start + record.bytes;
        }
        if (at != size) { // the game was closed while writing, or too many versions: what follows could not be read
            std::filesystem::resize_file(mPath, at, error);
        }
        SPDLOG_INFO("Modern renderer: {} shaders already compiled", mShaders.size());
    }

    std::string mPath;
    std::unordered_map<uint64_t, std::vector<uint8_t>> mShaders;
};

ShaderCache sShaderCache;

} // namespace

HRESULT GfxRenderingAPIDX11::CompileShader(const char* source, size_t length, const D3D_SHADER_MACRO* macros,
                                           const char* entry, const char* target, UINT flags, ID3DBlob** out,
                                           ID3DBlob** errors) {
    uint64_t key = 0xCBF29CE484222325ull ^ flags;
    auto add = [&key](const char* text, size_t size) {
        for (size_t i = 0; i <= size; i++) { // the final zero keeps the parts apart
            key = (key ^ (uint8_t)(i < size ? text[i] : 0)) * 0x100000001B3ull;
        }
    };
    add(source, length);
    add(entry, strlen(entry));
    add(target, strlen(target));
    for (const D3D_SHADER_MACRO* macro = macros; macro != nullptr && macro->Name != nullptr; macro++) {
        add(macro->Name, strlen(macro->Name));
        add(macro->Definition, strlen(macro->Definition));
    }
    static const auto createBlob =
        (HRESULT(WINAPI*)(SIZE_T, ID3DBlob**))GetProcAddress(mCompilerModule, "D3DCreateBlob");
    if (createBlob != nullptr) {
        if (const std::vector<uint8_t>* known = sShaderCache.Find(key);
            known != nullptr && SUCCEEDED(createBlob(known->size(), out))) {
            memcpy((*out)->GetBufferPointer(), known->data(), known->size());
            return S_OK;
        }
    }
    const auto start = std::chrono::steady_clock::now();
    const HRESULT hr = mD3dCompile(source, length, nullptr, macros, nullptr, entry, target, flags, 0, out, errors);
    if (SUCCEEDED(hr) && createBlob != nullptr) {
        sShaderCache.Add(key, (*out)->GetBufferPointer(), (*out)->GetBufferSize());
        SPDLOG_INFO("Modern renderer: {} compiled in {:.0f} ms", entry,
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    return hr;
}

ComPtr<ID3DBlob> GfxRenderingAPIDX11::ModernCompile(const char* source, const char* entry, const char* target,
                                                    bool msaa) {
    const D3D_SHADER_MACRO macros[] = { { "MODERN_MSAA", msaa ? "1" : "0" }, { nullptr, nullptr } };
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    HRESULT hr = CompileShader(source, strlen(source), macros, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3,
                               blob.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(hr)) {
        SPDLOG_ERROR("Modern renderer: {} did not compile: {}", entry,
                     errors != nullptr ? (const char*)errors->GetBufferPointer() : "");
        return nullptr;
    }
    return blob;
}

bool GfxRenderingAPIDX11::ModernSupported() {
    return ModernInit();
}

bool GfxRenderingAPIDX11::ModernInit() {
    if (mModernInitDone) {
        return mModernReady;
    }
    mModernInitDone = true;
    if (mDevice == nullptr || mFeatureLevel < D3D_FEATURE_LEVEL_10_1) {
        SPDLOG_WARN("Modern renderer disabled: Direct3D feature level 10.1 is required");
        return false;
    }

    auto makeCb = [this](size_t size, ComPtr<ID3D11Buffer>& out) {
        D3D11_BUFFER_DESC desc = {};
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.ByteWidth = (UINT)((size + 15) & ~(size_t)15);
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        return SUCCEEDED(mDevice->CreateBuffer(&desc, nullptr, out.GetAddressOf()));
    };
    if (!makeCb(sizeof(ModernWorldCB), mModernWorldCb) || !makeCb(sizeof(ModernShadowCB), mModernShadowCb) ||
        !makeCb(sizeof(ModernPostCB), mModernPostCb) || !makeCb(sizeof(ModernPassCB), mModernPassCb) ||
        !makeCb(sizeof(ModernSkyCB), mModernSkyCb) || !makeCb(sizeof(ModernGrassCB), mModernGrassCb) ||
        !makeCb(sizeof(ModernViewCB), mModernViewCb) || !makeCb(sizeof(ModernLeafCB), mModernLeafCb) ||
        !makeCb(sizeof(ModernDustCB), mModernDustCb)) {
        return false;
    }
    ComPtr<ID3DBlob> dustVs = ModernCompile(kDustShader, "VSDust", "vs_4_1", false);
    ComPtr<ID3DBlob> dustPs = ModernCompile(kDustShader, "PSDust", "ps_4_1", false);
    if (dustVs == nullptr || dustPs == nullptr ||
        FAILED(mDevice->CreateVertexShader(dustVs->GetBufferPointer(), dustVs->GetBufferSize(), nullptr,
                                           mModernDustVs.GetAddressOf())) ||
        FAILED(mDevice->CreatePixelShader(dustPs->GetBufferPointer(), dustPs->GetBufferSize(), nullptr,
                                          mModernDustPs.GetAddressOf()))) {
        return false;
    }
    ComPtr<ID3DBlob> leafVs = ModernCompile(kLeafShader, "VSLeaf", "vs_4_1", false);
    ComPtr<ID3DBlob> leafVsMsaa = ModernCompile(kLeafShader, "VSLeaf", "vs_4_1", true);
    ComPtr<ID3DBlob> leafPs = ModernCompile(kLeafShader, "PSLeaf", "ps_4_1", false);
    if (leafVs == nullptr || leafVsMsaa == nullptr || leafPs == nullptr ||
        FAILED(mDevice->CreateVertexShader(leafVs->GetBufferPointer(), leafVs->GetBufferSize(), nullptr,
                                           mModernLeafVs[0].GetAddressOf())) ||
        FAILED(mDevice->CreateVertexShader(leafVsMsaa->GetBufferPointer(), leafVsMsaa->GetBufferSize(), nullptr,
                                           mModernLeafVs[1].GetAddressOf())) ||
        FAILED(mDevice->CreatePixelShader(leafPs->GetBufferPointer(), leafPs->GetBufferSize(), nullptr,
                                          mModernLeafPs.GetAddressOf()))) {
        return false;
    }

    ComPtr<ID3DBlob> skyPs = ModernCompile(kSkyShader, "PSSky", "ps_4_1", false);
    ComPtr<ID3DBlob> mapVs = ModernCompile(kGrassShader, "VSMap", "vs_4_1", false);
    ComPtr<ID3DBlob> mapPs = ModernCompile(kGrassShader, "PSMap", "ps_4_1", false);
    ComPtr<ID3DBlob> grassVs = ModernCompile(kGrassShader, "VSGrass", "vs_4_1", false);
    ComPtr<ID3DBlob> grassVsMsaa = ModernCompile(kGrassShader, "VSGrass", "vs_4_1", true);
    ComPtr<ID3DBlob> grassPs = ModernCompile(kGrassShader, "PSGrass", "ps_4_1", false);
    if (skyPs == nullptr || mapVs == nullptr || mapPs == nullptr || grassVs == nullptr || grassVsMsaa == nullptr ||
        grassPs == nullptr) {
        return false;
    }
    const D3D11_INPUT_ELEMENT_DESC mapInput = {
        "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0
    };
    if (FAILED(mDevice->CreatePixelShader(skyPs->GetBufferPointer(), skyPs->GetBufferSize(), nullptr,
                                          mModernSkyPs.GetAddressOf())) ||
        FAILED(mDevice->CreateVertexShader(mapVs->GetBufferPointer(), mapVs->GetBufferSize(), nullptr,
                                           mModernMapVs.GetAddressOf())) ||
        FAILED(mDevice->CreatePixelShader(mapPs->GetBufferPointer(), mapPs->GetBufferSize(), nullptr,
                                          mModernMapPs.GetAddressOf())) ||
        FAILED(mDevice->CreateInputLayout(&mapInput, 1, mapVs->GetBufferPointer(), mapVs->GetBufferSize(),
                                          mModernMapLayout.GetAddressOf())) ||
        FAILED(mDevice->CreateVertexShader(grassVs->GetBufferPointer(), grassVs->GetBufferSize(), nullptr,
                                           mModernGrassVs[0].GetAddressOf())) ||
        FAILED(mDevice->CreateVertexShader(grassVsMsaa->GetBufferPointer(), grassVsMsaa->GetBufferSize(), nullptr,
                                           mModernGrassVs[1].GetAddressOf())) ||
        FAILED(mDevice->CreatePixelShader(grassPs->GetBufferPointer(), grassPs->GetBufferSize(), nullptr,
                                          mModernGrassPs.GetAddressOf()))) {
        return false;
    }

    ComPtr<ID3DBlob> shadowVs = ModernCompile(kShadowShader, "VSShadow", "vs_4_1", false);
    ComPtr<ID3DBlob> fullVs = ModernCompile(kPostShader, "VSFull", "vs_4_1", false);
    if (shadowVs == nullptr || fullVs == nullptr ||
        FAILED(mDevice->CreateVertexShader(shadowVs->GetBufferPointer(), shadowVs->GetBufferSize(), nullptr,
                                           mModernShadowVs.GetAddressOf())) ||
        FAILED(mDevice->CreateVertexShader(fullVs->GetBufferPointer(), fullVs->GetBufferSize(), nullptr,
                                           mModernFullscreenVs.GetAddressOf()))) {
        return false;
    }
    const D3D11_INPUT_ELEMENT_DESC shadowInput = {
        "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0
    };
    if (FAILED(mDevice->CreateInputLayout(&shadowInput, 1, shadowVs->GetBufferPointer(), shadowVs->GetBufferSize(),
                                          mModernShadowLayout.GetAddressOf()))) {
        return false;
    }
    ComPtr<ID3DBlob> cutoutVs = ModernCompile(kShadowShader, "VSCutout", "vs_4_1", false);
    ComPtr<ID3DBlob> cutoutPs = ModernCompile(kShadowShader, "PSCutout", "ps_4_1", false);
    const D3D11_INPUT_ELEMENT_DESC cutoutInput[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 2, DXGI_FORMAT_R32_FLOAT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    if (cutoutVs == nullptr || cutoutPs == nullptr ||
        FAILED(mDevice->CreateVertexShader(cutoutVs->GetBufferPointer(), cutoutVs->GetBufferSize(), nullptr,
                                           mModernCutoutVs.GetAddressOf())) ||
        FAILED(mDevice->CreatePixelShader(cutoutPs->GetBufferPointer(), cutoutPs->GetBufferSize(), nullptr,
                                          mModernCutoutPs.GetAddressOf())) ||
        FAILED(mDevice->CreateInputLayout(cutoutInput, 4, cutoutVs->GetBufferPointer(), cutoutVs->GetBufferSize(),
                                          mModernCutoutLayout.GetAddressOf()))) {
        return false;
    }

    struct {
        const char* entry;
        bool msaa;
        ComPtr<ID3D11PixelShader>* out;
    } pixelShaders[] = {
        { "PSAo", false, &mModernAoPs[0] },
        { "PSAo", true, &mModernAoPs[1] },
        { "PSAoBlur", false, &mModernAoBlurPs },
        { "PSPrefilter", false, &mModernPrefilterPs },
        { "PSDown", false, &mModernDownPs },
        { "PSUp", false, &mModernUpPs },
        { "PSComposite", false, &mModernCompositePs[0] },
        { "PSComposite", true, &mModernCompositePs[1] },
        { "PSReflect", false, &mModernReflectPs[0] },
        { "PSReflect", true, &mModernReflectPs[1] },
        { "PSShafts", false, &mModernShaftsPs[0] },
        { "PSShafts", true, &mModernShaftsPs[1] },
        { "PSExposure", false, &mModernExposurePs },
    };
    for (auto& ps : pixelShaders) {
        ComPtr<ID3DBlob> blob = ModernCompile(kPostShader, ps.entry, "ps_4_1", ps.msaa);
        if (blob == nullptr || FAILED(mDevice->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(),
                                                                 nullptr, ps.out->GetAddressOf()))) {
            return false;
        }
    }

    D3D11_RASTERIZER_DESC rs = {};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.FrontCounterClockwise = TRUE;
    rs.DepthClipEnable = FALSE; // casters in front of the light volume are clamped to it instead of lost
    // Small: the shaders already step off the surface and follow its slope. A larger one lets a line of light through
    // where walls meet the ground
    rs.SlopeScaledDepthBias = 0.5f;
    rs.ScissorEnable = FALSE;
    ThrowIfFailed(mDevice->CreateRasterizerState(&rs, mModernShadowRs.GetAddressOf()));
    rs.SlopeScaledDepthBias = 0.0f;
    rs.DepthClipEnable = TRUE;
    ThrowIfFailed(mDevice->CreateRasterizerState(&rs, mModernPostRs.GetAddressOf()));

    D3D11_DEPTH_STENCIL_DESC ds = {};
    ds.DepthEnable = TRUE;
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    ds.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    ThrowIfFailed(mDevice->CreateDepthStencilState(&ds, mModernShadowDss.GetAddressOf()));
    ds.DepthFunc = D3D11_COMPARISON_LESS;
    ThrowIfFailed(mDevice->CreateDepthStencilState(&ds, mModernDepthWriteDss.GetAddressOf()));
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ds.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    ThrowIfFailed(mDevice->CreateDepthStencilState(&ds, mModernDepthTestDss.GetAddressOf()));
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    ds.DepthEnable = FALSE;
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ThrowIfFailed(mDevice->CreateDepthStencilState(&ds, mModernPostDss.GetAddressOf()));

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    sd.BorderColor[0] = sd.BorderColor[1] = sd.BorderColor[2] = sd.BorderColor[3] = 1.0f;
    sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    ThrowIfFailed(mDevice->CreateSamplerState(&sd, mModernShadowSampler.GetAddressOf()));
    sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    ThrowIfFailed(mDevice->CreateSamplerState(&sd, mModernLinearClamp.GetAddressOf()));
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    ThrowIfFailed(mDevice->CreateSamplerState(&sd, mModernPointClamp.GetAddressOf()));

    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = FALSE;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ThrowIfFailed(mDevice->CreateBlendState(&bd, mModernBlendOpaque.GetAddressOf()));
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    ThrowIfFailed(mDevice->CreateBlendState(&bd, mModernBlendAdd.GetAddressOf()));

    mModernReady = true;
    SPDLOG_INFO("Modern renderer ready");
    return true;
}

void GfxRenderingAPIDX11::ModernUpdateBuffer(ID3D11Buffer* buffer, const void* data, size_t size) {
    D3D11_MAPPED_SUBRESOURCE ms;
    if (SUCCEEDED(mContext->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
        memcpy(ms.pData, data, size);
        mContext->Unmap(buffer, 0);
    }
}

void GfxRenderingAPIDX11::ModernEnsureTarget(ModernTarget& target, uint32_t width, uint32_t height,
                                             DXGI_FORMAT format) {
    width = std::max(width, 1u);
    height = std::max(height, 1u);
    if (target.texture != nullptr && target.width == width && target.height == height) {
        D3D11_TEXTURE2D_DESC current;
        target.texture->GetDesc(&current);
        if (current.Format == format) {
            return;
        }
    }
    target.rtv.Reset();
    target.srv.Reset();
    target.texture.Reset();

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ThrowIfFailed(mDevice->CreateTexture2D(&desc, nullptr, target.texture.GetAddressOf()));
    ThrowIfFailed(mDevice->CreateRenderTargetView(target.texture.Get(), nullptr, target.rtv.GetAddressOf()));
    ThrowIfFailed(mDevice->CreateShaderResourceView(target.texture.Get(), nullptr, target.srv.GetAddressOf()));
    target.width = width;
    target.height = height;
}

void GfxRenderingAPIDX11::ModernResetStateCache() {
    // Our passes changed pipeline state behind the backend's caches: make the next draw bind everything again
    mLastShaderProgram = nullptr;
    mLastVertexBufferStride = 0;
    mLastBlendState.Reset();
    for (int i = 0; i < SHADER_MAX_TEXTURES; i++) {
        mLastResourceViews[i].Reset();
        mLastSamplerStates[i].Reset();
    }
    mLastDepthTest = -1;
    mLastDepthMask = -1;
    mLastZmodeDecal = -1;
    mLastPrimitaveTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;

    ID3D11Buffer* buffers[3] = { mPerFrameCb.Get(), mPerDrawCb.Get(), mPerPrimDepthCb.Get() };
    mContext->PSSetConstantBuffers(0, 3, buffers);
    mContext->PSSetConstantBuffers(3, 1, mModernWorldCb.GetAddressOf());
    mContext->VSSetConstantBuffers(3, 1, mModernWorldCb.GetAddressOf());
    mContext->VSSetConstantBuffers(4, 1, mModernViewCb.GetAddressOf());
}

void GfxRenderingAPIDX11::ModernRestoreTarget() {
    FramebufferDX11& fb = mFrameBuffers[mCurrentFramebuffer];
    mContext->OMSetRenderTargets(1, fb.render_target_view.GetAddressOf(),
                                 fb.has_depth_buffer ? fb.depth_stencil_view.Get() : nullptr);
}

void GfxRenderingAPIDX11::ModernFullscreenPass(ID3D11PixelShader* ps, ModernTarget* target, ID3D11BlendState* blend) {
    if (target != nullptr) {
        mContext->OMSetRenderTargets(1, target->rtv.GetAddressOf(), nullptr);
        D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)target->width, (float)target->height, 0.0f, 1.0f };
        mContext->RSSetViewports(1, &vp);
    }
    mContext->OMSetBlendState(blend, nullptr, 0xFFFFFFFF);
    mContext->PSSetShader(ps, nullptr, 0);
    mContext->Draw(3, 0);
}

void GfxRenderingAPIDX11::ModernCopyScene(bool withDepth) {
    FramebufferDX11& fb = mFrameBuffers[mCurrentFramebuffer];
    TextureData& fbTex = mTextures[fb.texture_id];
    D3D11_TEXTURE2D_DESC desc;
    fbTex.texture->GetDesc(&desc);
    ModernEnsureTarget(mModernScene, desc.Width, desc.Height, desc.Format);
    if (desc.SampleDesc.Count > 1) {
        mContext->ResolveSubresource(mModernScene.texture.Get(), 0, fbTex.texture.Get(), 0, desc.Format);
    } else {
        mContext->CopyResource(mModernScene.texture.Get(), fbTex.texture.Get());
    }
    if (!withDepth || fb.depth_stencil_view == nullptr) {
        return;
    }
    ComPtr<ID3D11Resource> depthResource;
    fb.depth_stencil_view->GetResource(depthResource.GetAddressOf());
    ComPtr<ID3D11Texture2D> depthTexture;
    if (FAILED(depthResource.As(&depthTexture))) {
        return;
    }
    D3D11_TEXTURE2D_DESC depthDesc;
    depthTexture->GetDesc(&depthDesc);
    D3D11_TEXTURE2D_DESC copyDesc = {};
    if (mModernDepthCopy != nullptr) {
        mModernDepthCopy->GetDesc(&copyDesc);
    }
    if (mModernDepthCopy == nullptr || copyDesc.Width != depthDesc.Width || copyDesc.Height != depthDesc.Height ||
        copyDesc.SampleDesc.Count != depthDesc.SampleDesc.Count || copyDesc.Format != depthDesc.Format) {
        mModernDepthCopySrv.Reset();
        mModernDepthCopy.Reset();
        copyDesc = depthDesc;
        copyDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        ThrowIfFailed(mDevice->CreateTexture2D(&copyDesc, nullptr, mModernDepthCopy.GetAddressOf()));
        D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        if (depthDesc.SampleDesc.Count > 1) {
            srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
        } else {
            srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            srv.Texture2D.MipLevels = 1;
        }
        ThrowIfFailed(
            mDevice->CreateShaderResourceView(mModernDepthCopy.Get(), &srv, mModernDepthCopySrv.GetAddressOf()));
    }
    mContext->CopyResource(mModernDepthCopy.Get(), depthTexture.Get());
}

void GfxRenderingAPIDX11::ModernDrawSky(const ModernSceneParams& params) {
    FramebufferDX11& fb = mFrameBuffers[mCurrentFramebuffer];
    TextureData& fbTex = mTextures[fb.texture_id];
    if (fb.render_target_view == nullptr || fbTex.width == 0 || fbTex.height == 0) {
        return;
    }

    float forward[3] = { params.at[0] - params.eye[0], params.at[1] - params.eye[1], params.at[2] - params.eye[2] };
    Normalize3(forward);
    float up[3] = { params.up[0], params.up[1], params.up[2] };
    float right[3];
    Cross3(forward, up, right);
    Normalize3(right);
    Cross3(right, forward, up);
    const float tanY = std::tan(std::clamp(params.sky[1], 10.0f, 150.0f) * 0.5f * 3.14159265f / 180.0f);
    const float tanX = tanY * (float)fbTex.width / (float)fbTex.height;

    ModernSkyCB cb = {};
    for (int i = 0; i < 3; i++) {
        cb.right[i] = right[i] * tanX;
        cb.up[i] = up[i] * tanY;
        cb.forward[i] = forward[i];
        cb.sun[i] = params.sunPos[i];
    }
    cb.forward[3] = AnimationTime();
    const SkyColors sky = ComputeSkyColors(params);
    cb.sun[3] = sky.day;
    for (int i = 0; i < 3; i++) {
        cb.zenith[i] = sky.zenith[i];
        cb.horizon[i] = sky.horizon[i];
        cb.sunColor[i] = sky.sun[i];
    }
    cb.horizon[3] = sky.overcast;
    const float drift = AnimationTime() * 0.004f * (0.4f + params.wind[2]);
    cb.clouds[0] = 0.42f + 0.45f * sky.overcast;
    cb.clouds[1] = drift * (params.wind[0] != 0.0f || params.wind[1] != 0.0f ? params.wind[0] : 1.0f);
    cb.clouds[2] = drift * (params.wind[0] != 0.0f || params.wind[1] != 0.0f ? params.wind[1] : 0.3f);
    cb.clouds[3] = 0.9f;
    ModernUpdateBuffer(mModernSkyCb.Get(), &cb, sizeof(cb));

    mContext->OMSetRenderTargets(1, fb.render_target_view.GetAddressOf(), nullptr);
    D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)fbTex.width, (float)fbTex.height, 0.0f, 1.0f };
    mContext->RSSetViewports(1, &vp);
    mContext->IASetInputLayout(nullptr);
    mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    mContext->VSSetShader(mModernFullscreenVs.Get(), nullptr, 0);
    mContext->RSSetState(mModernPostRs.Get());
    mContext->OMSetDepthStencilState(mModernPostDss.Get(), 0);
    mContext->PSSetConstantBuffers(0, 1, mModernSkyCb.GetAddressOf());
    ModernFullscreenPass(mModernSkyPs.Get(), nullptr, mModernBlendOpaque.Get());
    ModernRestoreTarget();
}

void GfxRenderingAPIDX11::ModernSetGround(const float* vertices, size_t numTriangles) {
    mModernGroundVb.Reset();
    mModernGroundVertices = 0;
    if (!ModernInit() || vertices == nullptr || numTriangles == 0) {
        return;
    }
    D3D11_BUFFER_DESC desc = {};
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.ByteWidth = (UINT)(numTriangles * 12 * sizeof(float));
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA data = { vertices, 0, 0 };
    if (SUCCEEDED(mDevice->CreateBuffer(&desc, &data, mModernGroundVb.GetAddressOf()))) {
        mModernGroundVertices = (UINT)(numTriangles * 3);
    }
}

void GfxRenderingAPIDX11::ModernOpaqueEnd(const ModernSceneParams& params, const ModernViewInfo& view,
                                          const float* foliage, size_t numFoliage) {
    const bool grass = params.grass[0] > 0.0f && mModernGroundVertices > 0;
    const bool leaves = params.foliage[0] > 0.0f && numFoliage > 0 && foliage != nullptr;
    const bool dust = params.atmosphere[1] > 0.0f;
    if (!mModernReady || !view.valid || (!grass && !leaves && !dust)) {
        return;
    }
    FramebufferDX11& fb = mFrameBuffers[mCurrentFramebuffer];
    TextureData& fbTex = mTextures[fb.texture_id];
    if (fb.render_target_view == nullptr || !fb.has_depth_buffer || fb.depth_stencil_view == nullptr) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc;
    fbTex.texture->GetDesc(&desc);
    float clip[16], inv[16], viewport[4];
    if (!BuildViewRows(view, desc.Height, clip, inv, viewport)) {
        return;
    }
    const bool msaa = desc.SampleDesc.Count > 1;

    ID3D11ShaderResourceView* nullSrvs[3] = {};
    mContext->VSSetShaderResources(0, 3, nullSrvs);
    // Grass and leaves take their colour from the opaque world drawn so far
    if (grass || leaves) {
        ModernCopyScene(true);
    }

    if (grass) {
        ModernGrassCB cb = {};
        memcpy(cb.clipRow, clip, sizeof(clip));
        memcpy(cb.invRow, inv, sizeof(inv));
        memcpy(cb.viewport, viewport, sizeof(viewport));
        cb.target[0] = (float)desc.Width;
        cb.target[1] = (float)desc.Height;
        cb.target[2] = 1.0f / desc.Width;
        cb.target[3] = 1.0f / desc.Height;

        // Area around the camera, pushed forward along the view so few blades are spent behind it
        const float radius = std::clamp(params.grass[2], 200.0f, 2000.0f);
        float view2[2] = { params.at[0] - params.eye[0], params.at[2] - params.eye[2] };
        const float len = std::sqrt(view2[0] * view2[0] + view2[1] * view2[1]);
        if (len > 1e-3f) {
            view2[0] /= len;
            view2[1] /= len;
        } else {
            view2[0] = 0.0f;
            view2[1] = 1.0f;
        }
        const float cx = params.eye[0] + view2[0] * radius * 0.45f;
        const float cz = params.eye[2] + view2[1] * radius * 0.45f;
        const float cell = params.grass[0] >= 2.0f ? 3.6f : 4.6f;
        const int firstX = (int)std::floor((cx - radius) / cell);
        const int firstZ = (int)std::floor((cz - radius) / cell);
        const int perRow = (int)std::ceil(2.0f * radius / cell) + 2;
        const UINT perCell = 2;
        const UINT instances = (UINT)std::min<int64_t>((int64_t)perRow * perRow * perCell, 4000000);
        const float mapSize = 2.0f * radius + 200.0f;
        cb.mapRect[0] = cx - mapSize * 0.5f;
        cb.mapRect[1] = cz - mapSize * 0.5f;
        cb.mapRect[2] = 1.0f / mapSize;
        cb.mapRect[3] = params.eye[1] + 6000.0f;
        cb.grid[0] = (float)firstX;
        cb.grid[1] = (float)firstZ;
        cb.grid[2] = cell;
        cb.grid[3] = (float)perRow;
        cb.params[0] = (float)perCell;
        cb.params[1] = std::max(params.grass[1], 1.0f);
        cb.params[2] = radius;
        cb.params[3] = AnimationTime();
        memcpy(cb.wind, params.wind, sizeof(cb.wind));
        memcpy(cb.player, params.player, sizeof(cb.player));
        memcpy(cb.eye, params.eye, sizeof(cb.eye));
        cb.centre[0] = cx;
        cb.centre[1] = cz;
        cb.centre[2] = (float)kGrassMapSize;
        cb.fallback[0] = params.skyColor[0] * 0.30f + 0.05f;
        cb.fallback[1] = params.skyColor[1] * 0.45f + 0.08f;
        cb.fallback[2] = params.skyColor[2] * 0.18f + 0.02f;
        cb.fallback[3] = params.sunDir[3] < 0.5f ? 1.0f : 0.0f;
        LightTint(params, cb.tint);
        // The world is drawn inside the scissor rectangle (between the bars of a cutscene): one pixel less on every
        // side, where the resolved picture mixes with the bars
        cb.visible[0] = std::max(viewport[0], 0.0f);
        cb.visible[1] = std::max(viewport[1], 0.0f);
        cb.visible[2] = std::min(viewport[0] + viewport[2], (float)desc.Width);
        cb.visible[3] = std::min(viewport[1] + viewport[3], (float)desc.Height);
        D3D11_RECT scissor[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
        UINT scissors = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        mContext->RSGetScissorRects(&scissors, scissor);
        if (scissors > 0 && scissor[0].right > scissor[0].left && scissor[0].bottom > scissor[0].top) {
            cb.visible[0] = std::max(cb.visible[0], (float)scissor[0].left);
            cb.visible[1] = std::max(cb.visible[1], (float)scissor[0].top);
            cb.visible[2] = std::min(cb.visible[2], (float)scissor[0].right);
            cb.visible[3] = std::min(cb.visible[3], (float)scissor[0].bottom);
        }
        cb.visible[0] += 1.0f;
        cb.visible[1] += 1.0f;
        cb.visible[2] -= 1.0f;
        cb.visible[3] -= 1.0f;
        ModernUpdateBuffer(mModernGrassCb.Get(), &cb, sizeof(cb));

        // 1. Top-down map of the ground
        ModernEnsureTarget(mModernMap, kGrassMapSize, kGrassMapSize, DXGI_FORMAT_R32G32_FLOAT);
        if (mModernMapDepth == nullptr) {
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = td.Height = kGrassMapSize;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_D32_FLOAT;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
            ThrowIfFailed(mDevice->CreateTexture2D(&td, nullptr, mModernMapDepth.GetAddressOf()));
            ThrowIfFailed(
                mDevice->CreateDepthStencilView(mModernMapDepth.Get(), nullptr, mModernMapDsv.GetAddressOf()));
        }
        const float empty[4] = { -100000.0f, 0.0f, 0.0f, 0.0f };
        mContext->OMSetRenderTargets(1, mModernMap.rtv.GetAddressOf(), mModernMapDsv.Get());
        mContext->ClearRenderTargetView(mModernMap.rtv.Get(), empty);
        mContext->ClearDepthStencilView(mModernMapDsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        D3D11_VIEWPORT mapVp = { 0.0f, 0.0f, (float)kGrassMapSize, (float)kGrassMapSize, 0.0f, 1.0f };
        mContext->RSSetViewports(1, &mapVp);
        const UINT stride = 4 * sizeof(float);
        const UINT offset = 0;
        mContext->IASetVertexBuffers(0, 1, mModernGroundVb.GetAddressOf(), &stride, &offset);
        mContext->IASetInputLayout(mModernMapLayout.Get());
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        mContext->VSSetShader(mModernMapVs.Get(), nullptr, 0);
        mContext->VSSetConstantBuffers(0, 1, mModernGrassCb.GetAddressOf());
        mContext->PSSetShader(mModernMapPs.Get(), nullptr, 0);
        mContext->PSSetConstantBuffers(0, 1, mModernGrassCb.GetAddressOf());
        mContext->RSSetState(mModernPostRs.Get());
        mContext->OMSetDepthStencilState(mModernDepthWriteDss.Get(), 0);
        mContext->OMSetBlendState(mModernBlendOpaque.Get(), nullptr, 0xFFFFFFFF);
        mContext->Draw(mModernGroundVertices, 0);

        // 2. Blades, depth-tested and written into the frame like any opaque geometry
        mContext->OMSetRenderTargets(1, fb.render_target_view.GetAddressOf(), fb.depth_stencil_view.Get());
        D3D11_VIEWPORT vp = { viewport[0], viewport[1], viewport[2], viewport[3], 0.0f, 1.0f };
        mContext->RSSetViewports(1, &vp);
        mContext->IASetInputLayout(nullptr);
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        mContext->VSSetShader(mModernGrassVs[msaa ? 1 : 0].Get(), nullptr, 0);
        ID3D11ShaderResourceView* srvs[3] = { mModernMap.srv.Get(), mModernScene.srv.Get(),
                                              mModernDepthCopySrv.Get() };
        mContext->VSSetShaderResources(0, 3, srvs);
        mContext->PSSetShader(mModernGrassPs.Get(), nullptr, 0);
        mContext->DrawInstanced(7, instances, 0, 0);
        mContext->VSSetShaderResources(0, 3, nullSrvs);
    }

    if (leaves) {
        // Leaves on tree crowns: small leaf cards scattered over the foliage triangles of the previous pass
        const size_t tris = std::min<size_t>(numFoliage, 30000);
        if (tris * 3 > mModernLeafTrisCapacity) {
            mModernLeafTrisSrv.Reset();
            mModernLeafTris.Reset();
            const size_t capacity = std::max<size_t>(tris * 3 + tris * 3 / 2, 3 * 4096);
            D3D11_BUFFER_DESC bd = {};
            bd.Usage = D3D11_USAGE_DYNAMIC;
            bd.ByteWidth = (UINT)(capacity * 4 * sizeof(float));
            bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            ThrowIfFailed(mDevice->CreateBuffer(&bd, nullptr, mModernLeafTris.GetAddressOf()));
            D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
            sd.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
            sd.Buffer.FirstElement = 0;
            sd.Buffer.NumElements = (UINT)capacity;
            ThrowIfFailed(mDevice->CreateShaderResourceView(mModernLeafTris.Get(), &sd, mModernLeafTrisSrv.GetAddressOf()));
            mModernLeafTrisCapacity = capacity;
        }
        D3D11_MAPPED_SUBRESOURCE ms;
        if (SUCCEEDED(mContext->Map(mModernLeafTris.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
            float* dst = (float*)ms.pData;
            for (size_t v = 0; v < tris * 3; v++) {
                dst[v * 4 + 0] = foliage[v * 3 + 0];
                dst[v * 4 + 1] = foliage[v * 3 + 1];
                dst[v * 4 + 2] = foliage[v * 3 + 2];
                dst[v * 4 + 3] = 0.0f;
            }
            mContext->Unmap(mModernLeafTris.Get(), 0);
        }

        ModernLeafCB cb = {};
        memcpy(cb.clipRow, clip, sizeof(clip));
        memcpy(cb.invRow, inv, sizeof(inv));
        memcpy(cb.viewport, viewport, sizeof(viewport));
        cb.target[0] = (float)desc.Width;
        cb.target[1] = (float)desc.Height;
        cb.target[2] = 1.0f / desc.Width;
        cb.target[3] = 1.0f / desc.Height;
        memcpy(cb.eye, params.eye, sizeof(cb.eye));
        cb.eye[3] = AnimationTime();
        cb.wind[0] = params.wind[0];
        cb.wind[1] = params.foliage[1];
        cb.wind[2] = params.wind[1];
        const UINT perTri = 24;
        cb.params[0] = (float)perTri;
        cb.params[1] = 4.0f;    // leaf half length
        cb.params[2] = 45.0f;   // crown area per leaf (world units squared)
        cb.params[3] = 1800.0f; // farthest leaf
        LightTint(params, cb.tint);
        ModernUpdateBuffer(mModernLeafCb.Get(), &cb, sizeof(cb));

        mContext->OMSetRenderTargets(1, fb.render_target_view.GetAddressOf(), fb.depth_stencil_view.Get());
        D3D11_VIEWPORT vp = { viewport[0], viewport[1], viewport[2], viewport[3], 0.0f, 1.0f };
        mContext->RSSetViewports(1, &vp);
        mContext->IASetInputLayout(nullptr);
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        mContext->RSSetState(mModernPostRs.Get());
        mContext->OMSetDepthStencilState(mModernDepthWriteDss.Get(), 0);
        mContext->OMSetBlendState(mModernBlendOpaque.Get(), nullptr, 0xFFFFFFFF);
        mContext->VSSetShader(mModernLeafVs[msaa ? 1 : 0].Get(), nullptr, 0);
        mContext->VSSetConstantBuffers(0, 1, mModernLeafCb.GetAddressOf());
        mContext->PSSetConstantBuffers(0, 1, mModernLeafCb.GetAddressOf());
        ID3D11ShaderResourceView* srvs[3] = { mModernLeafTrisSrv.Get(), mModernScene.srv.Get(),
                                              mModernDepthCopySrv.Get() };
        mContext->VSSetShaderResources(0, 3, srvs);
        mContext->PSSetShader(mModernLeafPs.Get(), nullptr, 0);
        mContext->DrawInstanced(4, (UINT)(tris * perTri), 0, 0);
        mContext->VSSetShaderResources(0, 3, nullSrvs);
    }

    if (dust) {
        float fwd[3] = { params.at[0] - params.eye[0], params.at[1] - params.eye[1], params.at[2] - params.eye[2] };
        float upv[3] = { params.up[0], params.up[1], params.up[2] };
        Normalize3(fwd);
        float right[3], camUp[3];
        Cross3(fwd, upv, right);
        Normalize3(right);
        Cross3(right, fwd, camUp);
        Normalize3(camUp);
        ModernDustCB cb = {};
        memcpy(cb.clipRow, clip, sizeof(clip));
        memcpy(cb.eye, params.eye, sizeof(cb.eye));
        cb.eye[3] = AnimationTime();
        memcpy(cb.right, right, sizeof(right));
        cb.right[3] = 0.95f;
        memcpy(cb.up, camUp, sizeof(camUp));
        cb.up[3] = 380.0f;
        cb.params[0] = 0.85f * std::clamp(params.atmosphere[1], 0.0f, 2.0f);
        cb.params[1] = 14.0f;
        cb.params[2] = 220.0f;
        float lightMax = 0.0f;
        for (int i = 0; i < 3; i++) {
            cb.light[i] = params.sunColor[i] * 0.8f + params.skyColor[i] * 0.4f;
            lightMax = std::max(lightMax, cb.light[i]);
        }
        for (int i = 0; i < 3 && lightMax > 1.0f; i++) {
            cb.light[i] /= lightMax;
        }
        cb.light[3] = 0.25f;
        ModernUpdateBuffer(mModernDustCb.Get(), &cb, sizeof(cb));

        mContext->OMSetRenderTargets(1, fb.render_target_view.GetAddressOf(), fb.depth_stencil_view.Get());
        D3D11_VIEWPORT vp = { viewport[0], viewport[1], viewport[2], viewport[3], 0.0f, 1.0f };
        mContext->RSSetViewports(1, &vp);
        mContext->IASetInputLayout(nullptr);
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        mContext->RSSetState(mModernPostRs.Get());
        mContext->OMSetDepthStencilState(mModernDepthTestDss.Get(), 0);
        mContext->OMSetBlendState(mModernBlendAdd.Get(), nullptr, 0xFFFFFFFF);
        mContext->VSSetShader(mModernDustVs.Get(), nullptr, 0);
        mContext->VSSetConstantBuffers(0, 1, mModernDustCb.GetAddressOf());
        mContext->PSSetConstantBuffers(0, 1, mModernDustCb.GetAddressOf());
        mContext->PSSetShader(mModernDustPs.Get(), nullptr, 0);
        mContext->DrawInstanced(4, 640, 0, 0);
    }

    ModernRestoreTarget();
    ModernResetStateCache();
}

void GfxRenderingAPIDX11::ModernSetView(const ModernSceneParams& params, const ModernViewInfo& view) {
    if (!mModernReady) {
        return;
    }
    FramebufferDX11& fb = mFrameBuffers[mCurrentFramebuffer];
    TextureData& fbTex = mTextures[fb.texture_id];
    ModernViewCB cb = {};
    float clip[16], inv[16], viewport[4];
    if (fbTex.height == 0 || !BuildViewRows(view, fbTex.height, clip, inv, viewport)) {
        return;
    }
    memcpy(cb.clipRow, clip, sizeof(clip));
    cb.wind[0] = params.wind[0];
    cb.wind[1] = params.foliage[1];
    cb.wind[2] = params.wind[1];
    cb.wind[3] = AnimationTime();
    ModernUpdateBuffer(mModernViewCb.Get(), &cb, sizeof(cb));
    mContext->VSSetConstantBuffers(4, 1, mModernViewCb.GetAddressOf());
}

uint8_t GfxRenderingAPIDX11::ModernTextureClass(uint32_t textureId) {
    return textureId < mTextures.size() ? mTextures[textureId].modern_class : 0;
}

void GfxRenderingAPIDX11::ModernBeginWorld(const ModernSceneParams& params, const float* casters, size_t numCasters,
                                           const ModernCutouts& cutouts) {
    if (!ModernInit()) {
        return;
    }

    ModernWorldCB cb = {};
    memcpy(cb.sunDir, params.sunDir, sizeof(cb.sunDir));
    memcpy(cb.sunColor, params.sunColor, sizeof(cb.sunColor));
    memcpy(cb.skyColor, params.skyColor, sizeof(cb.skyColor));
    memcpy(cb.groundColor, params.groundColor, sizeof(cb.groundColor));
    memcpy(cb.eye, params.eye, sizeof(cb.eye));
    cb.eye[3] = AnimationTime();
    memcpy(cb.lighting, params.lighting, sizeof(cb.lighting));

    float L[3] = { params.sunDir[0], params.sunDir[1], params.sunDir[2] };
    Normalize3(L);
    const int quality = std::clamp((int)std::lround(params.extra[0]), 0, 2);
    const bool shadows =
        quality > 0 && numCasters + cutouts.numVertices > 0 && L[1] > 0.08f && params.sunColor[3] > 0.0f;

    ID3D11ShaderResourceView* nullSrv = nullptr;
    mContext->PSSetShaderResources(6, 1, &nullSrv);

    if (shadows) {
        const uint32_t size = quality >= 2 ? 2048 : 1024;
        if (mModernShadowSize != size) {
            mModernShadowSrv.Reset();
            mModernShadowDsv.Reset();
            mModernShadowTex.Reset();
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = size * 2; // near cascade on the left, far cascade on the right
            td.Height = size;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R32_TYPELESS;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
            ThrowIfFailed(mDevice->CreateTexture2D(&td, nullptr, mModernShadowTex.GetAddressOf()));
            D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {};
            dsv.Format = DXGI_FORMAT_D32_FLOAT;
            dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
            ThrowIfFailed(
                mDevice->CreateDepthStencilView(mModernShadowTex.Get(), &dsv, mModernShadowDsv.GetAddressOf()));
            D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
            srv.Format = DXGI_FORMAT_R32_FLOAT;
            srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            srv.Texture2D.MipLevels = 1;
            ThrowIfFailed(
                mDevice->CreateShaderResourceView(mModernShadowTex.Get(), &srv, mModernShadowSrv.GetAddressOf()));
            mModernShadowSize = size;
        }

        // Light space: f is the direction the light travels, r and u span the shadow map
        float f[3] = { -L[0], -L[1], -L[2] };
        const float upRef[3] = { 0.0f, std::fabs(f[1]) > 0.95f ? 0.0f : 1.0f, std::fabs(f[1]) > 0.95f ? 1.0f : 0.0f };
        float r[3], u[3];
        Cross3(upRef, f, r);
        Normalize3(r);
        Cross3(f, r, u);

        // Near cascade around the camera target (the player), far cascade over the view ahead
        float view[3] = { params.at[0] - params.eye[0], 0.0f, params.at[2] - params.eye[2] };
        if (view[0] * view[0] + view[2] * view[2] < 1e-4f) {
            view[2] = 1.0f;
        }
        Normalize3(view);
        const float radii[2] = { quality >= 2 ? 450.0f : 550.0f, 3200.0f };
        const float centers[2][3] = {
            { params.at[0], params.at[1], params.at[2] },
            { params.eye[0] + view[0] * 2200.0f, params.eye[1], params.eye[2] + view[2] * 2200.0f },
        };
        const float depthRange = 4000.0f; // half extent along the light direction

        ModernShadowCB render[2] = {};
        float offsets[2];
        for (int c = 0; c < 2; c++) {
            const float R = radii[c];
            const float texelWorld = 2.0f * R / size;
            // Snapped to whole texels so the shadows do not shimmer while the camera moves
            const float cx = std::floor(Dot3(centers[c], r) / texelWorld) * texelWorld;
            const float cy = std::floor(Dot3(centers[c], u) / texelWorld) * texelWorld;
            const float cz = Dot3(centers[c], f);
            SetRow(render[c].rows[0], r, 1.0f / R, -cx / R);
            SetRow(render[c].rows[1], u, 1.0f / R, -cy / R);
            SetRow(render[c].rows[2], f, 0.5f / depthRange, -cz * 0.5f / depthRange + 0.5f);
            render[c].rows[3][3] = 1.0f;
            render[c].wind[0] = params.wind[0];
            render[c].wind[1] = params.foliage[1];
            render[c].wind[2] = params.wind[1];
            render[c].wind[3] = cb.eye[3];
            // Same mapping to the atlas: u in [0.5c, 0.5c + 0.5], v top-down
            SetRow(cb.shadowRow[c * 3 + 0], r, 0.25f / R, -cx * 0.25f / R + 0.25f + 0.5f * c);
            SetRow(cb.shadowRow[c * 3 + 1], u, -0.5f / R, cy * 0.5f / R + 0.5f);
            memcpy(cb.shadowRow[c * 3 + 2], render[c].rows[2], sizeof(float) * 4);
            offsets[c] = texelWorld * 1.5f;
        }

        const size_t vertices = numCasters * 3;
        if (mModernShadowVb == nullptr || vertices > mModernShadowVbVertices) {
            mModernShadowVb.Reset();
            const size_t capacity = std::max<size_t>(vertices + vertices / 2, 65536);
            D3D11_BUFFER_DESC vb = {};
            vb.Usage = D3D11_USAGE_DYNAMIC;
            vb.ByteWidth = (UINT)(capacity * 3 * sizeof(float));
            vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            ThrowIfFailed(mDevice->CreateBuffer(&vb, nullptr, mModernShadowVb.GetAddressOf()));
            mModernShadowVbVertices = capacity;
        }
        ModernUpdateBuffer(mModernShadowVb.Get(), casters, vertices * 3 * sizeof(float));

        mContext->OMSetRenderTargets(0, nullptr, mModernShadowDsv.Get());
        mContext->ClearDepthStencilView(mModernShadowDsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        const UINT stride = 3 * sizeof(float);
        const UINT offset = 0;
        mContext->IASetVertexBuffers(0, 1, mModernShadowVb.GetAddressOf(), &stride, &offset);
        mContext->IASetInputLayout(mModernShadowLayout.Get());
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        mContext->VSSetShader(mModernShadowVs.Get(), nullptr, 0);
        mContext->PSSetShader(nullptr, nullptr, 0);
        mContext->RSSetState(mModernShadowRs.Get());
        mContext->OMSetDepthStencilState(mModernShadowDss.Get(), 0);
        mContext->OMSetBlendState(mModernBlendOpaque.Get(), nullptr, 0xFFFFFFFF);
        mContext->VSSetConstantBuffers(0, 1, mModernShadowCb.GetAddressOf());
        for (int c = 0; c < 2; c++) {
            D3D11_VIEWPORT vp = { (float)(c * size), 0.0f, (float)size, (float)size, 0.0f, 1.0f };
            mContext->RSSetViewports(1, &vp);
            ModernUpdateBuffer(mModernShadowCb.Get(), &render[c], sizeof(ModernShadowCB));
            mContext->Draw((UINT)vertices, 0);
        }

        if (cutouts.numVertices > 0) {
            if (cutouts.numVertices > mModernCutoutVbVertices) {
                mModernCutoutVb.Reset();
                const size_t capacity = std::max<size_t>(cutouts.numVertices + cutouts.numVertices / 2, 16384);
                D3D11_BUFFER_DESC vb = {};
                vb.Usage = D3D11_USAGE_DYNAMIC;
                vb.ByteWidth = (UINT)(capacity * 8 * sizeof(float));
                vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                vb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                ThrowIfFailed(mDevice->CreateBuffer(&vb, nullptr, mModernCutoutVb.GetAddressOf()));
                mModernCutoutVbVertices = capacity;
            }
            ModernUpdateBuffer(mModernCutoutVb.Get(), cutouts.vertices, cutouts.numVertices * 8 * sizeof(float));
            const UINT cutoutStride = 8 * sizeof(float);
            mContext->IASetVertexBuffers(0, 1, mModernCutoutVb.GetAddressOf(), &cutoutStride, &offset);
            mContext->IASetInputLayout(mModernCutoutLayout.Get());
            mContext->VSSetShader(mModernCutoutVs.Get(), nullptr, 0);
            mContext->PSSetShader(mModernCutoutPs.Get(), nullptr, 0);
            for (int c = 0; c < 2; c++) {
                D3D11_VIEWPORT vp = { (float)(c * size), 0.0f, (float)size, (float)size, 0.0f, 1.0f };
                mContext->RSSetViewports(1, &vp);
                ModernUpdateBuffer(mModernShadowCb.Get(), &render[c], sizeof(ModernShadowCB));
                UINT first = 0;
                for (size_t b = 0; b < cutouts.numBatches; b++) {
                    const ModernCutoutBatch& batch = cutouts.batches[b];
                    // The list is one frame old: its texture may be gone
                    if (batch.textureId < mTextures.size() && mTextures[batch.textureId].resource_view != nullptr) {
                        const TextureData& texture = mTextures[batch.textureId];
                        ID3D11SamplerState* sampler =
                            texture.sampler_state != nullptr ? texture.sampler_state.Get() : mModernLinearClamp.Get();
                        mContext->PSSetShaderResources(0, 1, texture.resource_view.GetAddressOf());
                        mContext->PSSetSamplers(0, 1, &sampler);
                        mContext->Draw(batch.numVertices, first);
                    }
                    first += batch.numVertices;
                }
            }
        }
        ModernRestoreTarget();

        cb.shadowParams[0] = 1.0f;
        cb.shadowParams[1] = 1.0f / size;
        cb.shadowParams[2] = offsets[0];
        cb.shadowParams[3] = offsets[1];
    }

    // Procedural sky behind everything the game draws (it replaces the original skybox, which is skipped)
    if (params.sky[0] > 0.5f) {
        ModernDrawSky(params);
    }

    // Sky colours reflected by water, and the water surfaces near the camera
    const SkyColors sky = ComputeSkyColors(params);
    for (int i = 0; i < 3; i++) {
        cb.skyZenith[i] = sky.zenith[i];
        cb.skyHorizon[i] = sky.horizon[i];
    }
    cb.skyZenith[3] = sky.day;
    memcpy(cb.water, params.water, sizeof(cb.water));
    memcpy(cb.waterY, params.waterY, sizeof(cb.waterY));
    memcpy(cb.waterInfo, params.waterInfo, sizeof(cb.waterInfo));
    memcpy(cb.pointPos, params.pointPos, sizeof(cb.pointPos));
    memcpy(cb.pointColor, params.pointColor, sizeof(cb.pointColor));
    memcpy(cb.pointInfo, params.pointInfo, sizeof(cb.pointInfo));
    memcpy(cb.debug, params.debug, sizeof(cb.debug));
    memcpy(cb.gameLight, params.gameLight, sizeof(cb.gameLight));

    ModernUpdateBuffer(mModernWorldCb.Get(), &cb, sizeof(cb));
    ModernResetStateCache();
    if (shadows) {
        mContext->PSSetShaderResources(6, 1, mModernShadowSrv.GetAddressOf());
    }
    mContext->PSSetSamplers(6, 1, mModernShadowSampler.GetAddressOf());
}

void GfxRenderingAPIDX11::ModernEndWorld(const ModernSceneParams& params, const ModernViewInfo& view) {
    if (!mModernReady) {
        return;
    }
    ID3D11ShaderResourceView* nullSrvs[7] = {};
    mContext->PSSetShaderResources(0, 7, nullSrvs);

    const float aoStrength = std::clamp(params.post[0], 0.0f, 1.0f);
    const float bloomIntensity = std::clamp(params.post[1], 0.0f, 2.0f);
    const float gradeAmount = std::clamp(params.post[2], 0.0f, 1.0f);
    const float sharpen = std::clamp(params.post[3], 0.0f, 1.0f);
    const float vignette = std::clamp(params.extra[1], 0.0f, 2.0f);
    FramebufferDX11& fb = mFrameBuffers[mCurrentFramebuffer];
    TextureData& fbTex = mTextures[fb.texture_id];
    const bool doPrerender = view.prerender[2] > view.prerender[0] + 0.01f && view.prerender[3] > view.prerender[1];
    const bool doExposure = params.atmosphere[2] > 0.0f;
    // Depth of field needs real depth: not on pre-rendered pictures
    const bool doDof = params.cinema[0] > 0.0f && fb.depth_stencil_srv != nullptr && !doPrerender;
    if (!view.valid || fb.render_target_view == nullptr || fbTex.texture == nullptr ||
        (aoStrength <= 0.0f && bloomIntensity <= 0.0f && gradeAmount <= 0.0f && sharpen <= 0.0f &&
         params.reflect[0] <= 0.0f && params.reflect[1] <= 0.0f && params.atmosphere[0] <= 0.0f && !doExposure &&
         !doPrerender && !doDof && vignette <= 0.0f)) {
        ModernResetStateCache();
        return;
    }

    // Copy of the frame so far (resolved): the source of every pass, the result goes back into the frame
    D3D11_TEXTURE2D_DESC srcDesc;
    fbTex.texture->GetDesc(&srcDesc);
    const uint32_t width = srcDesc.Width;
    const uint32_t height = srcDesc.Height;
    const bool msaa = srcDesc.SampleDesc.Count > 1;
    const bool hasDepth = fb.depth_stencil_srv != nullptr;
    ModernEnsureTarget(mModernScene, width, height, srcDesc.Format);
    if (msaa) {
        mContext->ResolveSubresource(mModernScene.texture.Get(), 0, fbTex.texture.Get(), 0, srcDesc.Format);
    } else {
        mContext->CopyResource(mModernScene.texture.Get(), fbTex.texture.Get());
    }

    ModernPostCB cb = {};
    float clip[16];
    for (int i = 0; i < 4; i++) {
        clip[0 * 4 + i] = view.viewProj[i][0] * view.aspectScale;
        clip[1 * 4 + i] = view.viewProj[i][1];
        clip[2 * 4 + i] = (view.viewProj[i][2] + view.viewProj[i][3]) * 0.5f; // depth range 0..1
        clip[3 * 4 + i] = view.viewProj[i][3];
    }
    float inv[16];
    if (!Invert4x4(clip, inv)) {
        ModernRestoreTarget();
        ModernResetStateCache();
        return;
    }
    memcpy(cb.clipRow, clip, sizeof(clip));
    memcpy(cb.invRow, inv, sizeof(inv));
    cb.viewport[0] = (float)view.viewport[0];
    cb.viewport[1] = (float)((int)height - view.viewport[1] - view.viewport[3]);
    cb.viewport[2] = (float)std::max(view.viewport[2], 1);
    cb.viewport[3] = (float)std::max(view.viewport[3], 1);
    cb.target[0] = (float)width;
    cb.target[1] = (float)height;
    cb.target[2] = 1.0f / width;
    cb.target[3] = 1.0f / height;
    memcpy(cb.eye, params.eye, sizeof(cb.eye));
    const bool doAo = aoStrength > 0.0f && hasDepth;
    const uint32_t aoWidth = (width + 1) / 2;
    const uint32_t aoHeight = (height + 1) / 2;
    cb.ao[0] = doAo ? aoStrength : 0.0f;
    cb.ao[1] = std::max(params.extra[2], 1.0f);
    cb.ao[2] = std::max(params.extra[3], 1.0f) * 0.5f;
    cb.ao[3] = std::max(params.extra[3], 1.0f);
    cb.bloom[0] = params.sunDir[3] < 0.5f ? 0.62f : 0.75f;
    cb.bloom[1] = 0.25f;
    cb.bloom[2] = bloomIntensity;
    cb.grade[0] = gradeAmount;
    cb.grade[1] = 0.22f;
    cb.grade[2] = 0.5f;
    cb.grade[3] = vignette;
    cb.misc[0] = sharpen;
    cb.misc[1] = (float)aoWidth;
    cb.misc[2] = (float)aoHeight;
    const bool doReflect = hasDepth && (params.reflect[0] > 0.0f || params.reflect[1] > 0.0f);
    cb.ssr[0] = doReflect ? std::clamp(params.reflect[0], 0.0f, 1.0f) : 0.0f;
    cb.ssr[1] = doReflect ? std::clamp(params.reflect[1], 0.0f, 1.0f) : 0.0f;
    cb.ssr[2] = (float)aoWidth;
    cb.ssr[3] = (float)aoHeight;

    // Light shafts: outdoors towards the sun or moon when it faces the camera; indoors from the bright openings
    bool doShafts = false;
    const bool indoors = params.sunDir[3] < 0.5f;
    if (params.atmosphere[0] > 0.0f && hasDepth && indoors) {
        cb.shafts[0] = std::clamp(params.atmosphere[0], 0.0f, 1.0f);
        cb.shafts[1] = -10.0f; // centre of the bright openings, found on the GPU by the exposure pass
        cb.shafts[2] = 0.0f;
        cb.shafts[3] = 1.0f;
        for (int i = 0; i < 3; i++) {
            cb.shaftColor[i] = std::min(params.sunColor[i] * 0.6f + params.skyColor[i] * 0.5f + 0.15f, 1.0f);
        }
        cb.shaftColor[3] = params.atmosphere[3] > 0.0f ? params.atmosphere[3] : 0.65f;
        doShafts = true;
    } else if (params.atmosphere[0] > 0.0f && hasDepth) {
        float fwd[3] = { params.at[0] - params.eye[0], params.at[1] - params.eye[1], params.at[2] - params.eye[2] };
        Normalize3(fwd);
        const float* dir = params.sunDir;
        const float facing = fwd[0] * dir[0] + fwd[1] * dir[1] + fwd[2] * dir[2];
        const float farDist = 20000.0f;
        const float lp[4] = { params.eye[0] + dir[0] * farDist, params.eye[1] + dir[1] * farDist,
                              params.eye[2] + dir[2] * farDist, 1.0f };
        float lc[4];
        for (int r = 0; r < 4; r++) {
            lc[r] = clip[r * 4 + 0] * lp[0] + clip[r * 4 + 1] * lp[1] + clip[r * 4 + 2] * lp[2] + clip[r * 4 + 3];
        }
        const float visibility = Smoothstep(0.05f, 0.6f, facing);
        if (lc[3] > 1e-3f && visibility > 0.0f) {
            const float nx = lc[0] / lc[3];
            const float ny = lc[1] / lc[3];
            const float px = cb.viewport[0] + (nx * 0.5f + 0.5f) * cb.viewport[2];
            const float py = cb.viewport[1] + (0.5f - ny * 0.5f) * cb.viewport[3];
            cb.shafts[0] = std::clamp(params.atmosphere[0], 0.0f, 1.0f);
            cb.shafts[1] = std::clamp(px / width, -1.0f, 2.0f);
            cb.shafts[2] = std::clamp(py / height, -1.0f, 2.0f);
            cb.shafts[3] = visibility;
            float colorMax = 0.0f;
            for (int i = 0; i < 3; i++) {
                cb.shaftColor[i] = params.sunColor[i] * 0.85f + params.skyColor[i] * 0.25f;
                colorMax = std::max(colorMax, cb.shaftColor[i]);
            }
            for (int i = 0; i < 3 && colorMax > 1.0f; i++) {
                cb.shaftColor[i] /= colorMax;
            }
            cb.shaftColor[3] = params.atmosphere[3] > 0.0f ? params.atmosphere[3] : 2.0f;
            doShafts = true;
        }
    }
    // Eye adaptation: eased over about half a second (time of the animation clock)
    if (doExposure) {
        const float now = AnimationTime();
        const float dt = mModernExposureTime < 0.0f ? 1.0f : std::clamp(now - mModernExposureTime, 0.0f, 0.25f);
        mModernExposureTime = now;
        cb.exposure[0] = 0.3f;
        cb.exposure[1] = 0.92f;
        cb.exposure[2] = 1.65f;
        cb.exposure[3] = 1.0f - std::exp(-dt * 1.8f);
    }
    if (doPrerender) {
        memcpy(cb.prerender, view.prerender, sizeof(cb.prerender));
    }
    if (doDof) {
        cb.dof[0] = std::clamp(params.cinema[0], 0.0f, 1.0f);
        cb.dof[1] = std::max(params.cinema[1], 0.0f);
    }
    ModernUpdateBuffer(mModernPostCb.Get(), &cb, sizeof(cb));

    // Shared state of the full-screen passes; the depth buffer is unbound so it can be read
    mContext->OMSetRenderTargets(0, nullptr, nullptr);
    mContext->IASetInputLayout(nullptr);
    mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    mContext->VSSetShader(mModernFullscreenVs.Get(), nullptr, 0);
    mContext->RSSetState(mModernPostRs.Get());
    mContext->OMSetDepthStencilState(mModernPostDss.Get(), 0);
    ID3D11Buffer* cbs[2] = { mModernPostCb.Get(), mModernPassCb.Get() };
    mContext->PSSetConstantBuffers(0, 2, cbs);
    ID3D11SamplerState* samplers[2] = { mModernLinearClamp.Get(), mModernPointClamp.Get() };
    mContext->PSSetSamplers(0, 2, samplers);

    ID3D11ShaderResourceView* depthSrv = hasDepth ? fb.depth_stencil_srv.Get() : nullptr;
    auto bind = [this](ID3D11ShaderResourceView* scene, ID3D11ShaderResourceView* depth,
                       ID3D11ShaderResourceView* aux, ID3D11ShaderResourceView* src) {
        ID3D11ShaderResourceView* srvs[4] = { scene, depth, aux, src };
        mContext->PSSetShaderResources(0, 4, srvs);
    };
    auto unbind = [&bind]() { bind(nullptr, nullptr, nullptr, nullptr); };
    auto pass = [this](float tx, float ty, float sx, float sy, float weight) {
        ModernPassCB p = { { tx, ty, sx, sy }, { weight, 0.0f, 0.0f, 0.0f } };
        ModernUpdateBuffer(mModernPassCb.Get(), &p, sizeof(p));
    };
    auto setTarget = [this](ModernTarget& t) {
        mContext->OMSetRenderTargets(1, t.rtv.GetAddressOf(), nullptr);
        D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)t.width, (float)t.height, 0.0f, 1.0f };
        mContext->RSSetViewports(1, &vp);
    };

    if (doAo) {
        ModernEnsureTarget(mModernAo[0], aoWidth, aoHeight, DXGI_FORMAT_R16G16_FLOAT);
        ModernEnsureTarget(mModernAo[1], aoWidth, aoHeight, DXGI_FORMAT_R16G16_FLOAT);
        setTarget(mModernAo[0]);
        bind(nullptr, depthSrv, nullptr, nullptr);
        ModernFullscreenPass(mModernAoPs[msaa ? 1 : 0].Get(), nullptr, mModernBlendOpaque.Get());
        unbind();
        // Depth-aware blur, horizontal then vertical
        setTarget(mModernAo[1]);
        pass(1.0f / aoWidth, 1.0f / aoHeight, 1.0f / aoWidth, 0.0f, 1.0f);
        bind(nullptr, nullptr, nullptr, mModernAo[0].srv.Get());
        ModernFullscreenPass(mModernAoBlurPs.Get(), nullptr, mModernBlendOpaque.Get());
        unbind();
        setTarget(mModernAo[0]);
        pass(1.0f / aoWidth, 1.0f / aoHeight, 0.0f, 1.0f / aoHeight, 1.0f);
        bind(nullptr, nullptr, nullptr, mModernAo[1].srv.Get());
        ModernFullscreenPass(mModernAoBlurPs.Get(), nullptr, mModernBlendOpaque.Get());
        unbind();
    }

    if (bloomIntensity > 0.0f) {
        uint32_t bw[kBloomLevels], bh[kBloomLevels];
        for (int i = 0; i < kBloomLevels; i++) {
            bw[i] = std::max(width >> (i + 1), 1u);
            bh[i] = std::max(height >> (i + 1), 1u);
            ModernEnsureTarget(mModernBloom[i], bw[i], bh[i], DXGI_FORMAT_R16G16B16A16_FLOAT);
        }
        setTarget(mModernBloom[0]);
        pass(1.0f / width, 1.0f / height, 0.0f, 0.0f, 1.0f);
        bind(mModernScene.srv.Get(), nullptr, nullptr, nullptr);
        ModernFullscreenPass(mModernPrefilterPs.Get(), nullptr, mModernBlendOpaque.Get());
        unbind();
        for (int i = 1; i < kBloomLevels; i++) {
            setTarget(mModernBloom[i]);
            pass(1.0f / bw[i - 1], 1.0f / bh[i - 1], 0.0f, 0.0f, 1.0f);
            bind(nullptr, nullptr, nullptr, mModernBloom[i - 1].srv.Get());
            ModernFullscreenPass(mModernDownPs.Get(), nullptr, mModernBlendOpaque.Get());
            unbind();
        }
        for (int i = kBloomLevels - 1; i > 0; i--) {
            setTarget(mModernBloom[i - 1]);
            pass(1.0f / bw[i], 1.0f / bh[i], 0.0f, 0.0f, 1.0f);
            bind(nullptr, nullptr, nullptr, mModernBloom[i].srv.Get());
            ModernFullscreenPass(mModernUpPs.Get(), nullptr, mModernBlendAdd.Get());
            unbind();
        }
    }

    // Blurred copies of the frame (half to 1/32 size): picture beside pre-rendered backgrounds, eye adaptation, depth
    // of field
    if (doPrerender || doExposure || (doShafts && indoors) || doDof) {
        uint32_t srcW = width, srcH = height;
        ID3D11ShaderResourceView* srcSrv = mModernScene.srv.Get();
        for (int i = 0; i < 5; i++) {
            const uint32_t w = std::max(srcW >> 1, 1u);
            const uint32_t h = std::max(srcH >> 1, 1u);
            ModernEnsureTarget(mModernBlur[i], w, h, DXGI_FORMAT_R16G16B16A16_FLOAT);
            setTarget(mModernBlur[i]);
            pass(1.0f / srcW, 1.0f / srcH, 0.0f, 0.0f, 1.0f);
            bind(nullptr, nullptr, nullptr, srcSrv);
            ModernFullscreenPass(mModernDownPs.Get(), nullptr, mModernBlendOpaque.Get());
            unbind();
            srcSrv = mModernBlur[i].srv.Get();
            srcW = w;
            srcH = h;
        }
    }
    if (doExposure || (doShafts && indoors)) {
        for (int i = 0; i < 2; i++) {
            const bool fresh = mModernExposure[i].texture == nullptr;
            ModernEnsureTarget(mModernExposure[i], 2, 1, DXGI_FORMAT_R16G16B16A16_FLOAT);
            if (fresh) {
                const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                mContext->ClearRenderTargetView(mModernExposure[i].rtv.Get(), zero);
            }
        }
        const int next = mModernExposureIndex ^ 1;
        setTarget(mModernExposure[next]);
        bind(nullptr, nullptr, mModernExposure[mModernExposureIndex].srv.Get(), mModernBlur[4].srv.Get());
        ModernFullscreenPass(mModernExposurePs.Get(), nullptr, mModernBlendOpaque.Get());
        unbind();
        mModernExposureIndex = next;
    }
    if (doShafts) {
        ModernEnsureTarget(mModernShafts, std::max(width / 4, 1u), std::max(height / 4, 1u),
                           DXGI_FORMAT_R16_FLOAT);
        setTarget(mModernShafts);
        bind(mModernScene.srv.Get(), depthSrv, indoors ? mModernExposure[mModernExposureIndex].srv.Get() : nullptr,
             nullptr);
        ModernFullscreenPass(mModernShaftsPs[msaa ? 1 : 0].Get(), nullptr, mModernBlendOpaque.Get());
        unbind();
    }

    if (doReflect) {
        ModernEnsureTarget(mModernReflect, aoWidth, aoHeight, DXGI_FORMAT_R16G16B16A16_FLOAT);
        setTarget(mModernReflect);
        bind(mModernScene.srv.Get(), depthSrv, nullptr, nullptr);
        ModernFullscreenPass(mModernReflectPs[msaa ? 1 : 0].Get(), nullptr, mModernBlendOpaque.Get());
        unbind();
    }

    // Composite back into the frame
    mContext->OMSetRenderTargets(1, fb.render_target_view.GetAddressOf(), nullptr);
    D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)width, (float)height, 0.0f, 1.0f };
    mContext->RSSetViewports(1, &vp);
    bind(mModernScene.srv.Get(), depthSrv, doAo ? mModernAo[0].srv.Get() : nullptr,
         bloomIntensity > 0.0f ? mModernBloom[0].srv.Get() : nullptr);
    ID3D11ShaderResourceView* extraSrvs[6] = {
        doReflect ? mModernReflect.srv.Get() : nullptr,
        doPrerender ? mModernBlur[3].srv.Get() : nullptr,
        doExposure ? mModernExposure[mModernExposureIndex].srv.Get() : nullptr,
        doShafts ? mModernShafts.srv.Get() : nullptr,
        doDof ? mModernBlur[1].srv.Get() : nullptr,
        doDof ? mModernBlur[2].srv.Get() : nullptr,
    };
    mContext->PSSetShaderResources(4, 6, extraSrvs);
    ModernFullscreenPass(mModernCompositePs[msaa ? 1 : 0].Get(), nullptr, mModernBlendOpaque.Get());
    unbind();
    ID3D11ShaderResourceView* noSrvs[6] = {};
    mContext->PSSetShaderResources(4, 6, noSrvs);

    ModernRestoreTarget();
    ModernResetStateCache();
}

} // namespace Fast

#endif
