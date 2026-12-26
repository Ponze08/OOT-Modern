// Modern message boxes. The original text renderer keeps deciding words, colours, timing, line breaks and choices.
// The box is drawn in the game's own display list; the letters, the N64 button icons of the texts (as the real input:
// key, mouse button or pad glyph) and the ocarina staff notes are drawn by an ImGui overlay at the positions the
// message renderer reports (ModernDialogue.h); the ocarina box gets a Modern staff.

#include "ModernDialogue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include <imgui.h>
#include <libultraship/bridge/consolevariablebridge.h>

#include "ModernFonts.h"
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
#include "message_data_fmt.h"
#include "message_data_textbox_types.h"
extern PlayState* gPlayState;
extern f32 sFontWidths[144]; // z_message_PAL.c: widths of the original letters from ' ' on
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

// Sign at the end of a box or arrow beside the chosen answer, in the latest frame.
struct Marker {
    enum Kind { None, More, Last, Choice } kind = None;
    float x = 0.0f; // centre, 320x240 units
    float y = 0.0f;
    float baseline = 0.0f; // of the text on the same line
} sMarker;

bool TextGlyphsWanted() {
    return sOn && !Glyphs::IsN64Style();
}

// Letters of the latest frame, in the modern font.
struct Letter {
    char text[4]; // UTF-8
    float x;      // left edge, 320x240 units
    float y;      // baseline
    float size;   // font size
    Theme::Rgb color;
    float alpha;
    bool shadow;
    bool boxless; // written over the picture
};
std::vector<Letter> sLetters;

// Where the letters and the button icons of the line being written go. The modern letters keep their own widths and the
// spaces between the words make up for the difference, so lines, choices and centred texts keep their places.
constexpr int kMessageLength = sizeof(static_cast<MessageContext*>(nullptr)->msgBufDecoded);
struct {
    int first = -1; // the part of the message `x` stands for
    int last = -1;
    float y = 0.0f;
    float fit = 1.0f; // below 1 for a line that would leave its box
    std::array<float, kMessageLength> x = {};
} sLine;

constexpr float kLetterSize = 14.8f;     // font size for text scale 1: the lines get about as long as the original ones
constexpr float kLetterBaseline = 12.0f; // baseline of the original letters in their 16 unit cell
constexpr float kFontAscent = 0.794f;    // of Montserrat, as a share of the font size
constexpr float kIconAir = 1.5f;         // around a button among the letters
constexpr float kBoxMargin = 4.0f;       // the original lines come as close as this to the edge of their box

// Code of a letter of the messages as UTF-8, or false for what is not a letter.
bool LetterText(uint8_t code, char (&out)[4]) {
    static const uint8_t kAccented[] = { // 0x7F..0x9E, as Latin-1
        0xAF, 0xC0, 0xEE, 0xC2, 0xC4, 0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCF, 0xD4, 0xD6, 0xD9, 0xDB, 0xDC,
        0xDF, 0xE0, 0xE1, 0xE2, 0xE4, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB, 0xEF, 0xF4, 0xF6, 0xF9, 0xFB, 0xFC,
    };
    if (code > ' ' && code < 0x7F) {
        out[0] = static_cast<char>(code);
        out[1] = 0;
        return true;
    }
    if (code < 0x7F || code > 0x9E) {
        return false;
    }
    const uint8_t latin = kAccented[code - 0x7F];
    out[0] = static_cast<char>(0xC0 | (latin >> 6));
    out[1] = static_cast<char>(0x80 | (latin & 0x3F));
    out[2] = 0;
    return true;
}

// Width of a letter of the modern font at size 1.
float LetterWidth(const char* text) {
    constexpr float kMeasure = 64.0f;
    return FontForSize(kMeasure)->CalcTextSizeA(kMeasure, FLT_MAX, 0.0f, text).x / kMeasure;
}

