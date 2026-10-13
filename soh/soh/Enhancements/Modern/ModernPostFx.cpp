// Modern rendering effects: soft glow, tone (contrast with warm highlights / cool shadows) and vignette.
// They are appended to the overlay display list from OnPlayDrawEnd, i.e. after the 3D world and before the HUD,
// text boxes and menus, so only the world is affected. Everything uses existing libultraship framebuffer
// commands (copy, set/reset framebuffer, image rectangle), as SoH's pause background and VisMono do; the
// renderer only blends with source alpha, so the glow is a blurred, brightened copy mixed over the scene.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <libultraship/bridge/consolevariablebridge.h>

#include "ModernRender.h"
#include "ModernSettings.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
#include "soh/framebuffer_effects.h"
int gfx_create_framebuffer(uint32_t width, uint32_t height, uint32_t native_width, uint32_t native_height,
                           uint8_t resize);
// Declared for C only in OTRGlobals.h.
int16_t OTRGetRectDimensionFromLeftEdge(float v);
int16_t OTRGetRectDimensionFromRightEdge(float v);
uint32_t OTRGetGameRenderWidth();
uint32_t OTRGetGameRenderHeight();
extern PlayState* gPlayState;
}

namespace Modern::PostFx {

namespace {

struct Level {
    uint8_t glowBoost; // brightening of the blurred copy: TEXEL0 * (1 + boost / 255)
    uint8_t glowAlpha; // how much of it is mixed over the scene
    uint8_t contrast[3]; // per channel: c + (c - 0.25) * k / 255 (more red than blue: warmer light)
    uint8_t vignette;    // alpha at the corners
};

constexpr Level kLevels[3] = {
    { 0, 0, { 0, 0, 0 }, 0 },
    { 48, 60, { 18, 12, 4 }, 70 },
    { 72, 88, { 30, 20, 8 }, 100 },
};

constexpr int kVignetteSize = 64; // 64x64 RGBA32: the most one LoadBlock can carry

bool sOn = false;
int32_t sQuarterFb = -1;
int32_t sEighthFb = -1;
alignas(16) uint8_t sVignette[kVignetteSize * kVignetteSize * 4];
bool sVignetteReady = false;

int32_t CurrentLevel() {
    return std::clamp(CVarGetInteger(CVAR_MODERN_FX_LEVEL, 0), 0, 2);
}

void BuildVignette() {
    for (int y = 0; y < kVignetteSize; y++) {
        for (int x = 0; x < kVignetteSize; x++) {
            // Elliptical falloff once stretched over the screen.
            const float dx = (x + 0.5f) / kVignetteSize * 2.0f - 1.0f;
            const float dy = (y + 0.5f) / kVignetteSize * 2.0f - 1.0f;
            const float r = std::sqrt(dx * dx + dy * dy);
            const float t = std::clamp((r - 0.6f) / (1.4f - 0.6f), 0.0f, 1.0f);
            uint8_t* px = &sVignette[(y * kVignetteSize + x) * 4];
            px[0] = px[1] = px[2] = 0;
            px[3] = static_cast<uint8_t>(t * t * (3.0f - 2.0f * t) * 255.0f + 0.5f);
        }
    }
    sVignetteReady = true;
}

// Full-screen state shared by every pass (same base as FB_DrawFromFramebuffer).
void SetupPass(Gfx** p, bool blend) {
    Gfx* gfx = *p;
    gDPPipeSync(gfx++);
    gSPMatrix(gfx++, &gMtxClear, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gSPClearGeometryMode(gfx++, G_CULL_BOTH | G_FOG | G_LIGHTING | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR);
    gSPSetGeometryMode(gfx++, G_SHADE | G_SHADING_SMOOTH);
    if (blend) {
        gDPSetOtherMode(gfx++,
                        G_AD_DISABLE | G_CD_DISABLE | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE | G_TL_TILE |
                            G_TD_CLAMP | G_TP_NONE | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                        G_AC_NONE | G_ZS_PRIM | G_RM_XLU_SURF | G_RM_XLU_SURF2);
    } else {
        gDPSetOtherMode(gfx++,
                        G_AD_DISABLE | G_CD_DISABLE | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE | G_TL_TILE |
                            G_TD_CLAMP | G_TP_NONE | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                        G_AC_NONE | G_ZS_PRIM | G_RM_OPA_SURF | G_RM_OPA_SURF2);
    }
    gDPSetScissor(gfx++, G_SC_NON_INTERLACE, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    *p = gfx;
}

// Switches the render target; the scissor has to be set again for the new framebuffer.
void Target(Gfx** p, int32_t fb) {
    Gfx* gfx = *p;
    if (fb < 0) {
        gsSPResetFB(gfx++);
    } else {
        gsSPSetFB(gfx++, fb);
    }
    gDPSetScissor(gfx++, G_SC_NON_INTERLACE, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    *p = gfx;
}

// Draws framebuffer `fb` (srcW x srcH pixels) over the whole target, widescreen included.
void Blit(Gfx** p, int32_t fb, int32_t srcW, int32_t srcH) {
    Gfx* gfx = *p;
    gDPSetTextureImageFB(gfx++, 0, 0, 0, fb);
    gDPImageRectangle(gfx++, OTRGetRectDimensionFromLeftEdge(0) << 2, 0 << 2, 0, 0,
                      OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH) << 2, SCREEN_HEIGHT << 2, srcW, srcH,
                      G_TX_RENDERTILE, srcW, srcH);
    *p = gfx;
}

void Apply() {
    if (gPlayState == nullptr || gReusableFrameBuffer < 0) {
        return;
    }
    const Level& lv = kLevels[CurrentLevel()];
    if (sQuarterFb < 0) {
        // Resized with the game framebuffer to a quarter and an eighth of its size (same aspect). The first two
        // arguments are also the coordinate space used while drawing into them, so they stay 320x240 and the
        // reduction comes from the larger "native" size.
        sQuarterFb = gfx_create_framebuffer(SCREEN_WIDTH, SCREEN_HEIGHT, SCREEN_WIDTH * 4, SCREEN_HEIGHT * 4, true);
        sEighthFb = gfx_create_framebuffer(SCREEN_WIDTH, SCREEN_HEIGHT, SCREEN_WIDTH * 8, SCREEN_HEIGHT * 8, true);
    }
    if (!sVignetteReady) {
        BuildVignette();
    }
    const int32_t w = static_cast<int32_t>(OTRGetGameRenderWidth());
    const int32_t h = static_cast<int32_t>(OTRGetGameRenderHeight());
    const int32_t qw = std::max(1, (w + 2) / 4);
    const int32_t qh = std::max(1, (h + 2) / 4);
    const int32_t ew = std::max(1, (w + 4) / 8);
    const int32_t eh = std::max(1, (h + 4) / 8);

    // Appended straight to the overlay list (what OVERLAY_DISP expands to): full-screen passes have nothing for
    // frame interpolation to track, so OPEN_DISPS/CLOSE_DISPS are not needed.
    GraphicsContext* gfxCtx = gPlayState->state.gfxCtx;
    Gfx* gfx = gfxCtx->overlay.p;

    // Scene copy used as the source of every pass.
    FB_CopyToFramebuffer(&gfx, 0, gReusableFrameBuffer, false, NULL);

    // Glow: brightened quarter-size copy, blurred by going down to an eighth and back up (bilinear).
    SetupPass(&gfx, false);
    Target(&gfx, sQuarterFb);
    gDPSetCombineLERP(gfx++, TEXEL0, 0, PRIMITIVE, TEXEL0, 0, 0, 0, 1, TEXEL0, 0, PRIMITIVE, TEXEL0, 0, 0, 0, 1);
    gDPSetPrimColor(gfx++, 0, 0, lv.glowBoost, lv.glowBoost, lv.glowBoost, 255);
    Blit(&gfx, gReusableFrameBuffer, w, h);
    gDPPipeSync(gfx++);
    gDPSetCombineLERP(gfx++, 0, 0, 0, TEXEL0, 0, 0, 0, 1, 0, 0, 0, TEXEL0, 0, 0, 0, 1);
    Target(&gfx, sEighthFb);
    Blit(&gfx, sQuarterFb, qw, qh);
    Target(&gfx, sQuarterFb);
    Blit(&gfx, sEighthFb, ew, eh);
    Target(&gfx, -1);

    // Tone: c + (c - 0.25) * k per channel, written over the scene. The low pivot lifts mid-tones and highlights
    // (richer, warmer light) and only deepens the darkest shadows.
    SetupPass(&gfx, false);
    gDPSetCombineLERP(gfx++, TEXEL0, ENVIRONMENT, PRIMITIVE, TEXEL0, 0, 0, 0, 1, TEXEL0, ENVIRONMENT, PRIMITIVE,
                      TEXEL0, 0, 0, 0, 1);
    gDPSetEnvColor(gfx++, 64, 64, 64, 255);
    gDPSetPrimColor(gfx++, 0, 0, lv.contrast[0], lv.contrast[1], lv.contrast[2], 255);
    Blit(&gfx, gReusableFrameBuffer, w, h);

    // Glow mixed over the toned scene.
    SetupPass(&gfx, true);
    gDPSetCombineLERP(gfx++, 0, 0, 0, TEXEL0, 0, 0, 0, PRIMITIVE, 0, 0, 0, TEXEL0, 0, 0, 0, PRIMITIVE);
    gDPSetPrimColor(gfx++, 0, 0, 255, 255, 255, lv.glowAlpha);
    Blit(&gfx, sQuarterFb, qw, qh);

    // Vignette: black, alpha from the generated texture.
    SetupPass(&gfx, true);
    gDPSetCombineLERP(gfx++, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0);
    gDPSetPrimColor(gfx++, 0, 0, 255, 255, 255, lv.vignette);
    gDPLoadTextureBlock(gfx++, sVignette, G_IM_FMT_RGBA, G_IM_SIZ_32b, kVignetteSize, kVignetteSize, 0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                        G_TX_NOLOD);
    const int16_t left = OTRGetRectDimensionFromLeftEdge(0);
    const int16_t right = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    const int32_t dsdx = (kVignetteSize << 10) / std::max(1, right - left);
    const int32_t dtdy = (kVignetteSize << 10) / SCREEN_HEIGHT;
    gSPWideTextureRectangle(gfx++, left << 2, 0, right << 2, SCREEN_HEIGHT << 2, G_TX_RENDERTILE, 0, 0, dsdx, dtdy);
    gDPPipeSync(gfx++);

    gfxCtx->overlay.p = gfx;
}

void RegisterModernPostFx() {
    // The modern renderer applies these effects itself (better, with its own pipeline)
    sOn = IsModernMode() && CurrentLevel() > 0 && !Render::IsActive();
    COND_HOOK(OnPlayDrawEnd, sOn, Apply);
}

static RegisterShipInitFunc initFunc(RegisterModernPostFx,
                                     { CVAR_MODERN_MODE, CVAR_MODERN_FX_LEVEL, CVAR_MODERN_RENDER_LIGHTING });

} // namespace

} // namespace Modern::PostFx
