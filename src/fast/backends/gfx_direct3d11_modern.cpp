#ifdef ENABLE_DX11

// Modern renderer for the Direct3D 11 backend (see fast/modern_render.h):
// - sun shadow map: two orthographic cascades rendered from the world triangles of the previous pass;
// - per-pixel lighting: done by the world shaders (o_modern in default.shader.hlsl) with the constants set here;
// - screen-space effects at the end of the world pass: ambient occlusion, bloom, sharpening and colour grading.

#include <algorithm>
#include <cmath>
#include <cstring>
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
#include "spdlog/spdlog.h"

using Microsoft::WRL::ComPtr;

namespace Fast {

namespace {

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
};

struct ModernShadowCB {
    float rows[4][4];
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
};

struct ModernPassCB {
    float texel[4];
    float params[4];
};

constexpr int kBloomLevels = 5;

const char* kShadowShader = R"(
cbuffer ShadowCB : register(b0) {
    float4 rows[4];
};

float4 VSShadow(float3 pos : POSITION) : SV_Position {
    float4 p = float4(pos, 1.0);
    return float4(dot(rows[0], p), dot(rows[1], p), dot(rows[2], p), 1.0);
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

float3 Grade(float3 c, float2 uv) {
    float amount = grade.x;
    float3 s = c * c * (3.0 - 2.0 * c);
    c = lerp(c, s, grade.z * amount);
    float l = dot(c, float3(0.2126, 0.7152, 0.0722));
    float sat = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
    c = lerp(float3(l, l, l), c, 1.0 + grade.y * amount * (1.0 - sat));
    float3 tint = lerp(float3(0.95, 0.98, 1.05), float3(1.04, 1.0, 0.94), smoothstep(0.15, 0.85, l));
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

float4 PSComposite(VSOut i) : SV_Target {
    int2 p = int2(i.pos.xy);
    float3 c = SceneAt(p);
    if (misc.x > 0.0) {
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
    if (d < 0.99999 && ao.x > 0.0) {
        float dist = length(WorldPos(p + 0.5, d) - eye.xyz);
        float fade = 1.0 - smoothstep(ao.z, ao.w, dist);
        c *= lerp(1.0, AoAt(i.uv, dist), ao.x * fade);
    }
    if (bloom.z > 0.0) {
        c += g_src.SampleLevel(g_linear, i.uv, 0).rgb * bloom.z;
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

ComPtr<ID3DBlob> GfxRenderingAPIDX11::ModernCompile(const char* source, const char* entry, const char* target,
                                                    bool msaa) {
    const D3D_SHADER_MACRO macros[] = { { "MODERN_MSAA", msaa ? "1" : "0" }, { nullptr, nullptr } };
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    HRESULT hr = mD3dCompile(source, strlen(source), nullptr, macros, nullptr, entry, target,
                             D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, blob.GetAddressOf(), errors.GetAddressOf());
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
        !makeCb(sizeof(ModernPostCB), mModernPostCb) || !makeCb(sizeof(ModernPassCB), mModernPassCb)) {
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
    rs.SlopeScaledDepthBias = 2.0f;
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

void GfxRenderingAPIDX11::ModernBeginWorld(const ModernSceneParams& params, const float* casters,
                                           size_t numCasters) {
    if (!ModernInit()) {
        return;
    }

    ModernWorldCB cb = {};
    memcpy(cb.sunDir, params.sunDir, sizeof(cb.sunDir));
    memcpy(cb.sunColor, params.sunColor, sizeof(cb.sunColor));
    memcpy(cb.skyColor, params.skyColor, sizeof(cb.skyColor));
    memcpy(cb.groundColor, params.groundColor, sizeof(cb.groundColor));
    memcpy(cb.eye, params.eye, sizeof(cb.eye));
    memcpy(cb.lighting, params.lighting, sizeof(cb.lighting));

    float L[3] = { params.sunDir[0], params.sunDir[1], params.sunDir[2] };
    Normalize3(L);
    const int quality = std::clamp((int)std::lround(params.extra[0]), 0, 2);
    const bool shadows = quality > 0 && numCasters > 0 && L[1] > 0.08f && params.sunColor[3] > 0.0f;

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
            // Same mapping to the atlas: u in [0.5c, 0.5c + 0.5], v top-down
            SetRow(cb.shadowRow[c * 3 + 0], r, 0.25f / R, -cx * 0.25f / R + 0.25f + 0.5f * c);
            SetRow(cb.shadowRow[c * 3 + 1], u, -0.5f / R, cy * 0.5f / R + 0.5f);
            memcpy(cb.shadowRow[c * 3 + 2], render[c].rows[2], sizeof(float) * 4);
            offsets[c] = texelWorld * 1.5f;
        }

        const size_t vertices = numCasters * 3;
        if (vertices > mModernShadowVbVertices) {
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
        ModernRestoreTarget();

        cb.shadowParams[0] = 1.0f;
        cb.shadowParams[1] = 1.0f / size;
        cb.shadowParams[2] = offsets[0];
        cb.shadowParams[3] = offsets[1];
    }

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
    if (!view.valid || fb.render_target_view == nullptr || fbTex.texture == nullptr ||
        (aoStrength <= 0.0f && bloomIntensity <= 0.0f && gradeAmount <= 0.0f && sharpen <= 0.0f &&
         vignette <= 0.0f)) {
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
    cb.ao[2] = std::max(params.extra[3], 100.0f) * 0.5f;
    cb.ao[3] = std::max(params.extra[3], 100.0f);
    cb.bloom[0] = 0.62f;
    cb.bloom[1] = 0.25f;
    cb.bloom[2] = bloomIntensity;
    cb.grade[0] = gradeAmount;
    cb.grade[1] = 0.35f;
    cb.grade[2] = 0.5f;
    cb.grade[3] = vignette;
    cb.misc[0] = sharpen;
    cb.misc[1] = (float)aoWidth;
    cb.misc[2] = (float)aoHeight;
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

    // Composite back into the frame
    mContext->OMSetRenderTargets(1, fb.render_target_view.GetAddressOf(), nullptr);
    D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)width, (float)height, 0.0f, 1.0f };
    mContext->RSSetViewports(1, &vp);
    bind(mModernScene.srv.Get(), depthSrv, doAo ? mModernAo[0].srv.Get() : nullptr,
         bloomIntensity > 0.0f ? mModernBloom[0].srv.Get() : nullptr);
    ModernFullscreenPass(mModernCompositePs[msaa ? 1 : 0].Get(), nullptr, mModernBlendOpaque.Get());
    unbind();

    ModernRestoreTarget();
    ModernResetStateCache();
}

} // namespace Fast

#endif