// Button shown in place of an icon of the messages, or false for what is not an icon.
bool IconButton(uint8_t code, Glyphs::Button* button) {
    static constexpr Glyphs::Button kButtons[] = {
        Glyphs::Button::A,  Glyphs::Button::B,  Glyphs::Button::CItems, Glyphs::Button::L,     Glyphs::Button::R,
        Glyphs::Button::Z,  Glyphs::Button::CUp, Glyphs::Button::CDown, Glyphs::Button::CLeft, Glyphs::Button::CRight,
    };
    if (!TextGlyphsWanted() || code < 0x9F || code > 0xAA || code == 0xA9) {
        return false;
    }
    *button = code == 0xAA ? Glyphs::Button::Stick : kButtons[code - 0x9F];
    return true;
}

// Height of a button among the letters. The item buttons are three prompts in a row: a little smaller, or they take the
// place of a whole word.
float IconHeight(Glyphs::Button button, float scale) {
    return 16.0f * scale * (button == Glyphs::Button::CItems ? 0.76f : 0.92f);
}

// Width of a button with the air around it, never narrower than the icon it replaces.
float IconAdvance(Glyphs::Button button, float scale, float originalAdvance) {
    constexpr float kMeasure = 64.0f;
    const float width = Glyphs::Width(button, kMeasure) / kMeasure * IconHeight(button, scale);
    return std::max(width + kIconAir, originalAdvance);
}

// Bytes that follow a control code in the decoded message.
int CodeArguments(uint8_t code) {
    switch (code) {
        case MESSAGE_COLOR:
        case MESSAGE_SHIFT:
        case MESSAGE_ITEM_ICON:
        case MESSAGE_TEXT_SPEED:
            return 1;
        case MESSAGE_SFX:
            return 2;
        default:
            return 0;
    }
}

// Codes that end a line, or move what follows to a place of its own.
bool EndsLine(uint8_t code) {
    switch (code) {
        case MESSAGE_NEWLINE:
        case MESSAGE_END:
        case MESSAGE_BOX_BREAK:
        case MESSAGE_SHIFT:
        case MESSAGE_TEXTID:
        case MESSAGE_PERSISTENT:
        case MESSAGE_EVENT:
        case MESSAGE_BOX_BREAK_DELAYED:
        case MESSAGE_FADE:
        case MESSAGE_FADE2:
        case MESSAGE_ITEM_ICON:
        case MESSAGE_BACKGROUND:
            return true;
        default:
            return false;
    }
}

// Places the letters from `index` to the end of their line.
void LayoutLine(const MessageContext* msgCtx, int index, float scale) {
    const uint8_t* message = msgCtx->msgBufDecoded;
    const float size = kLetterSize * scale;
    const float space = static_cast<float>(CVarGetInteger(CVAR_ENHANCEMENT("TextSpacing"), 6));

    // A line that the game pushes to the right is centred: it has to grow and shrink on both sides
    bool centred = false;
    bool started = false;
    for (int i = 0; i < index; i += 1 + CodeArguments(message[i])) {
        if (message[i] == MESSAGE_NEWLINE) {
            centred = started = false;
        } else if (message[i] == MESSAGE_SHIFT) {
            centred = !started;
        } else if (message[i] > ' ') {
            started = true;
        }
    }
    centred = centred && !started;

    // Widths of the letters and the icons, in both fonts
    std::array<float, kMessageLength> widths = {};
    float original = 0.0f;
    float modern = 0.0f;
    float grown = 0.0f; // by the buttons, wider than the icons of the N64
    float pending = 0.0f; // spaces that only count when something follows them
    int pendingSpaces = 0;
    int spaces = 0;
    int letters = 0;
    int last = index;
    for (int i = index; i < kMessageLength && !EndsLine(message[i]); i += 1 + CodeArguments(message[i])) {
        const uint8_t code = message[i];
        char text[4];
        Glyphs::Button button;
        if (code == ' ') {
            pending += space;
            pendingSpaces++;
            continue;
        }
        if (LetterText(code, text)) {
            widths[i] = LetterWidth(text) * size;
            original += std::floor(sFontWidths[code - ' '] * scale);
        } else if (IconButton(code, &button)) {
            const float icon = std::floor(sFontWidths[code - ' '] * scale);
            widths[i] = IconAdvance(button, scale, icon);
            original += widths[i];
            grown += widths[i] - icon;
        } else if (code > ' ') {
            break; // drawn by the game in its own place
        } else {
            continue;
        }
        modern += widths[i];
        original += pending;
        spaces += pendingSpaces;
        pending = 0.0f;
        pendingSpaces = 0;
        letters++;
        last = i;
    }

    float gap = spaces > 0 ? std::clamp((original - modern) / spaces, 0.25f * size, 0.36f * size) : 0.0f;
    float spacing = 0.0f;
    const float over = modern + gap * spaces - original;
    if (over > 0.0f && letters > 1) {
        spacing = -std::min(over / (letters - 1), 0.03f * size);
    }
    const float width = modern + gap * spaces + spacing * std::max(letters - 1, 0);
    float pen = msgCtx->textPosX + (centred ? (original - grown - width) * 0.5f : 0.0f);
    // The buttons can make a line longer than its box: then the whole line gets a little smaller
    sLine.fit = 1.0f;
    if (msgCtx->textBoxType < TEXTBOX_TYPE_NONE_BOTTOM) {
        const float room = R_TEXTBOX_X_TARGET + 2 * R_TEXTBOX_WIDTH_TARGET - kBoxMargin - pen; // half the width
        if (width > room && room > 0.0f) {
            sLine.fit = std::max(room / width, 0.8f);
        }
    }
    for (int i = index; i <= last; i += 1 + CodeArguments(message[i])) {
        if (message[i] == ' ') {
            pen += gap * sLine.fit;
        } else if (widths[i] > 0.0f) {
            sLine.x[i] = pen;
            pen += (widths[i] + spacing) * sLine.fit;
        }
    }
    sLine.first = index;
    sLine.last = last;
    sLine.y = msgCtx->textPosY;
}

