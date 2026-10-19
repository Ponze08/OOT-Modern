// Modern message box background. The original text renderer (font, colours, timing, choices) is untouched: the
// box behind it is drawn in the game's own display list so the text stays on top. The N64 button icons of the texts
// and the ocarina staff notes are drawn as the real input (key, mouse button or pad glyph) by an ImGui overlay at
// the positions the message renderer reports (ModernDialogue.h); the ocarina box gets a Modern staff.

#include "ModernDialogue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include <imgui.h>
#include <libultraship/bridge/consolevariablebridge.h>

#include "ModernGlyphs.h"
#include "ModernLayout.h"
#include "ModernOverlay.h"
#include "ModernSettings.h"
#include "ModernTheme.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
#include "message_data_textbox_types.h"
extern PlayState* gPlayState;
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

// Real-input prompts recorded while the game drew its latest frame, drawn by DrawOverlay.
struct Mark {
    Glyphs::Button button;
    float x;      // text icon: left edge of the character cell; note: centre (320x240 units)
    float y;      // centre
    float height; // 320x240 units
    float alpha;
    bool centred;
    bool demo;
};
std::vector<Mark> sMarks;

// Ocarina staff of the latest frame (the box itself is drawn in the display list).
struct Staff {
    bool visible = false;
    float alpha = 0.0f;
} sStaff;

// Width of each prompt in 320x240 units, measured by the overlay (the text layout uses the previous frame's value).
std::array<float, 16> sAdvance = {};

bool TextGlyphsWanted() {
    return sOn && !Glyphs::IsN64Style();
}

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
    sMarks.clear();
    sStaff.visible = false;

    COND_HOOK(OnPlayDrawBegin, sOn, []() {
        sMarks.clear();
        sStaff.visible = false;
    });
    COND_VB_SHOULD(VB_RENDER_MESSAGE_BOX, sOn, {
        MessageContext* msgCtx = va_arg(args, MessageContext*);
        Gfx** gfx = va_arg(args, Gfx**);
        // The ocarina box loses its N64 staff texture and treble clef: the overlay draws a Modern staff over it.
        DrawBox(gfx, msgCtx);
        if (msgCtx->textBoxType == TEXTBOX_TYPE_OCARINA) {
            const int target = std::max<int>(msgCtx->textboxColorAlphaTarget, 1);
            sStaff.visible = true;
            sStaff.alpha = std::clamp(msgCtx->textboxColorAlphaCurrent / static_cast<float>(target), 0.0f, 1.0f);
        }
        *should = false;
    });
}

static RegisterShipInitFunc initFunc(RegisterModernDialogue, { CVAR_MODERN_MODE, CVAR_MODERN_FRONTEND_DIALOGUE });

} // namespace

void DrawOverlay() {
    if (!sOn || gPlayState == nullptr || gPlayState->msgCtx.msgMode == MSGMODE_NONE ||
        (sMarks.empty() && !sStaff.visible)) {
        return;
    }
    Layout::Rect image;
    if (!Overlay::ComputeGameImage(&image)) {
        return;
    }
    ImDrawList* dl = Overlay::Begin("OOT Modern Dialogue", image);
    const float unit = image.h / 240.0f; // screen pixels per 320x240 unit

    if (sStaff.visible) {
        // Five lines across the notes (R_OCARINA_NOTES_YPOS: note tops 170 C-Up .. 190 A, 16 tall), no clef
        const float x0 = R_OCARINA_NOTES_XPOS - 10.0f;
        const float x1 = R_OCARINA_NOTES_XPOS + 7.0f * R_OCARINA_NOTES_XPOS_OFFSET + 26.0f;
        const float top = R_OCARINA_NOTES_YPOS(OCARINA_BTN_C_UP) + 8.0f - 2.0f;
        const float bottom = R_OCARINA_NOTES_YPOS(OCARINA_BTN_A) + 8.0f + 2.0f;
        for (int i = 0; i < 5; i++) {
            const float y = top + (bottom - top) * i / 4.0f;
            const Layout::Point a = Layout::N64ToScreen(image, x0, y);
            const Layout::Point b = Layout::N64ToScreen(image, x1, y);
            dl->AddLine(ImVec2(a.x, a.y), ImVec2(b.x, b.y), Theme::Color(Theme::kAccent, sStaff.alpha * 0.45f),
                        std::max(1.0f, unit * 0.35f));
        }
    }

    for (const Mark& m : sMarks) {
        const float h = m.height * unit;
        const float w = Glyphs::Width(m.button, h);
        const Layout::Point p = Layout::N64ToScreen(image, m.x, m.y);
        const float left = m.centred ? p.x - w * 0.5f : p.x + unit * 0.5f;
        if (m.centred) {
            const Theme::Rgb head = m.button == Glyphs::Button::A ? Theme::Rgb{ 90, 150, 255 } : Theme::Rgb{ 255, 214, 60 };
            dl->AddCircleFilled(ImVec2(p.x, p.y), std::max(w, h) * 0.62f,
                                Theme::Color(head, m.alpha * (m.demo ? 0.18f : 0.38f)), 28);
        }
        if (m.demo) {
            // Notes of a song being taught: a dimmed prompt
            Glyphs::Draw(dl, left, p.y, h, m.button, m.alpha * 0.55f);
        } else {
            Glyphs::Draw(dl, left, p.y, h, m.button, m.alpha);
        }
        if (!m.centred) {
            sAdvance[static_cast<size_t>(m.button)] = w / unit + 1.5f;
        }
    }
    Overlay::End();
}

} // namespace Modern::Dialogue

using namespace Modern;

extern "C" int16_t ModernDialogue_ButtonIcon(uint8_t character, int16_t x, int16_t y, float charScale, uint8_t alpha,
                                             int16_t originalAdvance) {
    if (!Dialogue::TextGlyphsWanted() || character < 0x9F || character > 0xAA || character == 0xA9) {
        return 0;
    }
    static constexpr Glyphs::Button kButtons[] = {
        Glyphs::Button::A,  Glyphs::Button::B,  Glyphs::Button::CItems, Glyphs::Button::L,     Glyphs::Button::R,
        Glyphs::Button::Z,  Glyphs::Button::CUp, Glyphs::Button::CDown, Glyphs::Button::CLeft, Glyphs::Button::CRight,
    };
    const Glyphs::Button button = character == 0xAA ? Glyphs::Button::Stick : kButtons[character - 0x9F];
    const float cell = 16.0f * charScale;
    Dialogue::sMarks.push_back(
        { button, static_cast<float>(x), y + cell * 0.55f, cell * 0.92f, alpha / 255.0f, false, false });
    const float measured = Dialogue::sAdvance[static_cast<size_t>(button)];
    // Never narrower than the icon it replaces, never wide enough to push a line far out of its box
    const float advance = std::clamp(measured, static_cast<float>(originalAdvance), originalAdvance * 2.6f);
    return static_cast<int16_t>(std::lround(std::max(advance, static_cast<float>(originalAdvance))));
}

extern "C" bool ModernDialogue_OcarinaNote(uint8_t button, int16_t x, int16_t y, uint8_t alpha, bool demo) {
    if (!Dialogue::sOn || button > OCARINA_BTN_C_UP) {
        return false;
    }
    static constexpr Glyphs::Button kNotes[] = { Glyphs::Button::A, Glyphs::Button::CDown, Glyphs::Button::CRight,
                                                 Glyphs::Button::CLeft, Glyphs::Button::CUp };
    Dialogue::sMarks.push_back(
        { kNotes[button], x + 8.0f, y + 8.0f, 13.0f, alpha / 255.0f, true, demo });
    return true;
}
