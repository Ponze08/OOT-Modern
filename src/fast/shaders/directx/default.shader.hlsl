@prism(type='hlsl', name='Fast3D HLSL Shader', version='1.0.0', description='Ported shader to prism', author='Emill & Prism Team')

@if(o_root_signature)
    @if(o_textures[0])
        #define RS "RootFlags(ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT | DENY_VERTEX_SHADER_ROOT_ACCESS), CBV(b0, visibility = SHADER_VISIBILITY_PIXEL), DescriptorTable(SRV(t0), visibility = SHADER_VISIBILITY_PIXEL), DescriptorTable(Sampler(s0), visibility = SHADER_VISIBILITY_PIXEL)"
    @end
    @if(o_textures[1])
        #define RS "RootFlags(ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT | DENY_VERTEX_SHADER_ROOT_ACCESS), CBV(b0, visibility = SHADER_VISIBILITY_PIXEL), DescriptorTable(SRV(t1), visibility = SHADER_VISIBILITY_PIXEL), DescriptorTable(Sampler(s1), visibility = SHADER_VISIBILITY_PIXEL)"
    @end
@end

struct PSInput {
    float4 position : SV_POSITION;
@for(i in 0..2)
    @if(o_textures[i])
        float2 uv@{i} : TEXCOORD@{i};
        @{update_floats(2)}
        @for(j in 0..2)
            @if(o_clamp[i][j])
                @if(j == 0)
                    float texClampS@{i} : TEXCLAMPS@{i};
                @else
                    float texClampT@{i} : TEXCLAMPT@{i};
                @end
                @{update_floats(1)}
            @end
        @end
    @end
@end

@if(o_fog)
float4 fog : FOG;
@{update_floats(4)}
@end
@if(o_grayscale)
float4 grayscale : GRAYSCALE;
@{update_floats(4)}
@end

@for(i in 0..o_inputs)
    @if(o_alpha)
        float4 input@{i + 1} : INPUT@{i};
        @{update_floats(4)}
    @else
        float3 input@{i + 1} : INPUT@{i};
        @{update_floats(3)}
    @end
@end
@if(o_modern)
    float3 worldPos : MODERNPOS; // from the camera: small numbers, whose differences between pixels stay exact
    @{update_floats(3)}
    float4 worldNormal : MODERNNRM;
    @{update_floats(4)}
@end
};

@if(o_textures[0]) 
    Texture2D g_texture0 : register(t0);
    SamplerState g_sampler0 : register(s0);
@end
@if(o_textures[1]) 
    Texture2D g_texture1 : register(t1);
    SamplerState g_sampler1 : register(s1);
@end

@if(o_masks[0]) Texture2D g_textureMask0 : register(t2);
@if(o_masks[1]) Texture2D g_textureMask1 : register(t3);

@if(o_blend[0]) Texture2D g_textureBlend0 : register(t4);
@if(o_blend[1]) Texture2D g_textureBlend1 : register(t5);

cbuffer PerFrameCB : register(b0) {
    uint noise_frame;
    float noise_scale;
}

float random(in float3 value) {
    float random = dot(value, float3(12.9898, 78.233, 37.719));
    return frac(sin(random) * 143758.5453);
}

// 3 point texture filtering
// Original author: ArthurCarvalho
// Based on GLSL implementation by twinaphex, mupen64plus-libretro project.

@if((o_three_point_filtering || o_modern || o_ui_sharp) && (o_textures[0] || o_textures[1]))
cbuffer PerDrawCB : register(b1) {
    struct {
        uint width;
        uint height;
        bool linear_filtering;
        uint flags; // 1: cut-out art with crisp alpha edges; bits 8-15: redrawn picture, times the original size
    } textures[2];
}
@end

@if((o_modern || o_ui_sharp) && (o_textures[0] || o_textures[1]))
// Magnified textures are reconstructed with a Catmull-Rom filter (sharper than bilinear, smooth cut-out edges);
// minified ones keep the mipmapped, anisotropic sampling
float4 ModernSampleSharp(Texture2D tex, SamplerState smp, float2 uv, bool linearFilter) {
    float4 regular = tex.Sample(smp, uv);
    uint w, h;
    tex.GetDimensions(w, h);
    float2 size = float2(w, h);
    float2 footprint = max(abs(ddx(uv * size)), abs(ddy(uv * size)));
    float texelsPerPixel = max(footprint.x, footprint.y);
    if (!linearFilter || texelsPerPixel > 0.9) {
        return regular;
    }
    float2 samplePos = uv * size;
    float2 tp1 = floor(samplePos - 0.5) + 0.5;
    float2 f = samplePos - tp1;
    float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    float2 w3 = f * f * (-0.5 + 0.5 * f);
    float2 w12 = w1 + w2;
    float2 tp0 = (tp1 - 1.0) / size;
    float2 tp3 = (tp1 + 2.0) / size;
    float2 tp12 = (tp1 + w2 / w12) / size;
    float4 r = tex.SampleLevel(smp, float2(tp0.x, tp0.y), 0) * w0.x * w0.y;
    r += tex.SampleLevel(smp, float2(tp12.x, tp0.y), 0) * w12.x * w0.y;
    r += tex.SampleLevel(smp, float2(tp3.x, tp0.y), 0) * w3.x * w0.y;
    r += tex.SampleLevel(smp, float2(tp0.x, tp12.y), 0) * w0.x * w12.y;
    r += tex.SampleLevel(smp, float2(tp12.x, tp12.y), 0) * w12.x * w12.y;
    r += tex.SampleLevel(smp, float2(tp3.x, tp12.y), 0) * w3.x * w12.y;
    r += tex.SampleLevel(smp, float2(tp0.x, tp3.y), 0) * w0.x * w3.y;
    r += tex.SampleLevel(smp, float2(tp12.x, tp3.y), 0) * w12.x * w3.y;
    r += tex.SampleLevel(smp, float2(tp3.x, tp3.y), 0) * w3.x * w3.y;
    return lerp(saturate(r), regular, smoothstep(0.6, 0.9, texelsPerPixel));
}
@end