// The dark blue of some names was made for the thick letters of the N64: thin ones need more light on a dark panel.
Theme::Rgb Readable(uint8_t r, uint8_t g, uint8_t b) {
    const auto channel = [](uint8_t c) { return std::pow(c / 255.0f, 2.2f); };
    const float light = 0.2126f * channel(r) + 0.7152f * channel(g) + 0.0722f * channel(b);
    const float add = std::max({ r, g, b }) > 200 ? std::clamp((0.25f - light) * 2.6f, 0.0f, 0.3f) : 0.0f;
    const auto lift = [add](uint8_t c) { return static_cast<uint8_t>(c + (255 - c) * add + 0.5f); };
    return { lift(r), lift(g), lift(b) };
}

// Left edge of the letter or icon at `index` of the message.
float PlaceInLine(const MessageContext* msgCtx, int index, float scale) {
    if (index < sLine.first || index > sLine.last || sLine.y != msgCtx->textPosY) {
        LayoutLine(msgCtx, index, scale);
    }
    return sLine.x[index];
}

// Takes the letter at `index` of the message; false leaves it to the original font.
bool TakeLetter(const MessageContext* msgCtx, int index, float scale) {
    Letter letter;
    if (!LetterText(msgCtx->msgBufDecoded[index], letter.text)) {
        return false;
    }
    letter.x = PlaceInLine(msgCtx, index, scale);
    letter.y = msgCtx->textPosY + kLetterBaseline * scale;
    letter.size = kLetterSize * scale * sLine.fit;
    letter.color = Readable(static_cast<uint8_t>(msgCtx->textColorR), static_cast<uint8_t>(msgCtx->textColorG),
                            static_cast<uint8_t>(msgCtx->textColorB));
    letter.alpha = std::clamp(msgCtx->textColorAlpha / 255.0f, 0.0f, 1.0f);
    letter.shadow = msgCtx->textBoxType != TEXTBOX_TYPE_NONE_NO_SHADOW;
    letter.boxless = msgCtx->textBoxType == TEXTBOX_TYPE_NONE_BOTTOM;
    sLetters.push_back(letter);
    return true;
}

