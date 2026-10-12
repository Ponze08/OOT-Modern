// Modern message box background. The original text renderer (font, colours, timing, choices, icons) is
// untouched: only the box behind it changes, drawn in the game's own display list so the text stays on top.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <libultraship/bridge/consolevariablebridge.h>

#include "ModernSettings.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
#include "message_data_textbox_types.h"
}

namespace Modern::Dialogue {

namespace {

constexpr int kTexSize = 64;    // 64x64 RGBA32 = 4096 texels, the most one LoadBlock can carry
constexpr int kTexCorner = 24;  // corner slice in texels
constexpr float kCornerUnits = 8.0f; // corner slice on screen, in 320x240 units

enum BoxStyle { STYLE_DIALOGUE, STYLE_SYSTEM, STYLE_SIGN, STYLE_COUNT };

struct StyleColors {
    uint8_t fill[3];
    float fillAlpha;
    uint8_t border[3];
    float borderAlpha;
};

// Theme colours (docs/DESIGN_SYSTEM.md): dark panel with accent edge; blue boxes keep a cool edge, signs a warm one.
constexpr StyleColors kStyles[STYLE_COUNT] = {
    { { 14, 21, 28 }, 0.86f, { 212, 180, 106 }, 0.70f },
    { { 10, 26, 52 }, 0.88f, { 110, 165, 255 }, 0.75f },
    { { 46, 31, 18 }, 0.92f, { 212, 168, 98 }, 0.75f },
};

alignas(16) uint8_t sBoxTextures[STYLE_COUNT][kTexSize * kTexSize * 4];
bool sTexturesReady = false;
bool sOn = false;

float Smoothstep(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Rounded rectangle filling the texture, anti-aliased, with an inner accent border and a soft top highlight.
void BuildTextures() {
    const float center = kTexSize * 0.5f;
    const float half = center - 1.0f;
    const float radius = 20.0f;
    for (int s = 0; s < STYLE_COUNT; s++) {
        const StyleColors& c = kStyles[s];
        for (int y = 0; y < kTexSize; y++) {
            for (int x = 0; x < kTexSize; x++) {
                const float qx = std::fabs(x + 0.5f - center) - (half - radius);
                const float qy = std::fabs(y + 0.5f - center) - (half - radius);
                const float outside = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) +
                                                std::max(qy, 0.0f) * std::max(qy, 0.0f));
                const float d = outside + std::min(std::max(qx, qy), 0.0f) - radius; // < 0 inside
                const float coverage = std::clamp(0.5f - d, 0.0f, 1.0f);
                const float border = Smoothstep(-3.2f, -1.8f, d);
                // Highlight just inside the top edge (only reaches the top slices).
                const float highlight = (y >= 3 && y < 9 && d < -3.0f) ? (1.0f - (y - 3) / 6.0f) * 0.10f : 0.0f;
                uint8_t* px = &sBoxTextures[s][(y * kTexSize + x) * 4];
                for (int i = 0; i < 3; i++) {
                    const float fill = c.fill[i] + (255.0f - c.fill[i]) * highlight;
                    px[i] = static_cast<uint8_t>(fill + (c.border[i] - fill) * border + 0.5f);
                }
                const float alpha = c.fillAlpha + (c.borderAlpha - c.fillAlpha) * border;
                px[3] = static_cast<uint8_t>(std::clamp(alpha * coverage, 0.0f, 1.0f) * 255.0f + 0.5f);
            }
        }
    }
    sTexturesReady = true;
}

void Slice(Gfx** p, float x0, float y0, float x1, float y1, int s, int t, int dsdx, int dtdy) {
    if (x1 <= x0 || y1 <= y0) {
        return;
    }
    Gfx* gfx = *p;
    gSPTextureRectangle(gfx++, static_cast<s32>(x0 * 4.0f), static_cast<s32>(y0 * 4.0f), static_cast<s32>(x1 * 4.0f),
                        static_cast<s32>(y1 * 4.0f), G_TX_RENDERTILE, s << 5, t << 5, dsdx, dtdy);
    *p = gfx;
}

// Same rectangle and fade as Message_DrawTextBox (R_TEXTBOX_* also animate the opening), drawn as 9 slices so the
// corners keep their shape while the box grows.
void DrawBox(Gfx** p, const MessageContext* msgCtx) {
    if (!sTexturesReady) {
        BuildTextures();
    }
    const int style = msgCtx->textBoxType == TEXTBOX_TYPE_BLUE     ? STYLE_SYSTEM
                      : msgCtx->textBoxType == TEXTBOX_TYPE_WOODEN ? STYLE_SIGN
                                                                   : STYLE_DIALOGUE;
    const float x0 = R_TEXTBOX_X;
    const float y0 = R_TEXTBOX_Y;
    const float x1 = x0 + R_TEXTBOX_WIDTH;
    const float y1 = y0 + R_TEXTBOX_HEIGHT;
    const float c = std::min({ kCornerUnits, (x1 - x0) * 0.5f, (y1 - y0) * 0.5f });
    if (c <= 0.0f) {
        return;
    }
    const int target = std::max<int>(msgCtx->textboxColorAlphaTarget, 1);
    const int alpha = std::clamp(msgCtx->textboxColorAlphaCurrent * 255 / target, 0, 255);
    const int k = std::min(static_cast<int>(kTexCorner / c * 1024.0f), 0x7FFF); // texels per unit, s5.10
    const int farEdge = kTexSize - kTexCorner;
    const int mid = kTexSize / 2;

    Gfx* gfx = *p;
    gDPPipeSync(gfx++);
    gDPSetRenderMode(gfx++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
    gDPSetCombineLERP(gfx++, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0);
    gDPSetTextureFilter(gfx++, G_TF_BILERP);
    gDPSetPrimColor(gfx++, 0, 0, 255, 255, 255, alpha);
    gDPLoadTextureBlock(gfx++, sBoxTextures[style], G_IM_FMT_RGBA, G_IM_SIZ_32b, kTexSize, kTexSize, 0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                        G_TX_NOLOD);
    // Corners
    Slice(&gfx, x0, y0, x0 + c, y0 + c, 0, 0, k, k);
    Slice(&gfx, x1 - c, y0, x1, y0 + c, farEdge, 0, k, k);
    Slice(&gfx, x0, y1 - c, x0 + c, y1, 0, farEdge, k, k);
    Slice(&gfx, x1 - c, y1 - c, x1, y1, farEdge, farEdge, k, k);
    // Edges (constant along their length)
    Slice(&gfx, x0 + c, y0, x1 - c, y0 + c, mid, 0, 0, k);
    Slice(&gfx, x0 + c, y1 - c, x1 - c, y1, mid, farEdge, 0, k);
    Slice(&gfx, x0, y0 + c, x0 + c, y1 - c, 0, mid, k, 0);
    Slice(&gfx, x1 - c, y0 + c, x1, y1 - c, farEdge, mid, k, 0);
    // Centre
    Slice(&gfx, x0 + c, y0 + c, x1 - c, y1 - c, mid, mid, 0, 0);
    gDPPipeSync(gfx++);
    *p = gfx;
}

void RegisterModernDialogue() {
    sOn = IsModernMode() && CVarGetInteger(CVAR_MODERN_FRONTEND_DIALOGUE, 1) != 0;

    COND_VB_SHOULD(VB_RENDER_MESSAGE_BOX, sOn, {
        MessageContext* msgCtx = va_arg(args, MessageContext*);
        Gfx** gfx = va_arg(args, Gfx**);
        // The ocarina box carries the staff lines in its texture: keep it.
        if (msgCtx->textBoxType != TEXTBOX_TYPE_OCARINA) {
            DrawBox(gfx, msgCtx);
            *should = false;
        }
    });
}

static RegisterShipInitFunc initFunc(RegisterModernDialogue, { CVAR_MODERN_MODE, CVAR_MODERN_FRONTEND_DIALOGUE });

} // namespace

} // namespace Modern::Dialogue