@if(o_ui_sharp && (o_textures[0] || o_textures[1]))
// Cut-out art (logos, icons, letters) enlarged several times: the alpha edge is re-sharpened to about one screen
// pixel, like a distance-field font, instead of a soft or stair-stepped border.
float4 UiCrispAlpha(float4 c, Texture2D tex, float2 uv) {
    uint w, h;
    tex.GetDimensions(w, h);
    float2 fp = max(abs(ddx(uv * float2(w, h))), abs(ddy(uv * float2(w, h))));
    float pixelsPerTexel = 1.0 / max(max(fp.x, fp.y), 0.0001);
    float k = clamp(pixelsPerTexel * 0.6, 1.0, 8.0);
    c.a = saturate((c.a - 0.5) * k + 0.5);
    return c;
}
@end

@if(o_three_point_filtering && (o_textures[0] || o_textures[1]))

#define TEX_OFFSET(tex, tSampler, texCoord, off, texSize) tex.Sample(tSampler, texCoord - off / texSize)

float4 tex2D3PointFilter(in Texture2D tex, in SamplerState tSampler, in float2 texCoord, in float2 texSize) {
    float2 offset = frac(texCoord * texSize - float2(0.5, 0.5));
    offset -= step(1.0, offset.x + offset.y);
    float4 c0 = TEX_OFFSET(tex, tSampler, texCoord, offset, texSize);
    float4 c1 = TEX_OFFSET(tex, tSampler, texCoord, float2(offset.x - sign(offset.x), offset.y), texSize);
    float4 c2 = TEX_OFFSET(tex, tSampler, texCoord, float2(offset.x, offset.y - sign(offset.y)), texSize);
    return c0 + abs(offset.x)*(c1-c0) + abs(offset.y)*(c2-c0);
}
@end

@if(o_prim_depth)
cbuffer PerPrimDepthCB : register(b2) {
    float prim_depth;
    float3 _pad; // pad to 16-byte cbuffer alignment
}
@end

@if(o_modern)
// Modern renderer: scene lighting set by the game for the world pass (fast/modern_render.h)
cbuffer ModernCB : register(b3) {
    float4 m_sunDir;       // xyz towards the key light, w outdoors
    float4 m_sunColor;     // rgb, a shadow darkness
    float4 m_skyColor;
    float4 m_groundColor;
    float4 m_eye;          // xyz camera, w time
    float4 m_lighting;     // x strength, y relief, z specular, w rim
    float4 m_shadowRow[6]; // world -> shadow atlas (u, v, depth) for the near and far cascade
    float4 m_shadowParams; // x enabled, y texel (v), z/w normal offset near/far
    float4 m_skyZenith;    // sky colours reflected by water; w daylight
    float4 m_skyHorizon;
    float4 m_water[16];    // water surfaces of the scene near the camera: min x, min z, max x, max z
    float4 m_waterY[4];    // their heights
    float4 m_waterInfo;    // x count
    float4 m_pointPos[8];  // point lights (torches, fires): xyz, w radius
    float4 m_pointColor[8];
    float4 m_pointInfo;    // x count
    float4 m_debug;        // x: tint foliage (QA)
}

// View of the pass for the vertex shaders (wind sway of leaves)
cbuffer ModernViewCB : register(b4) {
    float4 mv_clipRow[4]; // world -> clip
    float4 mv_wind;       // x, z: wind direction; y: sway in world units; w: time
}

// Direction of the slope at a lattice point; integer hash: the same quality however large the coordinates get
float2 ModernGradient(int2 cell) {
    uint h = uint(cell.x) * 73856093u ^ uint(cell.y) * 19349663u;
    h = (h ^ (h >> 15)) * 0x2c1b3c6du;
    h = (h ^ (h >> 12)) * 0x297a2d39u;
    h ^= h >> 15;
    float a = (h & 0xFFFFu) * (6.2831853 / 65536.0);
    return float2(cos(a), sin(a));
}

// Smooth noise. x: value, about -0.7 to 0.7; yz: its slope
float3 ModernNoise(float2 p) {
    float2 i = floor(p);
    float2 f = p - i;
    int2 cell = int2(i);
    float2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float2 du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
    float2 ga = ModernGradient(cell);
    float2 gb = ModernGradient(cell + int2(1, 0));
    float2 gc = ModernGradient(cell + int2(0, 1));
    float2 gd = ModernGradient(cell + int2(1, 1));
    float va = dot(ga, f);
    float vb = dot(gb, f - float2(1.0, 0.0));
    float vc = dot(gc, f - float2(0.0, 1.0));
    float vd = dot(gd, f - float2(1.0, 1.0));
    float cross4 = va - vb - vc + vd;
    float2 slope = ga + u.x * (gb - ga) + u.y * (gc - ga) + u.x * u.y * (ga - gb - gc + gd) +
                   du * (u.yx * cross4 + float2(vb, vc) - va);
    return float3(va + u.x * (vb - va) + u.y * (vc - va) + u.x * u.y * cross4, slope);
}

Texture2D<float> g_shadowMap : register(t6);
SamplerComparisonState g_shadowSampler : register(s6);