void DrawLetters(ImDrawList* dl, const Layout::Rect& image, float unit) {
    // All the shadows first: the shadow of a letter never falls on the one before
    for (int pass = 0; pass < 2; pass++) {
        for (const Letter& letter : sLetters) {
            const float size = letter.size * unit;
            ImFont* font = FontForSize(size);
            const Layout::Point p = Layout::N64ToScreen(image, letter.x, letter.y);
            const ImVec2 at(p.x, p.y - size * kFontAscent);
            if (pass == 0) {
                if (!letter.shadow) {
                    continue;
                }
                const ImU32 dark = Theme::Color(Theme::kOutline, letter.alpha * 0.85f);
                const float drop = std::max(1.0f, unit * 0.45f);
                dl->AddText(font, size, ImVec2(at.x + drop, at.y + drop), dark, letter.text);
                if (letter.boxless) {
                    // No panel behind these: a soft dark edge keeps them readable on any picture
                    const ImU32 edge = Theme::Color(Theme::kOutline, letter.alpha * 0.4f);
                    const float r = std::max(1.0f, unit * 0.4f);
                    static const float kAround[8][2] = { { 1, 0 },  { -1, 0 },       { 0, 1 },         { 0, -1 },
                                                         { .7f, .7f }, { -.7f, .7f }, { .7f, -.7f }, { -.7f, -.7f } };
                    for (const auto& d : kAround) {
                        dl->AddText(font, size, ImVec2(at.x + d[0] * r, at.y + d[1] * r), edge, letter.text);
                    }
                }
            } else {
                dl->AddText(font, size, at, Theme::Color(letter.color, letter.alpha), letter.text);
            }
        }
    }
}

// The button that goes on with what comes next (a triangle for more text, a diamond for the end), on the lower edge of
// the box; or the arrow beside the chosen answer.
void DrawMarker(ImDrawList* dl, const Layout::Rect& image, float unit) {
    float at = sMarker.x;
    if (sMarker.kind == Marker::Choice) {
        // Just before the answer; the original arrow stays at the edge of the box, far from it.
        float first = FLT_MAX;
        for (const Letter& letter : sLetters) {
            if (std::fabs(letter.y - sMarker.baseline) < 3.0f) {
                first = std::min(first, letter.x);
            }
        }
        if (first < FLT_MAX) {
            at = std::max(at, first - 7.5f);
        }
    }
    const Layout::Point p = Layout::N64ToScreen(image, at, sMarker.y);
    const float sway = IsReducedMotion() ? 0.0f : std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f) * 0.55f * unit;
    const ImU32 gold = Theme::Color(Theme::kAccent, 1.0f);
    const ImU32 dark = Theme::Color(Theme::kOutline, 0.8f);
    if (sMarker.kind == Marker::Choice) {
        const float s = 3.0f * unit;
        const float drop = std::max(1.0f, unit * 0.45f);
        const auto arrow = [&](float dx, float dy, ImU32 color) {
            const float x = p.x + sway + dx;
            const float y = p.y + dy;
            dl->AddTriangleFilled(ImVec2(x - s * 0.7f, y - s), ImVec2(x + s, y), ImVec2(x - s * 0.7f, y + s), color);
        };
        arrow(drop, drop, dark);
        arrow(0.0f, 0.0f, gold);
        return;
    }
    const float key = 8.0f * unit;
    const float keyW = Glyphs::Width(Glyphs::Button::A, key);
    const float sign = 2.3f * unit; // half its width
    const float pad = 2.2f * unit;
    const float width = pad + keyW + 1.8f * unit + sign * 2.0f + pad * 1.2f;
    const float height = key + 2.6f * unit;
    const ImVec2 min(p.x - width * 0.5f, p.y - height * 0.5f);
    const ImVec2 max(min.x + width, min.y + height);
    dl->AddRectFilled(min, max, Theme::Color(Theme::kPanel, 0.97f), height * 0.3f);
    dl->AddRect(min, max, Theme::Color(Theme::kAccent, 0.75f), height * 0.3f, 0, std::max(1.0f, unit * 0.35f));
    Glyphs::Draw(dl, min.x + pad, p.y, key, Glyphs::Button::A, 1.0f);
    const ImVec2 c(max.x - pad * 1.2f - sign, p.y);
    if (sMarker.kind == Marker::More) {
        const float top = c.y - sign * 0.6f + sway;
        dl->AddTriangleFilled(ImVec2(c.x - sign, top), ImVec2(c.x + sign, top), ImVec2(c.x, top + sign * 1.4f), gold);
    } else {
        dl->AddQuadFilled(ImVec2(c.x, c.y - sign), ImVec2(c.x + sign, c.y), ImVec2(c.x, c.y + sign),
                          ImVec2(c.x - sign, c.y), gold);
    }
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
    sLetters.clear();
    sStaff.visible = false;
    sMarker = Marker();

    COND_HOOK(OnPlayDrawBegin, sOn, []() {
        sMarks.clear();
        sLetters.clear();
        sLine.first = sLine.last = -1;
        sStaff.visible = false;
        sMarker = Marker();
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
        (sMarks.empty() && sLetters.empty() && !sStaff.visible && sMarker.kind == Marker::None)) {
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

    DrawLetters(dl, image, unit);

    for (const Mark& m : sMarks) {
        const float h = m.height * unit;
        const float w = Glyphs::Width(m.button, h);
        const Layout::Point p = Layout::N64ToScreen(image, m.x, m.y);
        const float left = m.centred ? p.x - w * 0.5f : p.x + unit * kIconAir * 0.5f;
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
    }
    if (sMarker.kind != Marker::None) {
        DrawMarker(dl, image, unit);
    }
    Overlay::End();
}

} // namespace Modern::Dialogue