// A surface that the light only grazes is many units deeper one shadow texel further: the samples around the point are
// compared with the plane of the surface (depth per unit of the map along u and v). With the depth of the point alone,
// walls along the light put themselves in shadow in a fine weave.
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

// thin: 1 for tree leaves and falling water, which pass on the light that reaches their other side, and for
// characters (ModernActorShadow)
float ModernShadow(float3 P, float3 faceN, float thin) {
    if (m_shadowParams.x < 0.5) {
        return 1.0;
    }
    // The side turned away from the light is in the shadow of the surface itself. The map cannot tell (both sides lie
    // at the same depth) and the normals of the models may say otherwise: hillsides have soft ones that point upwards.
    float facing = dot(faceN, m_sunDir.xyz);
    float own = lerp(smoothstep(0.0, 0.12, facing), 1.0, thin);
    if (own <= 0.0) {
        return 0.0;
    }
    faceN = facing < 0.0 ? -faceN : faceN;
    float2 texel = float2(m_shadowParams.y * 0.5, m_shadowParams.y);
    float4 p0 = float4(P + faceN * m_shadowParams.z, 1.0);
    float3 s0 = float3(dot(m_shadowRow[0], p0), dot(m_shadowRow[1], p0), dot(m_shadowRow[2], p0));
    float e0 = max(abs(s0.x * 4.0 - 1.0), abs(s0.y * 2.0 - 1.0));
    float4 p1 = float4(P + faceN * m_shadowParams.w, 1.0);
    float3 s1 = float3(dot(m_shadowRow[3], p1), dot(m_shadowRow[4], p1), dot(m_shadowRow[5], p1));
    float e1 = max(abs(s1.x * 4.0 - 3.0), abs(s1.y * 2.0 - 1.0));
    float farShadow = 1.0;
    if (e1 < 0.97 && s1.z < 1.0) {
        float2 slope1 = ModernShadowSlope(faceN, m_shadowRow[3], m_shadowRow[4], m_shadowRow[5]);
        farShadow = lerp(ModernPcf(s1, texel, slope1), 1.0, smoothstep(0.8, 0.97, e1));
    }
    if (e0 < 0.95 && s0.z < 1.0) {
        float2 slope0 = ModernShadowSlope(faceN, m_shadowRow[0], m_shadowRow[1], m_shadowRow[2]);
        return lerp(ModernPcf(s0, texel, slope0), farShadow, smoothstep(0.8, 0.95, e0)) * own;
    }
    return farShadow * own;
}

// Characters are round shapes made of few flat faces. A face turned just out of the light would fall into the shadow of
// its neighbours as a whole and draw the triangles on arms and faces: near that limit the point is moved out towards
// the light, by about what separates the flat face from the lit side, and the smooth normal does the shading.
float ModernActorShadow(float3 P, float3 faceN, float3 smoothN) {
    float away = saturate(-dot(faceN, m_sunDir.xyz));
    return ModernShadow(P + m_sunDir.xyz * (2.0 + 24.0 * away), smoothN, 1.0);
}

// Translucent horizontal surfaces lying on one of the scene's water boxes are water
float ModernWaterMask(float3 P, float3 faceN) {
    if (abs(faceN.y) < 0.85) {
        return 0.0;
    }
    int count = (int)m_waterInfo.x;
    [loop] for (int i = 0; i < count; i++) {
        float4 b = m_water[i];
        float y = m_waterY[i >> 2][i & 3];
        if (P.x > b.x - 4.0 && P.x < b.z + 4.0 && P.z > b.y - 4.0 && P.z < b.w + 4.0 && abs(P.y - y) < 8.0) {
            return 1.0;
        }
    }
    return 0.0;
}

// Water: moving waves, Fresnel reflection of the sky and sun glints over the original water colour
float3 ModernWater(float3 base, inout float alpha, float3 P, float3 V) {
    float t = m_eye.w;
    float2 p = P.xz;
    // Each wave fades out once a pixel covers a good part of its wavelength, so distant water does not alias
    float fw = max(length(ddx(p)), length(ddy(p)));
    float2 g = float2(0.0, 0.0);
    g += float2(0.6, 0.8) * sin(dot(p, float2(0.6, 0.8)) * 0.045 + t * 1.1) * 0.05 * saturate(1.0 - fw * 0.045 * 1.5);
    g += float2(-0.7, 0.5) * sin(dot(p, float2(-0.7, 0.5)) * 0.07 + t * 1.6) * 0.035 * saturate(1.0 - fw * 0.07 * 1.5);
    g += float2(0.2, -0.9) * sin(dot(p, float2(0.2, -0.9)) * 0.16 + t * 2.3) * 0.022 * saturate(1.0 - fw * 0.16 * 1.5);
    g += float2(0.9, 0.1) * sin(dot(p, float2(0.9, 0.1)) * 0.33 + t * 3.1) * 0.014 * saturate(1.0 - fw * 0.33 * 1.5);
    g += float2(-0.3, -0.6) * sin(dot(p, float2(-0.3, -0.6)) * 0.61 + t * 4.3) * 0.009 * saturate(1.0 - fw * 0.61 * 1.5);
    float3 N = normalize(float3(-g.x, 1.0, -g.y));
    N = dot(N, V) < 0.0 ? -N : N;
    float F = 0.02 + 0.98 * pow(1.0 - saturate(dot(N, V)), 5.0);
    float3 R = reflect(-V, N);
    float3 sky = lerp(m_skyHorizon.rgb, m_skyZenith.rgb, pow(saturate(R.y), 0.5));
    float shadow = lerp(1.0, ModernShadow(P, float3(0.0, 1.0, 0.0), 0.0), m_sunColor.a);
    float rl = saturate(dot(R, m_sunDir.xyz));
    float glint = (pow(rl, 500.0) * 8.0 + pow(rl, 64.0) * 0.35) * shadow;
    float3 deep = base * float3(0.6, 0.8, 0.9);
    float3 c = lerp(deep, sky, saturate(F * 0.9 + 0.08)) + m_sunColor.rgb * glint;
    alpha = saturate(alpha + (1.0 - alpha) * saturate(F * 0.8 + 0.15) * smoothstep(0.03, 0.25, alpha));
    return c;
}

// base: the original colour (texture, vertex colour and combiner). Unlit (pre-lit) geometry gains sun, sky and
// shadows relative to an average lighting; lit geometry (characters) already has the game's vertex lighting, so
// only the difference made by shadows and surface relief is applied.
float3 ModernLight(float3 base, float3 P, float3 N, float3 Nv, float3 faceN, float3 V, bool lit, bool actor,
                   float foliage, float thin, float flow) {
    float3 L = m_sunDir.xyz;
    float ndl = dot(N, L);
    // Relief only tilts a surface: one turned away from the light does not catch it on its bumps
    float ndlSmooth = dot(Nv, L);
    ndl = lerp(ndlSmooth, ndl, smoothstep(-0.25, 0.1, ndlSmooth));
    // and in light that only grazes it the bumps stay gentle, instead of flipping between lit and unlit
    if (!actor) {
        float bump = ndl - ndlSmooth;
        ndl = ndlSmooth + bump / (1.0 + abs(bump) / (0.1 + 0.4 * saturate(ndlSmooth)));
    }
    // Leaves: softer wrap-around light
    ndl = lerp(ndl, ndl * 0.5 + 0.5, foliage * 0.6);
    // Falling water and foam spread the light that reaches them: no hard shadows across them
    float inLight = actor ? ModernActorShadow(P, faceN, Nv) : ModernShadow(P, faceN, thin);
    float shadow = lerp(1.0, inLight, m_sunColor.a * (1.0 - flow * 0.75));
    float3 sky = lerp(m_groundColor.rgb, m_skyColor.rgb, saturate(N.y * 0.5 + 0.5));
    float3 sun = m_sunColor.rgb;
    float3 lightNow = sky + sun * saturate(ndl) * shadow;
    float3 reference;
    if (lit) {
        reference = lerp(m_groundColor.rgb, m_skyColor.rgb, saturate(Nv.y * 0.5 + 0.5)) + sun * saturate(dot(Nv, L));
    } else {
        // Pre-lit scenery already carries its sky light: the reference uses the same sky term for this facing
        // (ground facing up no longer gets the full sky-over-ground boost on top of its baked brightness).
        float3 skyRef = lerp(m_groundColor.rgb, m_skyColor.rgb, saturate(faceN.y * 0.35 + 0.5));
        reference = skyRef + sun * 0.75;
    }
    float3 ratio = lightNow / max(reference, 0.04);
    // Characters keep the game's own shading: shadows darken them, nothing over-brightens them
    ratio = actor ? clamp(ratio, 0.5, 1.15) : ratio;
    if (!actor) {
        // Scenery already carries its own shading: facing away from the key light darkens it only as far as that
        // light is strong (full sun: down to 45%; dawn, dusk, moonlight, rooms: hardly), shadows still darken fully
        float3 lightOpen = sky + sun * saturate(ndl);
        float sunLuma = dot(sun, float3(0.2126, 0.7152, 0.0722));
        float openFloor = lerp(0.82, 0.45, saturate((sunLuma - 0.3) / 0.5));
        ratio = max(lightOpen / max(reference, 0.04), openFloor) * (lightNow / max(lightOpen, 0.04));
    }
    // Very light surfaces (pale sand, snow, marble) keep their texture instead of burning to white
    float baseLuma = dot(base, float3(0.299, 0.587, 0.114));
    ratio = min(ratio, 1.0 + 0.5 * saturate((0.9 - baseLuma) * 1.4));
    ratio = lerp(ratio, float3(1.0, 1.0, 1.0), flow * 0.5);
    float3 c = base * lerp(float3(1.0, 1.0, 1.0), ratio, m_lighting.x);

    float3 H = normalize(L + V);
    float spec = pow(saturate(dot(N, H)), 40.0) * saturate(ndl * 3.0) * shadow * (actor ? 0.25 : 1.0) * (1.0 - foliage);
    float fres = pow(1.0 - saturate(actor ? abs(dot(N, V)) : dot(N, V)), 5.0);
    c += sun * spec * m_lighting.z * (0.25 + 0.75 * fres) * (0.4 + dot(base, float3(0.3, 0.4, 0.3)));
    if (actor) {
        c += sky * fres * m_lighting.w * 0.6 * (0.4 + 0.6 * shadow);
    }
    // Sunlight through leaves when looking towards the sun
    c += base * sun * pow(saturate(dot(-V, L)), 3.0) * 0.8 * shadow * foliage;

    // Point lights of the scene (torches, fires, lamps) on the pre-lit world; characters get them from the game
    float3 pointLight = float3(0.0, 0.0, 0.0);
    if (!lit) {
        int lights = (int)m_pointInfo.x;
        [loop] for (int i = 0; i < lights; i++) {
            float3 d = m_pointPos[i].xyz - P;
            float dist = length(d);
            float att = saturate(1.0 - dist / max(m_pointPos[i].w, 1.0));
            att *= att;
            float nl = saturate(dot(N, d / max(dist, 0.001)) * 0.8 + 0.2);
            pointLight += base * m_pointColor[i].rgb * att * nl * 1.3;
        }
    }
    c += pointLight;
    if (m_debug.x > 6.5) {
        // QA: surfaces turned to the sun / room light in green, turned away in red
        return float3(saturate(-ndl), saturate(ndl), 0.0);
    }
    if (m_debug.x > 3.5) {
        // QA: sun / room light shadow (black = in shadow) over a dimmed scene
        return base * 0.15 + inLight * 0.85;
    }
    if (m_debug.x > 2.5) {
        // QA: point light contribution in red over a dimmed scene
        return base * 0.25 + float3(saturate(dot(pointLight, float3(1.0, 1.0, 1.0)) * 4.0), 0.0, 0.0);
    }
    // Soft shoulder instead of clipping bright surfaces
    c = c < 0.8 ? c : 0.8 + 0.2 * (1.0 - exp(-(c - 0.8) * 5.0));
    return c;
}
@end