using namespace Modern;

extern "C" int16_t ModernDialogue_Character(void* messageContext, int32_t index, float charScale,
                                            int16_t originalAdvance) {
    const MessageContext* msgCtx = static_cast<const MessageContext*>(messageContext);
    if (!Dialogue::sOn || originalAdvance <= 0) {
        return 0;
    }
    if (Dialogue::TakeLetter(msgCtx, index, charScale)) {
        return originalAdvance;
    }
    Glyphs::Button button;
    if (!Dialogue::IconButton(msgCtx->msgBufDecoded[index], &button)) {
        return 0;
    }
    const float cell = 16.0f * charScale;
    const float x = Dialogue::PlaceInLine(msgCtx, index, charScale);
    const float height = Dialogue::IconHeight(button, charScale) * Dialogue::sLine.fit;
    Dialogue::sMarks.push_back(
        { button, x, msgCtx->textPosY + cell * 0.55f, height, msgCtx->textColorAlpha / 255.0f, false, false });
    return static_cast<int16_t>(std::lround(Dialogue::IconAdvance(button, charScale, originalAdvance)));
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

extern "C" bool ModernDialogue_Marker(void* messageContext, int16_t x, int16_t y) {
    const MessageContext* msgCtx = static_cast<const MessageContext*>(messageContext);
    if (!Dialogue::sOn) {
        return false;
    }
    using Dialogue::Marker;
    const float half = 8.0f * R_TEXT_CHAR_SCALE / 100.0f; // of the cell the original sign is drawn in
    Marker marker;
    marker.x = x + half;
    marker.y = y + half;
    marker.baseline = y + Dialogue::kLetterBaseline * R_TEXT_CHAR_SCALE / 100.0f;
    if (msgCtx->msgMode == MSGMODE_TEXT_DONE && (msgCtx->textboxEndType == TEXTBOX_ENDTYPE_2_CHOICE ||
                                                 msgCtx->textboxEndType == TEXTBOX_ENDTYPE_3_CHOICE)) {
        marker.kind = Marker::Choice;
    } else {
        const bool more = msgCtx->msgMode != MSGMODE_TEXT_DONE || msgCtx->textboxEndType == TEXTBOX_ENDTYPE_HAS_NEXT;
        marker.kind = more ? Marker::More : Marker::Last;
        if (msgCtx->textBoxType < TEXTBOX_TYPE_NONE_BOTTOM) {
            marker.x = R_TEXTBOX_X + R_TEXTBOX_WIDTH * 0.5f;
        }
    }
    Dialogue::sMarker = marker;
    return true;
}