PSInput VSMain(
    float4 position : POSITION
@for(i in 0..2)
    @if(o_textures[i])
        , float2 uv@{i} : TEXCOORD@{i}
    @end
    @for(j in 0..2)
        @if(o_clamp[i][j])
            @if(j == 0)
                , float texClampS@{i} : TEXCLAMPS@{i}
            @else
                , float texClampT@{i} : TEXCLAMPT@{i}
            @end
        @end
    @end
@end
@if(o_fog)
    , float4 fog : FOG
@end
@if(o_grayscale)
    , float4 grayscale : GRAYSCALE
@end
@for(i in 0..o_inputs)
    @if(o_alpha)
        , float4 input@{i + 1} : INPUT@{i}
    @else
        , float3 input@{i + 1} : INPUT@{i}
    @end
@end
@if(o_modern)
    , float3 worldPos : MODERNPOS
    , float4 worldNormal : MODERNNRM
@end
) {
    PSInput result;
    result.position = position;
    @for(i in 0..2)
        @if(o_textures[i])
            result.uv@{i} = uv@{i};
            @for(j in 0..2)
                @if(o_clamp[i][j])
                    @if(j == 0)
                        result.texClampS@{i} = texClampS@{i};
                    @else
                        result.texClampT@{i} = texClampT@{i};
                    @end
                @end
            @end
        @end
    @end

    @if(o_fog)
        result.fog = fog;
    @end

    @if(o_grayscale)
        result.grayscale = grayscale;
    @end

    @for(i in 0..o_inputs)
        @if(o_alpha)
            result.input@{i + 1} = input@{i + 1};
        @else
            result.input@{i + 1} = float4(input@{i + 1}, 1.0);
        @end
    @end

    @if(o_modern)
        result.worldPos = worldPos - m_eye.xyz;
        result.worldNormal = worldNormal;
        float material = worldNormal.w > 15.5 ? worldNormal.w - 16.0 : worldNormal.w;
        if (material > 0.5 && material < 1.5 && mv_wind.y > 0.0) {
            // Leaves sway in the wind: the position is recomputed with the pass's view. Not what is only probably
            // leaves: fences and ladders have holes too
            float t = mv_wind.w;
            float phase = dot(worldPos.xz, float2(0.021, 0.017)) + worldPos.y * 0.013;
            float sway = sin(t * 1.7 + phase) * 0.6 + sin(t * 3.1 + phase * 2.3) * 0.25 + sin(t * 7.0 + phase * 5.0) * 0.15;
            float3 offset = float3(mv_wind.x, sin(t * 2.3 + phase * 1.7) * 0.3, mv_wind.z) * sway * mv_wind.y;
            float4 p = float4(worldPos + offset, 1.0);
            result.position = float4(dot(mv_clipRow[0], p), dot(mv_clipRow[1], p), dot(mv_clipRow[2], p),
                                     dot(mv_clipRow[3], p));
            result.worldPos = p.xyz - m_eye.xyz;
        }
    @end

    return result;
}

@if(o_root_signature)
    [RootSignature(RS)]
@end

@if(srgb_mode)
    float4 fromLinear(float4 linearRGB){
        bool3 cutoff = linearRGB.rgb < float3(0.0031308, 0.0031308, 0.0031308);
        float3 higher = 1.055 * pow(linearRGB.rgb, float3(1.0 / 2.4, 1.0 / 2.4, 1.0 / 2.4)) - float3(0.055, 0.055, 0.055);
        float3 lower = linearRGB.rgb * float3(12.92, 12.92, 12.92);
        return float4(lerp(higher, lower, cutoff), linearRGB.a);
    }
@end

#define MOD(x, y) ((x) - (y) * floor((x)/(y)))
#define WRAP(x, low, high) MOD((x)-(low), (high)-(low)) + (low)

struct PSOutput {
    float4 color : SV_TARGET;
    @if(o_prim_depth)
    float depth : SV_Depth;
    @end
};

PSOutput PSMain(PSInput input, float4 screenSpace : SV_Position) {
    @for(i in 0..2)
        @if(o_textures[i])
            float2 tc@{i} = input.uv@{i};
            @{s = o_clamp[i][0]}
            @{t = o_clamp[i][1]}
            @if(s || t)
                int2 texSize@{i};
                g_texture@{i}.GetDimensions(texSize@{i}.x, texSize@{i}.y);
                @if(s && t)
                    tc@{i} = clamp(tc@{i}, 0.5 / texSize@{i}, float2(input.texClampS@{i}, input.texClampT@{i}));
                @elseif(s)
                    tc@{i} = float2(clamp(tc@{i}.x, 0.5 / texSize@{i}.x, input.texClampS@{i}), tc@{i}.y);
                @else
                    tc@{i} = float2(tc@{i}.x, clamp(tc@{i}.y, 0.5 / texSize@{i}.y, input.texClampT@{i}));
                @end
            @end

            @if(o_three_point_filtering)
                float4 texVal@{i};
                if (textures[@{i}].linear_filtering) {
                    @if(o_masks[i])
                        texVal@{i} = tex2D3PointFilter(g_texture@{i}, g_sampler@{i}, tc@{i}, float2(textures[@{i}].width, textures[@{i}].height));
                        float2 maskSize@{i};
                        g_textureMask@{i}.GetDimensions(maskSize@{i}.x, maskSize@{i}.y);
                        float4 maskVal@{i} = tex2D3PointFilter(g_textureMask@{i}, g_sampler@{i}, tc@{i}, maskSize@{i});
                        @if(o_blend[i])
                            float4 blendVal@{i} = tex2D3PointFilter(g_textureBlend@{i}, g_sampler@{i}, tc@{i}, float2(textures[@{i}].width, textures[@{i}].height));
                        @else
                            float4 blendVal@{i} = float4(0, 0, 0, 0);
                        @end

                        texVal@{i} = lerp(texVal@{i}, blendVal@{i}, maskVal@{i}.a);
                    @else
                        texVal@{i} = tex2D3PointFilter(g_texture@{i}, g_sampler@{i}, tc@{i}, float2(textures[@{i}].width, textures[@{i}].height));
                    @end
                } else {
                    texVal@{i} = g_texture@{i}.Sample(g_sampler@{i}, tc@{i});
                    @if(o_masks[i])
                        @if(o_blend[i])
                            float4 blendVal@{i} = g_textureBlend@{i}.Sample(g_sampler@{i}, tc@{i});
                        @else
                            float4 blendVal@{i} = float4(0, 0, 0, 0);
                        @end
                        texVal@{i} = lerp(texVal@{i}, blendVal@{i}, g_textureMask@{i}.Sample(g_sampler@{i}, tc@{i}).a);
                    @end
                }
            @else
                @if((o_modern || o_ui_sharp) && !o_masks[i])
                    float4 texVal@{i} = ModernSampleSharp(g_texture@{i}, g_sampler@{i}, tc@{i}, textures[@{i}].linear_filtering);
                    @if(o_ui_sharp)
                        if ((textures[@{i}].flags & 1u) != 0u) {
                            texVal@{i} = UiCrispAlpha(texVal@{i}, g_texture@{i}, tc@{i});
                        }
                    @end
                @else
                    float4 texVal@{i} = g_texture@{i}.Sample(g_sampler@{i}, tc@{i});
                @end
                @if(o_masks[i])
                    @if(o_blend[i])
                        float4 blendVal@{i} = g_textureBlend@{i}.Sample(g_sampler@{i}, tc@{i});
                    @else
                        float4 blendVal@{i} = float4(0, 0, 0, 0);
                    @end
                    texVal@{i} = lerp(texVal@{i}, blendVal@{i}, g_textureMask@{i}.Sample(g_sampler@{i}, tc@{i}).a);
                @end
            @end
        @end
    @end

    @if(o_alpha) 
        float4 texel;
    @else
        float3 texel;
    @end

    @if(o_2cyc)
        @{f_range = 2}
    @else
        @{f_range = 1}
    @end

    @for(c in 0..f_range)
        @if(c == 1)
            @if(o_alpha)
                @if(o_c[c][1][2] == SHADER_COMBINED)
                    texel.a = WRAP(texel.a, -1.01, 1.01);
                @else
                    texel.a = WRAP(texel.a, -0.51, 1.51);
                @end
            @end

            @if(o_c[c][0][2] == SHADER_COMBINED)
                texel.rgb = WRAP(texel.rgb, -1.01, 1.01);
            @else
                texel.rgb = WRAP(texel.rgb, -0.51, 1.51);
            @end
        @end

        @if(!o_color_alpha_same[c] && o_alpha)
            texel = float4(@{
            append_formula(o_c[c], o_do_single[c][0],
                           o_do_multiply[c][0], o_do_mix[c][0], false, false, true, c == 0)
            }, @{append_formula(o_c[c], o_do_single[c][1],
                           o_do_multiply[c][1], o_do_mix[c][1], true, true, true, c == 0)
            });
        @else
            texel = @{append_formula(o_c[c], o_do_single[c][0],
                           o_do_multiply[c][0], o_do_mix[c][0], o_alpha, false,
                           o_alpha, c == 0)};
        @end
    @end

    @if(o_texture_edge && o_alpha)
        if (texel.a > 0.19) texel.a = 1.0; else discard;
    @end

    texel = WRAP(texel, -0.51, 1.51);
    texel = clamp(texel, 0.0, 1.0);

    @if(o_modern)
    {
        float3 mP = input.worldPos + m_eye.xyz;
        float3 mDpdx = ddx(input.worldPos);
        float3 mDpdy = ddy(input.worldPos);
        float3 mV = normalize(-input.worldPos);
        float3 mFaceN = cross(mDpdy, mDpdx);
        float mFaceLen = length(mFaceN);
        mFaceN = mFaceLen > 1e-10 ? mFaceN / mFaceLen : mV;
        mFaceN = dot(mFaceN, mV) < 0.0 ? -mFaceN : mFaceN;
        float mVnLen = length(input.worldNormal.xyz);
        bool mLit = mVnLen > 0.5;
        // Characters and objects keep the game's own shading; scenery (lit or pre-lit) gets the full treatment
        bool mActor = input.worldNormal.w > 15.5;
        float mMaterial = mActor ? input.worldNormal.w - 16.0 : input.worldNormal.w;
        float3 mNv = mLit ? input.worldNormal.xyz / mVnLen : mFaceN;
        // Some models have normals turned inside out (the stone blocks of the drawbridge) and some are seen from both
        // sides: the side is the one of the face, not of the view, or it would change in the middle of a surface.
        // What points to the other side is mirrored by the face little by little: where few faces make a round shape
        // the normal can cross every direction inside one triangle, and a sudden turn would draw an edge there.
        // Characters keep their normals: the game has shaded them with those, and shadows only take that light away
        float mSide = dot(mNv, mFaceN);
        mNv = (mLit && !mActor && mSide < 0.0)
                  ? normalize(mNv - mFaceN * (2.0 * mSide * smoothstep(0.0, 0.7, -mSide)))
                  : mNv;
        float3 mN = mNv;
        float mFoliage = 0.0;
        float mDetailShade = 1.0;
        float3 mDebugDetail = float3(1.0, 0.0, 0.0); // QA: red = no texture relief on this surface
        @if(o_textures[0])
        {
            // Surface relief from the texture's luminance used as a height map (no tangents needed)
            uint mTw, mTh;
            g_texture0.GetDimensions(mTw, mTh);
            // Sizes in texels of the game's own picture; a redrawn one has finer relief: half of those texels, down to
            // an eighth in the pictures redrawn at 16x, as long as the pixels are small enough to show it
            float mHd = max(float(textures[0].flags >> 8), 1.0);
            float2 mTs = float2(mTw, mTh) / mHd;
            float2 mUv = tc0;
            float2 mFoot = max(abs(ddx(mUv * mTs)), abs(ddy(mUv * mTs)));
            float mTexelsPerPixel = max(max(mFoot.x, mFoot.y), 0.0001);
            float mStep = mHd > 1.0 ? clamp(mTexelsPerPixel, min(2.0 / mHd, 0.5), 0.5) : 1.0;
            float2 mTx = mStep / mTs;
            const float3 kLuma = float3(0.299, 0.587, 0.114);
            float mHl = dot(g_texture0.Sample(g_sampler0, mUv - float2(mTx.x, 0.0)).rgb, kLuma);
            float mHr = dot(g_texture0.Sample(g_sampler0, mUv + float2(mTx.x, 0.0)).rgb, kLuma);
            float mHdn = dot(g_texture0.Sample(g_sampler0, mUv - float2(0.0, mTx.y)).rgb, kLuma);
            float mHu = dot(g_texture0.Sample(g_sampler0, mUv + float2(0.0, mTx.y)).rgb, kLuma);
            float2 mDhDuv = float2(mHr - mHl, mHu - mHdn) * 0.5 / mTx;
            // Texels per pixel: where a texel is smaller than a pixel the one-texel differences alias into
            // sparkling normals, so the texture relief fades out with minification.
            float mReliefFade = saturate(1.6 - 0.6 * mTexelsPerPixel);
            float mDhdx = dot(mDhDuv, ddx(mUv)) * mReliefFade;
            float mDhdy = dot(mDhDuv, ddy(mUv)) * mReliefFade;
            // Fine grain where a texel covers several pixels, stronger on rough (contrasted) textures: three sizes,
            // each turned against the rows of the texture and faded out before it gets finer than ~2.5 pixels
            float mMag = saturate((1.0 / mTexelsPerPixel - 2.0) / 5.0);
            float mRough = saturate((abs(mHr - mHl) + abs(mHu - mHdn)) * 5.0 / mStep);
            // (little of it where the picture has its own fine detail)
            float mDetailAmount = mActor ? 0.0 : mMag * (0.45 + 0.55 * mRough) * (mHd > 4.5 ? 0.3 : 1.0);
            float2 mQ = mUv * mTs;
            float3 mBand = saturate(1.0 - (float3(3.0, 7.3, 15.1) * mTexelsPerPixel - 0.15) / 0.25);
            float3 mG1 = ModernNoise(float2(0.8 * mQ.x - 0.6 * mQ.y, 0.6 * mQ.x + 0.8 * mQ.y) * 3.0) * mBand.x;
            float3 mG2 = ModernNoise(float2(0.28 * mQ.x - 0.96 * mQ.y, 0.96 * mQ.x + 0.28 * mQ.y) * 7.3) * mBand.y;
            float3 mG3 = ModernNoise(float2(-0.6 * mQ.x - 0.8 * mQ.y, 0.8 * mQ.x - 0.6 * mQ.y) * 15.1) * mBand.z;
            mDetailShade = 1.0 + (mG1.x * 0.55 + mG2.x * 0.3 + mG3.x * 0.15) * 0.3 * mDetailAmount;
            mDebugDetail = float3(mMag, mRough, mDetailAmount);
            float2 mGrain = float2(0.8 * mG1.y + 0.6 * mG1.z, -0.6 * mG1.y + 0.8 * mG1.z) * 0.5 +
                            float2(0.28 * mG2.y + 0.96 * mG2.z, -0.96 * mG2.y + 0.28 * mG2.z) * 0.35 +
                            float2(-0.6 * mG3.y + 0.8 * mG3.z, -0.8 * mG3.y - 0.6 * mG3.z) * 0.25;
            // Slopes on the surface: the texture's own relief, limited (small textures would turn into spikes), and
            // the grain, equally rough whatever the size of the texture on the surface
            float3 mR1 = cross(mDpdy, mN);
            float3 mR2 = cross(mN, mDpdx);
            float mDet = dot(mDpdx, mR1);
            float3 mSlope = (mDhdx * mR1 + mDhdy * mR2) * (m_lighting.y / max(abs(mDet), 1e-8));
            mSlope /= sqrt(1.0 + dot(mSlope, mSlope) * 2.8);
            float2 mQdx = ddx(mQ);
            float2 mQdy = ddy(mQ);
            float3 mAlongU = mR1 * mQdx.x + mR2 * mQdy.x;
            float3 mAlongV = mR1 * mQdx.y + mR2 * mQdy.y;
            mSlope += (mGrain.x * mAlongU / max(length(mAlongU), 1e-10) +
                       mGrain.y * mAlongV / max(length(mAlongV), 1e-10)) * (mDetailAmount * m_lighting.y * 0.11);
            mN = normalize(mN - (mActor ? 0.0 : sign(mDet)) * mSlope);
        }
        @end
        // Leaves (see-through green textures): soft rounded lighting and light through the leaves
        // Green, including the blue-green of pines; greys, rock and wood are not, even in the greenish light of the
        // night (the colour of the light is removed first)
        float3 mTint = m_skyColor.rgb + m_sunColor.rgb * 0.7;
        float3 mOwn = texel.rgb / max(mTint / max(max(mTint.r, max(mTint.g, mTint.b)), 0.01), 0.05);
        bool mGreen = mOwn.g > mOwn.r * 1.07 && mOwn.g >= mOwn.b * 0.9;
        bool mMaybeLeaves = mMaterial > 2.5 && mMaterial < 3.5;
        mFoliage = (!mActor && (mMaterial > 0.5 && mMaterial < 1.5 || mMaybeLeaves && mGreen)) ? 1.0 : 0.0;
        float mFlow = (!mActor && mMaterial > 4.5 && mMaterial < 5.5) ? 1.0 : 0.0;
        // Flames, fairies, sparkles, magic, smoke and painted skies keep their own colour
        bool mOwnLight = mMaterial > 6.5;
        // Moss on rocks and hedges are green too, but grow on something solid
        float mThin = (mFlow > 0.5 || mFoliage > 0.5 && !mMaybeLeaves) ? 1.0 : 0.0;
        mN = normalize(lerp(mN, normalize(mN + float3(0.0, 0.8, 0.0)), mFoliage * 0.5));
        float mBaseLuma = dot(texel.rgb, float3(0.299, 0.587, 0.114));
        if (!mOwnLight) {
            texel.rgb = ModernLight(texel.rgb * mDetailShade, mP, mN, mNv, mFaceN, mV, mLit, mActor, mFoliage, mThin,
                                    mFlow);
        }
        if (m_debug.x > 5.5 && m_debug.x < 6.5) {
            // QA: everything drawn through the modern path, magenta for characters and objects, green for scenery
            texel.rgb = mActor ? float3(1.0, 0.0, 1.0) : float3(0.0, 1.0, 0.2);
        } else if (m_debug.x > 1.5 && m_debug.x < 2.5) {
            // QA: r = magnification, g = roughness, b = detail amount
            texel.rgb = mDebugDetail;
        } else if (m_debug.x > 0.5 && m_debug.x < 6.5) {
            // QA: leaves pink (orange when only confirmed by colour); rejected candidates cyan; falling water blue;
            // what has its own light yellow
            texel.rgb = mOwnLight ? float3(1.0, 1.0, 0.0)
                        : mFoliage > 0.5 ? (mMaterial < 1.5 ? float3(1.0, 0.1, 0.6) : float3(1.0, 0.55, 0.0))
                        : mFlow > 0.5 ? float3(0.1, 0.2, 1.0)
                        : mMaybeLeaves ? float3(0.1, 0.9, 1.0)
                        : texel.rgb;
        }
        @if(o_alpha && !o_texture_edge)
            // Dark decals on the water (round shadows) are not water
            if (mBaseLuma > 0.02 && ModernWaterMask(mP, mFaceN) > 0.5) {
                float mAlpha = texel.a;
                texel.rgb = ModernWater(texel.rgb, mAlpha, mP, mV);
                texel.a = mAlpha;
                texel.rgb = m_debug.x > 2.5 ? float3(0.0, 0.3, 1.0) : texel.rgb; // QA: water in blue
            }
        @end
    }
    @end
    // TODO discard if alpha is 0?
    @if(o_fog)
        @if(o_alpha)
            texel = float4(lerp(texel.rgb, input.fog.rgb, input.fog.a), texel.a);
        @else
            texel = lerp(texel, input.fog.rgb, input.fog.a);
        @end
    @end

    @if(o_grayscale)
        float intensity = (texel.r + texel.g + texel.b) / 3.0;
        float3 new_texel = input.grayscale.rgb * intensity;
        texel.rgb = lerp(texel.rgb, new_texel, input.grayscale.a);
    @end

    @if(o_alpha && o_noise)
        float2 coords = screenSpace.xy * noise_scale;
        texel.a *= round(saturate(random(float3(floor(coords), noise_frame)) + texel.a - 0.5));
    @end

    @if(o_alpha)
        @if(o_alpha_threshold)
            if (texel.a < 8.0 / 256.0) discard;
        @end
        @if(o_invisible)
            texel.a = 0.0;
        @end
    @end

    PSOutput output;
    @if(o_alpha)
        @if(srgb_mode)
            output.color = fromLinear(texel);
        @else
            output.color = texel;
        @end
    @else
        @if(srgb_mode)
            output.color = fromLinear(float4(texel, 1.0));
        @else
            output.color = float4(texel, 1.0);
        @end
    @end
    @if(o_prim_depth)
        output.depth = prim_depth;
    @end
    return output;
}
