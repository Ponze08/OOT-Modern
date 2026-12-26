#include "ModernHud.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>

#include "ModernFonts.h"
#include "ModernGlyphs.h"
#include "ModernLayout.h"
#include "ModernOverlay.h"
#include "ModernPause.h"
#include "ModernPausePrivate.h"
#include "ModernSettings.h"
#include "ModernStrings.h"
#include "ModernTheme.h"
#include "soh/Enhancements/cosmetics/cosmeticsTypes.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "soh/OTRGlobals.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
#include "functions.h"
#include "macros.h"
#include "variables.h"
extern PlayState* gPlayState;
// Declared for C only in OTRGlobals.h.
float OTRGetDimensionFromRightEdge(float v);
}

namespace Modern {

namespace {

using Layout::Point;
using Layout::Rect;

enum HudElement : uint32_t {
    HUD_LIFE = 1 << 0,
    HUD_MAGIC = 1 << 1,
    HUD_RUPEES = 1 << 2,
    HUD_KEYS = 1 << 3,
    HUD_ACTION = 1 << 4,
    HUD_BUTTONS = 1 << 5, // original B/C item buttons
    HUD_ITEMS = 1 << 6,   // Modern item buttons: they replace the original ones, the A disc and the label on B
    HUD_TIMER = 1 << 7,
    HUD_SCORE = 1 << 8, // horseback archery
    HUD_CARROTS = 1 << 9,
};

// Elements the original Interface_Draw asked to render during the latest game frame (reset at OnPlayDrawBegin).
uint32_t sVisibleMask = 0;
bool sHudActive = false;

struct AnimState {
    int16_t lastHealth = -1;
    int16_t flashFrom = 0;
    int16_t flashTo = 0;
    double flashUntil = 0.0;
};
AnimState sAnim;

// What the item buttons show. Read when the game would draw the original ones, whose rules depend on the place, the
// minigame and what Link is doing.
struct ItemSlot {
    int32_t item = ITEM_NONE;
    float alpha = 0.0f;
    int32_t ammo = -1; // -1: this item has no counter
    bool full = false; // counter at its limit (original: green digits)
};
struct ItemsState {
    std::array<ItemSlot, 4> slots; // B, C-Left, C-Down, C-Right
    bool discs = true;             // false with Minimal UI, which only shows the icons
    const char* bLabel = nullptr;  // action on B instead of an item ("Stop" while playing the ocarina)
    float naviAlpha = 0.0f;        // above 0 while Navi calls
};
ItemsState sItems;

// Clock of a timed event: it starts in the middle of the picture and moves below the hearts.
struct ClockState {
    float x = 0.0f; // of the original one, in 320x240 units: it tells how far it has moved
    int32_t seconds = 0;
    bool sub = false; // the second timer (original: yellow digits)
    bool late = false; // last seconds (original: red digits)
};
ClockState sClock;

constexpr int16_t kHealthPerHeart = 0x10;
constexpr int32_t kHeartsPerRow = 10;
constexpr double kDamageFlashSeconds = 0.35;

struct DrawCtx {
    ImDrawList* dl = nullptr;
    Rect image;
    Rect frame;
    float u = 1.0f;
    float margin = 0.0f;
    float topRightLimit = 0.0f; // top-left elements must end before this x (classic buttons / frame edge)
    float panelOpacity = 0.6f;
    bool reducedMotion = false;
    bool showValues = false;
    double time = 0.0;
};

// Same scene list as the original small key counter in Interface_Draw.
bool SceneShowsSmallKeys(int16_t sceneNum) {
    switch (sceneNum) {
        case SCENE_FOREST_TEMPLE:
        case SCENE_FIRE_TEMPLE:
        case SCENE_WATER_TEMPLE:
        case SCENE_SPIRIT_TEMPLE:
        case SCENE_SHADOW_TEMPLE:
        case SCENE_BOTTOM_OF_THE_WELL:
        case SCENE_ICE_CAVERN:
        case SCENE_GANONS_TOWER:
        case SCENE_GERUDO_TRAINING_GROUND:
        case SCENE_THIEVES_HIDEOUT:
        case SCENE_INSIDE_GANONS_CASTLE:
        case SCENE_GANONS_TOWER_COLLAPSE_INTERIOR:
        case SCENE_INSIDE_GANONS_CASTLE_COLLAPSE:
        case SCENE_TREASURE_BOX_SHOP:
            return true;
        default:
            return false;
    }
}

Theme::Rgb CosmeticColor(const char* changedCVar, const char* valueCVar, Theme::Rgb fallback) {
    if (CVarGetInteger(changedCVar, 0)) {
        Color_RGB8 c = CVarGetColor24(valueCVar, Color_RGB8{ fallback.r, fallback.g, fallback.b });
        return { c.r, c.g, c.b };
    }
    return fallback;
}

float TextWidth(const DrawCtx& ctx, float size, const char* text) {
    return FontForSize(size)->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
}

void DrawHudText(const DrawCtx& ctx, float size, ImVec2 pos, Theme::Rgb color, float alpha, const char* text) {
    ImFont* font = FontForSize(size);
    const float shadow = std::max(1.0f, 1.5f * ctx.u);
    ctx.dl->AddText(font, size, ImVec2(pos.x + shadow, pos.y + shadow), Theme::Color(Theme::kOutline, alpha * 0.8f),
                    text);
    ctx.dl->AddText(font, size, pos, Theme::Color(color, alpha), text);
}

void DrawPanel(const DrawCtx& ctx, ImVec2 min, ImVec2 max, float alpha) {
    if (ctx.panelOpacity <= 0.0f) {
        return;
    }
    const float rounding = Theme::kPanelRounding * ctx.u;
    ctx.dl->AddRectFilled(min, max, Theme::Color(Theme::kPanel, alpha * ctx.panelOpacity), rounding);
    ctx.dl->AddRect(min, max, Theme::Color(Theme::kTextSecondary, alpha * ctx.panelOpacity * 0.25f), rounding, 0,
                    std::max(1.0f, ctx.u));
}

void BuildHeartPath(ImVector<ImVec2>& out, ImVec2 origin, float size, float scale) {
    int32_t count = 0;
    const Point* outline = Layout::HeartOutline(&count);
    const float drawn = size * scale;
    const float offset = (size - drawn) * 0.5f;
    out.resize(count);
    for (int32_t i = 0; i < count; i++) {
        out[i] = ImVec2(origin.x + offset + outline[i].x * drawn, origin.y + offset + outline[i].y * drawn);
    }
}

// --- Hearts -----------------------------------------------------------------------------------------------------

struct HeartsLayout {
    ImVec2 origin;
    int32_t total = 0;
    int32_t rows = 0;
    float size = 0.0f;
    float gap = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

HeartsLayout ComputeHeartsLayout(const DrawCtx& ctx) {
    HeartsLayout layout;
    layout.total = std::clamp<int32_t>(gSaveContext.healthCapacity / kHealthPerHeart, 0, 20);
    layout.size = Theme::kHeartSize * ctx.u;
    layout.gap = Theme::kHeartGap * ctx.u;
    const int32_t perRow = std::min(layout.total, kHeartsPerRow);
    const float pad = Theme::kPanelPadding * ctx.u;
    layout.origin = ImVec2(ctx.frame.x + ctx.margin + pad, ctx.frame.y + ctx.margin + pad);

    // Shrink (never reflow) the rows when a large scale or a narrow screen would reach the item buttons.
    float reserved = pad;
    if (ctx.showValues) {
        reserved += Theme::kSpaceSm * ctx.u + TextWidth(ctx, Theme::kSmallTextSize * ctx.u, "20/20");
    }
    const float available = ctx.topRightLimit - layout.origin.x - reserved;
    const float wanted = perRow * layout.size + std::max(perRow - 1, 0) * layout.gap;
    if (perRow > 0 && wanted > available) {
        const float shrink = std::max(available, 1.0f) / wanted;
        layout.size = std::max(layout.size * shrink, 6.0f);
        layout.gap *= shrink;
    }

    layout.rows = (layout.total + kHeartsPerRow - 1) / kHeartsPerRow;
    layout.width = perRow * layout.size + std::max(perRow - 1, 0) * layout.gap;
    layout.height = layout.rows * layout.size + std::max(layout.rows - 1, 0) * layout.gap;
    return layout;
}

void DrawHearts(const DrawCtx& ctx, const HeartsLayout& layout) {
    if (layout.total <= 0) {
        return;
    }
    const float alpha = gPlayState->interfaceCtx.healthAlpha / 255.0f;
    if (alpha <= 0.0f) {
        return;
    }

    const int16_t health = std::max<int16_t>(gSaveContext.health, 0);
    const bool doubleDefense = gSaveContext.isDoubleDefenseAcquired;
    const bool critical = HealthMeter_IsCritical();

    // Damage flash bookkeeping (skipped entirely with reduced motion).
    if (sAnim.lastHealth >= 0 && health < sAnim.lastHealth && !ctx.reducedMotion) {
        sAnim.flashFrom = health;
        sAnim.flashTo = sAnim.lastHealth;
        sAnim.flashUntil = ctx.time + kDamageFlashSeconds;
    }
    sAnim.lastHealth = health;
    const float flashT =
        ctx.reducedMotion ? 0.0f : static_cast<float>(std::max(0.0, sAnim.flashUntil - ctx.time) / kDamageFlashSeconds);

    const Theme::Rgb fill = CosmeticColor(CVAR_COSMETIC("Consumable.Hearts.Changed"),
                                          CVAR_COSMETIC("Consumable.Hearts.Value"), Theme::kHealth);
    const Theme::Rgb ddBorder = CosmeticColor(CVAR_COSMETIC("Consumable.DDHeartBorder.Changed"),
                                              CVAR_COSMETIC("Consumable.DDHeartBorder.Value"), Theme::kTextPrimary);
    const float* quarterWidths = Layout::HeartQuarterWidthFractions();

    // Panel
    const float pad = Theme::kPanelPadding * ctx.u;
    char valueText[32] = "";
    float valueWidth = 0.0f;
    const float valueSize = Theme::kSmallTextSize * ctx.u;
    if (ctx.showValues) {
        Overlay::FormatHealth(valueText, sizeof(valueText), valueSize);
        valueWidth = TextWidth(ctx, valueSize, valueText) + Theme::kSpaceSm * ctx.u;
    }
    const ImVec2 panelMin(layout.origin.x - pad, layout.origin.y - pad);
    const ImVec2 panelMax(layout.origin.x + layout.width + valueWidth + pad, layout.origin.y + layout.height + pad);
    DrawPanel(ctx, panelMin, panelMax, alpha);

    // Index of the heart that holds the current fractional/last health (the original "beating" heart).
    const int32_t currentHeart = health > 0 ? (health - 1) / kHealthPerHeart : -1;
    const float pulse =
        (critical && !ctx.reducedMotion) ? 0.5f + 0.5f * std::sin(static_cast<float>(ctx.time) * 7.0f) : 0.0f;

    ImVector<ImVec2> path;
    const float outlineThickness = std::max(1.0f, (doubleDefense ? 2.6f : 1.8f) * ctx.u);
    for (int32_t i = 0; i < layout.total; i++) {
        const int32_t row = i / kHeartsPerRow;
        const int32_t col = i % kHeartsPerRow;
        const ImVec2 pos(layout.origin.x + col * (layout.size + layout.gap),
                         layout.origin.y + row * (layout.size + layout.gap));
        const int32_t heartHealth = std::clamp<int32_t>(health - i * kHealthPerHeart, 0, kHealthPerHeart);
        // Same thresholds as the original quarter textures (z_lifemeter.c sHeartTextures).
        int32_t quarters = 0;
        if (heartHealth >= kHealthPerHeart) {
            quarters = 4;
        } else if (heartHealth > 10) {
            quarters = 3;
        } else if (heartHealth > 5) {
            quarters = 2;
        } else if (heartHealth > 0) {
            quarters = 1;
        }

        const float scale = (i == currentHeart) ? 1.0f + 0.10f * pulse : 1.0f;
        BuildHeartPath(path, pos, layout.size, scale);

        // Empty background
        ctx.dl->AddConcavePolyFilled(path.Data, path.Size, Theme::Color(Theme::kBackground, alpha * 0.85f));

        // Filled part, clipped horizontally by filled-area fraction
        if (quarters > 0) {
            const float fraction = quarters == 4 ? 1.0f : quarterWidths[quarters - 1];
            const float clipRight = pos.x + layout.size * fraction + (scale - 1.0f) * layout.size * 0.5f;
            ctx.dl->PushClipRect(ImVec2(pos.x - layout.size, pos.y - layout.size),
                                 ImVec2(clipRight, pos.y + layout.size * 2.0f), true);
            ctx.dl->AddConcavePolyFilled(path.Data, path.Size, Theme::Color(fill, alpha));
            ctx.dl->PopClipRect();
        }

        // Damage flash on the hearts that just lost health
        if (flashT > 0.0f) {
            const int32_t heartStart = i * kHealthPerHeart;
            const int32_t heartEnd = heartStart + kHealthPerHeart;
            if (heartEnd > sAnim.flashFrom && heartStart < sAnim.flashTo) {
                ctx.dl->AddConcavePolyFilled(path.Data, path.Size,
                                             Theme::Color(Theme::kTextPrimary, alpha * 0.7f * flashT));
            }
        }

        // Outline: double defense uses the light border like the original white-bordered hearts
        const Theme::Rgb border = doubleDefense ? ddBorder : Theme::kOutline;
        Overlay::StrokeOutline(ctx.dl, path.Data, path.Size, Theme::Color(border, alpha), outlineThickness);

        // Low health: accent ring on the current heart, pulsing or static (not color-only: shape + thickness)
        if (critical && i == currentHeart) {
            const float ringAlpha = ctx.reducedMotion ? 1.0f : 0.45f + 0.55f * pulse;
            BuildHeartPath(path, pos, layout.size, scale + 0.16f);
            Overlay::StrokeOutline(ctx.dl, path.Data, path.Size, Theme::Color(Theme::kAccent, alpha * ringAlpha),
                                   std::max(1.5f, 2.4f * ctx.u));
        }
    }

    if (ctx.showValues) {
        const ImVec2 textPos(layout.origin.x + layout.width + Theme::kSpaceSm * ctx.u,
                             layout.origin.y + (layout.size - valueSize) * 0.5f);
        DrawHudText(ctx, valueSize, textPos, critical ? Theme::kAccent : Theme::kTextPrimary, alpha, valueText);
    }
}

// --- Magic ------------------------------------------------------------------------------------------------------

void DrawMagic(const DrawCtx& ctx, const HeartsLayout& hearts) {
    // Same gate as Interface_DrawMagicBar: nothing until magic has been obtained.
    if (gSaveContext.magicLevel == 0 || gSaveContext.magicCapacity <= 0) {
        return;
    }
    const float alpha = gPlayState->interfaceCtx.magicAlpha / 255.0f;
    if (alpha <= 0.0f) {
        return;
    }

    const float pad = Theme::kPanelPadding * ctx.u;
    char valueText[32] = "";
    float valueWidth = 0.0f;
    const float valueSize = Theme::kSmallTextSize * ctx.u;
    if (ctx.showValues) {
        snprintf(valueText, sizeof(valueText), "%d/%d", std::max<int32_t>(gSaveContext.magic, 0),
                 gSaveContext.magicCapacity);
        valueWidth = TextWidth(ctx, valueSize, valueText) + Theme::kSpaceSm * ctx.u;
    }

    const float barH = Theme::kMagicHeight * ctx.u;
    // Fixed slot below the heart rows (also when hearts are hidden by Minimal UI) so the bar never jumps.
    const ImVec2 barMin(hearts.origin.x, hearts.origin.y + hearts.height + pad * 2.0f + Theme::kSpaceSm * ctx.u);
    const float maxBarW = std::max(ctx.topRightLimit - barMin.x - valueWidth - pad, 40.0f * ctx.u);
    const float barW = std::min(gSaveContext.magicCapacity * Theme::kMagicWidthPerUnit * ctx.u, maxBarW);
    const ImVec2 barMax(barMin.x + barW, barMin.y + barH);
    const float panelExtraY = std::max(0.0f, (valueSize - barH) * 0.5f);
    DrawPanel(ctx, ImVec2(barMin.x - pad, barMin.y - pad - panelExtraY),
              ImVec2(barMax.x + valueWidth + pad, barMax.y + pad + panelExtraY), alpha);

    const float rounding = barH * 0.5f;
    ctx.dl->AddRectFilled(barMin, barMax, Theme::Color(Theme::kBackground, alpha * 0.9f), rounding);

    const Theme::Rgb normal =
        Flags_GetRandomizerInf(RAND_INF_HAS_INFINITE_MAGIC_METER)
            ? Theme::kMagicInfinite
            : CosmeticColor(CVAR_COSMETIC("Consumable.Magic.Changed"), CVAR_COSMETIC("Consumable.Magic.Value"),
                            Theme::kMagic);
    const float capacity = static_cast<float>(gSaveContext.magicCapacity);
    const float current = std::clamp(static_cast<float>(gSaveContext.magic) / capacity, 0.0f, 1.0f);

    auto fillTo = [&](float fraction, Theme::Rgb color) {
        if (fraction <= 0.0f) {
            return;
        }
        ctx.dl->AddRectFilled(barMin, ImVec2(barMin.x + barW * fraction, barMax.y), Theme::Color(color, alpha),
                              rounding);
    };

    if (gSaveContext.magicState == MAGIC_STATE_METER_FLASH_2) {
        // Preview: yellow up to current magic, normal color up to the target (as the original meter).
        const float target = std::clamp(static_cast<float>(gSaveContext.magicTarget) / capacity, 0.0f, 1.0f);
        fillTo(current, Theme::kMagicPreview);
        fillTo(target, normal);
    } else {
        fillTo(current, normal);
    }

    // Border: accent while magic is being consumed (original flashes the border in these states)
    const bool consuming = gSaveContext.magicState == MAGIC_STATE_CONSUME_SETUP ||
                           gSaveContext.magicState == MAGIC_STATE_CONSUME ||
                           gSaveContext.magicState == MAGIC_STATE_METER_FLASH_1 ||
                           gSaveContext.magicState == MAGIC_STATE_METER_FLASH_2 ||
                           gSaveContext.magicState == MAGIC_STATE_METER_FLASH_3 ||
                           gSaveContext.magicState == MAGIC_STATE_CONSUME_LENS;
    float borderAlpha = 0.9f;
    Theme::Rgb borderColor = Theme::kOutline;
    if (consuming) {
        borderColor = Theme::kAccent;
        if (!ctx.reducedMotion) {
            borderAlpha = 0.5f + 0.5f * std::sin(static_cast<float>(ctx.time) * 10.0f);
        }
    }
    ctx.dl->AddRect(barMin, barMax, Theme::Color(borderColor, alpha * borderAlpha), rounding, 0,
                    std::max(1.0f, 1.8f * ctx.u));

    if (ctx.showValues) {
        DrawHudText(ctx, valueSize, ImVec2(barMax.x + Theme::kSpaceSm * ctx.u, barMin.y + (barH - valueSize) * 0.5f),
                    Theme::kTextPrimary, alpha, valueText);
    }
}

// --- Rupees and keys --------------------------------------------------------------------------------------------

void DrawRupeeIcon(const DrawCtx& ctx, ImVec2 center, float height, Theme::Rgb color, float alpha) {
    Overlay::DrawRupee(ctx.dl, center, height, Theme::Color(color, alpha),
                       Theme::Color(Theme::kTextPrimary, alpha * 0.35f), Theme::Color(Theme::kOutline, alpha),
                       std::max(1.0f, 1.6f * ctx.u));
}

void DrawKeyIcon(const DrawCtx& ctx, ImVec2 center, float height, Theme::Rgb color, float alpha) {
    const float ring = height * 0.22f;
    const float thick = std::max(1.5f, height * 0.12f);
    const ImVec2 ringCenter(center.x, center.y - height * 0.22f);
    const ImU32 col = Theme::Color(color, alpha);
    ctx.dl->AddCircle(ringCenter, ring, col, 16, thick);
    const ImVec2 shaftTop(center.x, ringCenter.y + ring);
    const ImVec2 shaftBottom(center.x, center.y + height * 0.48f);
    ctx.dl->AddLine(shaftTop, shaftBottom, col, thick);
    // Two teeth
    const float tooth1 = shaftBottom.y - thick * 0.5f;
    const float tooth2 = shaftBottom.y - thick * 2.2f;
    ctx.dl->AddLine(ImVec2(center.x, tooth1), ImVec2(center.x + ring, tooth1), col, thick);
    ctx.dl->AddLine(ImVec2(center.x, tooth2), ImVec2(center.x + ring * 0.75f, tooth2), col, thick);
}

// Draws one counter pill anchored at its bottom-left corner; returns its height.
float DrawCounterPill(const DrawCtx& ctx, ImVec2 bottomLeft, float alpha, bool isKey, Theme::Rgb iconColor,
                      const char* text, Theme::Rgb textColor, const char* tag) {
    const float pad = Theme::kPanelPadding * ctx.u;
    const float textSize = Theme::kTextSize * ctx.u;
    const float tagSize = Theme::kSmallTextSize * ctx.u * 0.85f;
    const float iconH = textSize * 1.05f;
    const float iconW = iconH * 0.75f;
    const float textW = TextWidth(ctx, textSize, text);
    const float tagW = tag != nullptr ? TextWidth(ctx, tagSize, tag) + Theme::kSpaceSm * ctx.u : 0.0f;
    const float height = std::max(iconH, textSize) + pad * 1.2f;
    const float width = pad + iconW + Theme::kSpaceSm * ctx.u + textW + tagW + pad;
    const ImVec2 min(bottomLeft.x, bottomLeft.y - height);
    const ImVec2 max(bottomLeft.x + width, bottomLeft.y);
    DrawPanel(ctx, min, max, alpha);

    const ImVec2 iconCenter(min.x + pad + iconW * 0.5f, min.y + height * 0.5f);
    if (isKey) {
        DrawKeyIcon(ctx, iconCenter, iconH * 0.9f, iconColor, alpha);
    } else {
        DrawRupeeIcon(ctx, iconCenter, iconH * 0.9f, iconColor, alpha);
    }
    const float textX = min.x + pad + iconW + Theme::kSpaceSm * ctx.u;
    DrawHudText(ctx, textSize, ImVec2(textX, min.y + (height - textSize) * 0.5f), textColor, alpha, text);
    if (tag != nullptr) {
        DrawHudText(ctx, tagSize, ImVec2(textX + textW + Theme::kSpaceSm * ctx.u, min.y + (height - tagSize) * 0.5f),
                    Theme::kWalletFull, alpha, tag);
    }
    return height;
}

void DrawCounters(const DrawCtx& ctx, bool showRupees, bool showKeys) {
    const float alpha = gPlayState->interfaceCtx.magicAlpha / 255.0f;
    if (alpha <= 0.0f) {
        return;
    }
    ImVec2 cursor(ctx.frame.x + ctx.margin, ctx.frame.Bottom() - ctx.margin);
    char text[16];

    if (showRupees) {
        // Wallet colors as the original HUD (OoT Randomizer palette) when Dynamic Wallet Icon is enabled.
        static const Theme::Rgb kWalletColors[4] = {
            { 0xC8, 0xFF, 0x64 }, { 0x82, 0x82, 0xFF }, { 0xFF, 0x64, 0x64 }, { 0xFF, 0x5A, 0xFF }
        };
        Theme::Rgb iconColor = kWalletColors[0];
        if (CVarGetInteger(CVAR_ENHANCEMENT("DynamicWalletIcon"), 0)) {
            iconColor = kWalletColors[std::clamp<int32_t>(CUR_UPG_VALUE(UPG_WALLET), 0, 3)];
        }
        const int32_t rupees = gSaveContext.rupees;
        const bool full = rupees == CUR_CAPACITY(UPG_WALLET);
        snprintf(text, sizeof(text), "%d", std::max<int32_t>(rupees, 0));
        const Theme::Rgb textColor = full ? Theme::kWalletFull
                                     : rupees == 0 ? Theme::kTextSecondary
                                                   : Theme::kTextPrimary;
        const float h = DrawCounterPill(ctx, cursor, alpha, false, iconColor, text, textColor,
                                        full ? Tr(Str::HudMax) : nullptr);
        cursor.y -= h + Theme::kSpaceSm * ctx.u;
    }

    if (showKeys) {
        const int8_t keys = gSaveContext.inventory.dungeonKeys[gSaveContext.mapIndex];
        if (keys >= 0) {
            snprintf(text, sizeof(text), "%d", keys);
            Theme::Rgb keyColor = CosmeticColor(CVAR_COSMETIC("HUD.KeyCount.Changed"),
                                                CVAR_COSMETIC("HUD.KeyCount.Value"), { 200, 230, 255 });
            DrawCounterPill(ctx, cursor, alpha, true, keyColor, text, Theme::kTextPrimary, nullptr);
        }
    }
}

// --- Prompts ----------------------------------------------------------------------------------------------------

float PromptHeight(const DrawCtx& ctx) {
    return (std::max(Theme::kButtonGlyph, Theme::kTextSize) + Theme::kPanelPadding) * ctx.u;
}

// A button and what it does, on a panel ending at `right`. `attention` (0 to 1) lights the border of the panel.
void DrawPrompt(const DrawCtx& ctx, float right, float top, Glyphs::Button button, const char* label, float alpha,
                float attention = 0.0f) {
    const float pad = Theme::kPanelPadding * ctx.u;
    const float textSize = Theme::kTextSize * ctx.u;
    const float glyph = Theme::kButtonGlyph * ctx.u;
    const bool n64 = Glyphs::IsN64Style();
    const float glyphW = n64 ? glyph : Glyphs::Width(button, glyph);
    const float height = PromptHeight(ctx);
    const float width = pad * 0.6f + glyphW + Theme::kSpaceSm * ctx.u + TextWidth(ctx, textSize, label) + pad;
    const ImVec2 min(std::max(right - width, ctx.image.x + ctx.margin), top);
    const ImVec2 max(min.x + width, min.y + height);

    DrawPanel(ctx, min, max, alpha);
    if (attention > 0.0f) {
        ctx.dl->AddRect(min, max, Theme::Color(Theme::kAccent, alpha * attention), Theme::kPanelRounding * ctx.u, 0,
                        std::max(1.5f, 2.2f * ctx.u));
    }
    const float glyphX = min.x + pad * 0.6f;
    if (n64 && button == Glyphs::Button::A) {
        // Original A-button color rules (z_parameter.c Interface_Draw): custom color, else N64/GameCube scheme.
        const bool gameCube =
            CVarGetInteger(CVAR_COSMETIC("DefaultColorScheme"), COLORSCHEME_N64) == COLORSCHEME_GAMECUBE;
        const Theme::Rgb aColor =
            CosmeticColor(CVAR_COSMETIC("HUD.AButton.Changed"), CVAR_COSMETIC("HUD.AButton.Value"),
                          gameCube ? Theme::Rgb{ 0, 200, 50 } : Theme::Rgb{ 90, 90, 255 });
        const ImVec2 center(glyphX + glyph * 0.5f, min.y + height * 0.5f);
        ctx.dl->AddCircleFilled(center, glyph * 0.5f, Theme::Color(aColor, alpha), 24);
        ctx.dl->AddCircle(center, glyph * 0.5f, Theme::Color(Theme::kOutline, alpha), 24,
                          std::max(1.0f, 1.5f * ctx.u));
        const float letterSize = glyph * 0.72f;
        const float letterW = TextWidth(ctx, letterSize, "A");
        ctx.dl->AddText(FontForSize(letterSize), letterSize,
                        ImVec2(center.x - letterW * 0.5f, center.y - letterSize * 0.5f),
                        Theme::Color(Theme::kTextPrimary, alpha), "A");
    } else {
        // The key or pad button that really triggers it (keyboard/mouse, Xbox, PlayStation, Switch).
        Glyphs::Draw(ctx.dl, glyphX, min.y + height * 0.5f, glyph, button, alpha);
    }
    DrawHudText(ctx, textSize,
                ImVec2(glyphX + glyphW + Theme::kSpaceSm * ctx.u, min.y + (height - textSize) * 0.5f),
                Theme::kTextPrimary, alpha, label);
}

// Right end and top of the prompts below the item buttons: right edge of C-Right, just under C-Down.
ImVec2 PromptAnchor(const DrawCtx& ctx) {
    const float right = OTRGetDimensionFromRightEdge(R_ITEM_BTN_X(3)) + R_ITEM_BTN_WIDTH(3);
    const float top = static_cast<float>(R_ITEM_BTN_Y(2) + R_ITEM_BTN_WIDTH(2)) + 4.0f;
    const Point anchor = Layout::N64ToScreen(ctx.image, right, top);
    // The Modern item buttons follow the HUD frame, the original ones always stay at the edge of the picture.
    const float shift = (sVisibleMask & HUD_ITEMS) ? ctx.image.Right() - ctx.frame.Right() : 0.0f;
    return ImVec2(std::min(anchor.x, ctx.image.Right() - ctx.margin) - shift, anchor.y);
}

void DrawActionPrompt(const DrawCtx& ctx) {
    InterfaceContext* interfaceCtx = &gPlayState->interfaceCtx;
    const char* label = DoActionLabel(interfaceCtx->unk_1F0);
    const float alpha = interfaceCtx->aAlpha / 255.0f;
    if (label == nullptr || alpha <= 0.0f) {
        return;
    }
    const ImVec2 anchor = PromptAnchor(ctx);
    DrawPrompt(ctx, anchor.x, anchor.y, Glyphs::Button::A, label, alpha);
}

// --- Item buttons -----------------------------------------------------------------------------------------------

// The Modern buttons replace the original discs, icons, counters and label of B and C, and the A disc, which has no
// use next to the action prompt. The original ones stay where the player asked for something these do not reproduce:
// N64 prompts (there the discs are the prompts), buttons moved or hidden in the cosmetics editor, items on the D-pad.
// They also stay in the original pause menu, which moves the items onto them.
bool ModernItemsWanted(const PlayState* play) {
    if (play == nullptr || play->pauseCtx.debugState != 0 || Glyphs::IsN64Style() ||
        CVarGetInteger(CVAR_ENHANCEMENT("DpadEquips"), 0) != 0) {
        return false;
    }
    // The pages of the pause and of the defeat; in the frames before and after them nothing changes yet
    const uint16_t pause = play->pauseCtx.state;
    if ((pause >= 4 && pause <= 7) || (pause >= 0xB && pause <= 0x12)) {
        return false;
    }
    static constexpr const char* kMoved[] = {
        CVAR_COSMETIC("HUD.AButton.PosType"),         CVAR_COSMETIC("HUD.AButton.UseMargins"),
        CVAR_COSMETIC("HUD.BButton.PosType"),         CVAR_COSMETIC("HUD.BButton.UseMargins"),
        CVAR_COSMETIC("HUD.CUpButton.PosType"),       CVAR_COSMETIC("HUD.CUpButton.UseMargins"),
        CVAR_COSMETIC("HUD.CLeftButton.PosType"),     CVAR_COSMETIC("HUD.CLeftButton.UseMargins"),
        CVAR_COSMETIC("HUD.CDownButton.PosType"),     CVAR_COSMETIC("HUD.CDownButton.UseMargins"),
        CVAR_COSMETIC("HUD.CRightButton.PosType"),    CVAR_COSMETIC("HUD.CRightButton.UseMargins"),
    };
    return std::none_of(std::begin(kMoved), std::end(kMoved),
                        [](const char* name) { return CVarGetInteger(name, 0) != 0; });
}

// Bombchu bowling, while the game hands out the bombchus.
bool IsBowling(PlayState* play) {
    return play->sceneNum == SCENE_BOMBCHU_BOWLING_ALLEY && Flags_GetSwitch(play, 0x38);
}

// Counter of an item: same rules as Interface_DrawAmmoCount.
void ReadAmmo(PlayState* play, bool onB, ItemSlot* slot) {
    int16_t item = static_cast<int16_t>(slot->item);
    const bool counted = item == ITEM_STICK || item == ITEM_NUT || item == ITEM_BOMB || item == ITEM_BOW ||
                         (item >= ITEM_BOW_ARROW_FIRE && item <= ITEM_BOW_ARROW_LIGHT) || item == ITEM_SLINGSHOT ||
                         item == ITEM_BOMBCHU || item == ITEM_BEAN;
    if (!GameInteractor_Should(VB_DRAW_AMMO_COUNT, counted, &item)) {
        return;
    }
    if (item >= ITEM_BOW_ARROW_FIRE && item <= ITEM_BOW_ARROW_LIGHT) {
        item = ITEM_BOW;
    }
    const int32_t ammo = AMMO(item);
    if (onB && gSaveContext.minigameState == 1) {
        slot->ammo = play->interfaceCtx.hbaAmmo;
    } else if (onB && play->shootingGalleryStatus > 1) {
        slot->ammo = play->shootingGalleryStatus - 1;
    } else if (onB && IsBowling(play)) {
        slot->ammo = std::max<int32_t>(play->bombchuBowlingStatus, 0);
    } else {
        slot->ammo = ammo;
        slot->full = (item == ITEM_BOW && ammo == CUR_CAPACITY(UPG_QUIVER)) ||
                     (item == ITEM_BOMB && ammo == CUR_CAPACITY(UPG_BOMB_BAG)) ||
                     (item == ITEM_SLINGSHOT && ammo == CUR_CAPACITY(UPG_BULLET_BAG)) ||
                     (item == ITEM_STICK && ammo == CUR_CAPACITY(UPG_STICKS)) ||
                     (item == ITEM_NUT && ammo == CUR_CAPACITY(UPG_NUTS)) || (item == ITEM_BOMBCHU && ammo == 50) ||
                     (item == ITEM_BEAN && ammo == 15) || GameInteractor_Should(VB_COLOR_AMMO_GREEN, false, item);
    }
}

// Same rules as Interface_Draw and Interface_DrawItemButtons.
void ReadItems(PlayState* play) {
    const InterfaceContext* interfaceCtx = &play->interfaceCtx;
    const Player* player = GET_PLAYER(play);
    sItems = ItemsState();
    sItems.discs = !CVarGetInteger(CVAR_ENHANCEMENT("MinimalUI"), 0) || !R_MINIMAP_DISABLED;

    // On B only these have a counter; with Minimal UI nothing else is shown there.
    const bool countedB =
        (player->stateFlags1 & PLAYER_STATE1_ON_HORSE) || play->shootingGalleryStatus > 1 || IsBowling(play);
    const int32_t alphas[] = { interfaceCtx->bAlpha, interfaceCtx->cLeftAlpha, interfaceCtx->cDownAlpha,
                               interfaceCtx->cRightAlpha };
    for (int i = 0; i < 4; i++) {
        ItemSlot& slot = sItems.slots[i];
        const int32_t item = gSaveContext.equips.buttonItems[i];
        slot.alpha = std::clamp(alphas[i] / 255.0f, 0.0f, 1.0f);
        if (i == 0 ? (item == ITEM_NONE || (!sItems.discs && !countedB)) : item >= 0xF0) {
            continue;
        }
        slot.item = item;
        if (i != 0 || countedB) {
            ReadAmmo(play, i == 0, &slot);
        }
    }
    if (interfaceCtx->unk_1FA != 0) {
        sItems.bLabel = DoActionLabel(interfaceCtx->unk_1FC);
    }

    if (sItems.discs && interfaceCtx->naviCalling && play->csCtx.state == CS_STATE_IDLE) {
        const uint16_t mode = gSaveContext.hudVisibilityMode;
        int32_t alpha = interfaceCtx->healthAlpha;
        if (mode == 1 || mode == 2 || mode == 5) {
            alpha = 0;
        } else if ((player->stateFlags1 & PLAYER_STATE1_CLIMBING_LADDER) || Player_GetEnvironmentalHazard(play) == 4 ||
                   (player->stateFlags2 & PLAYER_STATE2_CRAWLING)) {
            alpha = 70;
        }
        sItems.naviAlpha = std::clamp(alpha / 255.0f, 0.0f, 1.0f);
    }
}

struct ItemPlace {
    ImVec2 center;
    float radius;
};

// The original places, except for B: it moves next to C-Left, as far from it as C-Right, now that no A disc is between
// them.
ItemPlace PlaceOfItem(const DrawCtx& ctx, int index) {
    constexpr float kBShift = 22.0f;
    const float half = R_ITEM_BTN_WIDTH(index) * 0.5f;
    const float x = OTRGetDimensionFromRightEdge(R_ITEM_BTN_X(index)) + (index == 0 ? kBShift : 0.0f);
    const float y = static_cast<float>(R_ITEM_BTN_Y(index)) + half;
    const Point center = Layout::N64ToScreen(ctx.image, x + half, y);
    const Point edge = Layout::N64ToScreen(ctx.image, x, y);
    return { ImVec2(center.x - (ctx.image.Right() - ctx.frame.Right()), center.y), center.x - edge.x };
}

// Counter on the lower edge of a button.
void DrawAmmo(const DrawCtx& ctx, const ItemPlace& place, const ItemSlot& slot) {
    char text[12];
    snprintf(text, sizeof(text), "%d", static_cast<int>(slot.ammo));
    const float size = std::min(Theme::kSmallTextSize * ctx.u, place.radius * 0.55f);
    const float width = TextWidth(ctx, size, text) + size * 0.7f;
    const float height = size * 1.12f;
    const ImVec2 min(place.center.x - width * 0.5f, place.center.y + place.radius * 0.82f - height * 0.5f);
    ctx.dl->AddRectFilled(min, ImVec2(min.x + width, min.y + height),
                          Theme::Color(Theme::kBackground, slot.alpha * 0.9f), height * 0.5f);
    const Theme::Rgb color = slot.ammo == 0 ? Theme::kTextSecondary
                             : slot.full    ? Theme::kWalletFull
                                            : Theme::kTextPrimary;
    DrawHudText(ctx, size, ImVec2(min.x + size * 0.35f, min.y + (height - size) * 0.5f), color,
                slot.alpha * (slot.ammo == 0 ? 0.7f : 1.0f), text);
}

void DrawItemButtons(const DrawCtx& ctx) {
    static constexpr Glyphs::Button kButtons[4] = { Glyphs::Button::B, Glyphs::Button::CLeft, Glyphs::Button::CDown,
                                                    Glyphs::Button::CRight };
    // The key sits on the outer side, so that the one of C-Left does not cover C-Down.
    static constexpr float kKeySide[4] = { 0.74f, -0.74f, 0.74f, 0.74f };
    const bool gameCube = CVarGetInteger(CVAR_COSMETIC("DefaultColorScheme"), COLORSCHEME_N64) == COLORSCHEME_GAMECUBE;
    const Theme::Rgb allC =
        CosmeticColor(CVAR_COSMETIC("HUD.CButtons.Changed"), CVAR_COSMETIC("HUD.CButtons.Value"), { 255, 160, 0 });
    const Theme::Rgb colors[4] = {
        CosmeticColor(CVAR_COSMETIC("HUD.BButton.Changed"), CVAR_COSMETIC("HUD.BButton.Value"),
                      gameCube ? Theme::Rgb{ 255, 30, 30 } : Theme::Rgb{ 0, 150, 0 }),
        CosmeticColor(CVAR_COSMETIC("HUD.CLeftButton.Changed"), CVAR_COSMETIC("HUD.CLeftButton.Value"), allC),
        CosmeticColor(CVAR_COSMETIC("HUD.CDownButton.Changed"), CVAR_COSMETIC("HUD.CDownButton.Value"), allC),
        CosmeticColor(CVAR_COSMETIC("HUD.CRightButton.Changed"), CVAR_COSMETIC("HUD.CRightButton.Value"), allC),
    };

    for (int i = 0; i < 4; i++) {
        const ItemSlot& slot = sItems.slots[i];
        if (slot.alpha <= 0.0f || (i == 0 && sItems.bLabel != nullptr)) {
            continue;
        }
        const ItemPlace place = PlaceOfItem(ctx, i);
        const ImVec2 c = place.center;
        const float r = place.radius;
        const bool empty = slot.item == ITEM_NONE;
        if (sItems.discs) {
            const float line = std::max(1.5f, r * 0.05f);
            const float fill = ctx.panelOpacity * (empty ? 0.6f : 1.0f);
            ctx.dl->AddCircleFilled(c, r, Theme::Color(Theme::kPanel, slot.alpha * fill), 48);
            ctx.dl->AddCircle(c, r - line * 0.5f,
                              Theme::Color(Theme::Mix(colors[i], Theme::kTextSecondary, 0.35f),
                                           slot.alpha * (empty ? 0.35f : 0.9f)),
                              48, line);
        }
        if (empty) {
            continue;
        }
        if (ImTextureID icon = Pause::detail::ItemIconTexture(slot.item)) {
            const float half = r * 0.84f;
            const int a = static_cast<int>(slot.alpha * (slot.ammo == 0 ? 0.5f : 1.0f) * 255.0f + 0.5f);
            ctx.dl->AddImage(icon, ImVec2(c.x - half, c.y - half), ImVec2(c.x + half, c.y + half), ImVec2(0, 0),
                             ImVec2(1, 1), IM_COL32(255, 255, 255, a));
        }
        if (slot.ammo >= 0) {
            DrawAmmo(ctx, place, slot);
        }
        const float key = std::min(32.0f * ctx.u, r * 0.62f);
        Glyphs::Draw(ctx.dl, c.x + kKeySide[i] * r - Glyphs::Width(kButtons[i], key) * 0.5f, c.y + r * 0.74f, key,
                     kButtons[i], slot.alpha);
    }

    if (sItems.bLabel != nullptr && sItems.slots[0].alpha > 0.0f) {
        // The other buttons are hidden meanwhile: the prompt takes the corner.
        const ItemPlace last = PlaceOfItem(ctx, 3);
        DrawPrompt(ctx, last.center.x + last.radius, PlaceOfItem(ctx, 0).center.y - PromptHeight(ctx) * 0.5f,
                   Glyphs::Button::B, sItems.bLabel, sItems.slots[0].alpha);
    }
    if (sItems.naviAlpha > 0.0f) {
        // The original button blinks; here the border of the prompt glows.
        const float glow = ctx.reducedMotion ? 0.8f : 0.55f + 0.4f * std::sin(static_cast<float>(ctx.time) * 5.0f);
        const ImVec2 anchor = PromptAnchor(ctx);
        DrawPrompt(ctx, anchor.x, anchor.y + PromptHeight(ctx) + Theme::kSpaceSm * ctx.u, Glyphs::Button::CUp, "Navi",
                   sItems.naviAlpha, glow);
    }
}

// Keys or pad buttons next to the original B and C buttons (not for the N64 look, where they are the buttons).
void DrawButtonKeys(const DrawCtx& ctx) {
    if (Glyphs::IsN64Style()) {
        return;
    }
    const InterfaceContext* interfaceCtx = &gPlayState->interfaceCtx;
    const struct {
        int index;
        Glyphs::Button button;
        int16_t alpha;
        const char* posType;
    } buttons[] = {
        { 0, Glyphs::Button::B, static_cast<int16_t>(interfaceCtx->bAlpha), CVAR_COSMETIC("HUD.BButton.PosType") },
        { 1, Glyphs::Button::CLeft, static_cast<int16_t>(interfaceCtx->cLeftAlpha),
          CVAR_COSMETIC("HUD.CLeftButton.PosType") },
        { 2, Glyphs::Button::CDown, static_cast<int16_t>(interfaceCtx->cDownAlpha),
          CVAR_COSMETIC("HUD.CDownButton.PosType") },
        { 3, Glyphs::Button::CRight, static_cast<int16_t>(interfaceCtx->cRightAlpha),
          CVAR_COSMETIC("HUD.CRightButton.PosType") },
    };
    const float h = 32.0f * ctx.u;
    for (const auto& b : buttons) {
        const float alpha = std::clamp(b.alpha / 255.0f, 0.0f, 1.0f);
        // Only where the button is drawn at its original place and holds something.
        if (alpha < 0.05f || gSaveContext.equips.buttonItems[b.index] == ITEM_NONE ||
            CVarGetInteger(b.posType, 0) != 0) {
            continue;
        }
        const float left = OTRGetDimensionFromRightEdge(R_ITEM_BTN_X(b.index));
        const float size = static_cast<float>(R_ITEM_BTN_WIDTH(b.index));
        const float bottom = static_cast<float>(R_ITEM_BTN_Y(b.index)) + size;
        const Point corner = Layout::N64ToScreen(ctx.image, left + size, bottom);
        const float w = Glyphs::Width(b.button, h);
        Glyphs::Draw(ctx.dl, corner.x - w * 0.55f, corner.y - h * 0.3f, h, b.button, alpha);
    }
}

// --- Timer, score and carrots -------------------------------------------------------------------------------------

float CounterPanelHeight(const DrawCtx& ctx) {
    return (Theme::kTextSize * 1.05f + Theme::kPanelPadding * 1.2f) * ctx.u;
}

float CounterPanelWidth(const DrawCtx& ctx, float iconW, const char* text) {
    return iconW + TextWidth(ctx, Theme::kTextSize * ctx.u, text) +
           (Theme::kPanelPadding * 2.0f + Theme::kSpaceSm) * ctx.u;
}

// A panel with room for an icon and a text next to it, starting at `min`. Returns the centre of the icon.
ImVec2 DrawCounterPanel(const DrawCtx& ctx, ImVec2 min, float iconW, const char* text, Theme::Rgb color, float alpha) {
    const float pad = Theme::kPanelPadding * ctx.u;
    const float textSize = Theme::kTextSize * ctx.u;
    const float height = CounterPanelHeight(ctx);
    DrawPanel(ctx, min, ImVec2(min.x + CounterPanelWidth(ctx, iconW, text), min.y + height), alpha);
    DrawHudText(ctx, textSize,
                ImVec2(min.x + pad + iconW + Theme::kSpaceSm * ctx.u, min.y + (height - textSize) * 0.5f), color,
                alpha, text);
    return ImVec2(min.x + pad + iconW * 0.5f, min.y + height * 0.5f);
}

void DrawTimer(const DrawCtx& ctx, const HeartsLayout& hearts) {
    char text[16];
    snprintf(text, sizeof(text), "%d:%02d", static_cast<int>(sClock.seconds / 60),
             static_cast<int>(sClock.seconds % 60));
    const Theme::Rgb color = sClock.late  ? Theme::kTimeLow
                             : sClock.sub ? Theme::kMagicPreview
                                          : Theme::kTextPrimary;
    const float size = Theme::kTextSize * ctx.u * 0.92f;

    // Same way as the original one: from the middle of the picture to its place below the hearts and the magic.
    constexpr float kStartX = 140.0f;
    constexpr float kRestX = 26.0f;
    const float way = ctx.reducedMotion ? 1.0f : std::clamp((kStartX - sClock.x) / (kStartX - kRestX), 0.0f, 1.0f);
    const float pad = Theme::kPanelPadding * ctx.u;
    const float space = Theme::kSpaceSm * ctx.u;
    float restY = hearts.origin.y + hearts.height + pad + space;
    if (gSaveContext.magicCapacity > 0) {
        const float extra = std::max(0.0f, (Theme::kSmallTextSize - Theme::kMagicHeight) * 0.5f * ctx.u);
        restY += pad * 2.0f + Theme::kMagicHeight * ctx.u + extra * 2.0f + space;
    }
    const float restX = ctx.frame.x + ctx.margin;
    const float startX = ctx.image.x + (ctx.image.w - CounterPanelWidth(ctx, size, text)) * 0.5f;
    const float startY = ctx.image.y + ctx.image.h * (80.0f / 240.0f);
    const ImVec2 min(startX + (restX - startX) * way, startY + (restY - startY) * way);
    const ImVec2 c = DrawCounterPanel(ctx, min, size, text, color, 1.0f);

    // Clock face: the long hand turns once a minute.
    const float r = size * 0.5f;
    const float line = std::max(1.5f, size * 0.1f);
    const ImU32 ink = Theme::Color(color, 1.0f);
    const float turn = static_cast<float>(sClock.seconds % 60) / 60.0f * 6.2832f;
    ctx.dl->AddCircle(c, r - line * 0.5f, ink, 28, line);
    ctx.dl->AddLine(c, ImVec2(c.x + std::sin(turn) * r * 0.62f, c.y - std::cos(turn) * r * 0.62f), ink, line * 0.9f);
    ctx.dl->AddLine(c, ImVec2(c.x + r * 0.36f, c.y), ink, line * 0.9f);
}

void DrawArcheryScore(const DrawCtx& ctx) {
    const float alpha = gPlayState->interfaceCtx.bAlpha / 255.0f;
    if (alpha <= 0.0f) {
        return;
    }
    char text[16];
    snprintf(text, sizeof(text), "%d", static_cast<int>(gSaveContext.minigameScore));
    const Point at = Layout::N64ToScreen(ctx.image, OTRGetDimensionFromRightEdge(WREG(32) + 28.0f), ZREG(15) - 2.0f);
    const float size = Theme::kTextSize * ctx.u * 0.92f;
    const ImVec2 c = DrawCounterPanel(ctx, ImVec2(at.x - (ctx.image.Right() - ctx.frame.Right()), at.y), size, text,
                                      Theme::kTextPrimary, std::min(alpha, 1.0f));
    // Target
    ctx.dl->AddCircleFilled(c, size * 0.5f, Theme::Color(Theme::kHealth, alpha), 28);
    ctx.dl->AddCircleFilled(c, size * 0.34f, Theme::Color(Theme::kTextPrimary, alpha), 24);
    ctx.dl->AddCircleFilled(c, size * 0.18f, Theme::Color(Theme::kHealth, alpha), 20);
}

// Carrots of the horse: the ones already used are dark.
void DrawCarrots(const DrawCtx& ctx) {
    const InterfaceContext* interfaceCtx = &gPlayState->interfaceCtx;
    const float alpha = std::clamp(interfaceCtx->aAlpha / 255.0f, 0.0f, 1.0f);
    ImTextureID icon = Pause::detail::CarrotTexture();
    if (alpha <= 0.0f || icon == nullptr) {
        return;
    }
    for (int i = 0; i < 6; i++) {
        const Point a = Layout::N64ToScreen(ctx.image, ZREG(14) + i * 16.0f, ZREG(15));
        const Point b = Layout::N64ToScreen(ctx.image, ZREG(14) + (i + 1) * 16.0f, ZREG(15) + 16.0f);
        const bool left = i < interfaceCtx->numHorseBoosts;
        const int light = left ? 255 : 40;
        ctx.dl->AddImage(icon, ImVec2(a.x, a.y), ImVec2(b.x, b.y), ImVec2(0, 0), ImVec2(1, 1),
                         IM_COL32(light, light, light, static_cast<int>(alpha * (left ? 255.0f : 150.0f))));
    }
}

// --- Hook registration ------------------------------------------------------------------------------------------

void RegisterModernHud() {
    const bool modern = IsModernMode();
    const bool hearts = modern && CVarGetInteger(CVAR_MODERN_HUD_HEARTS, 1);
    const bool magic = modern && CVarGetInteger(CVAR_MODERN_HUD_MAGIC, 1);
    const bool counters = modern && CVarGetInteger(CVAR_MODERN_HUD_COUNTERS, 1);
    const bool prompts = modern && CVarGetInteger(CVAR_MODERN_HUD_ACTION_PROMPTS, 1);
    sHudActive = hearts || magic || counters || prompts;
    sVisibleMask = 0;
    sAnim = AnimState();

    COND_HOOK(OnPlayDrawBegin, sHudActive, []() { sVisibleMask = 0; });
    COND_HOOK(OnPlayDestroy, sHudActive, []() {
        sVisibleMask = 0;
        sAnim = AnimState();
    });

    // Each hook fires exactly where Interface_Draw would draw the original element; returning false skips it.
    COND_VB_SHOULD(VB_RENDER_LIFE_METER, hearts, {
        sVisibleMask |= HUD_LIFE;
        *should = false;
    });
    COND_VB_SHOULD(VB_RENDER_MAGIC_METER, magic, {
        sVisibleMask |= HUD_MAGIC;
        *should = false;
    });
    COND_VB_SHOULD(VB_RENDER_RUPEE_COUNTER, counters, {
        sVisibleMask |= HUD_RUPEES;
        *should = false;
    });
    COND_VB_SHOULD(VB_RENDER_KEY_COUNTER, counters, {
        sVisibleMask |= HUD_KEYS;
        *should = false;
    });
    COND_VB_SHOULD(VB_RENDER_DO_ACTION_LABEL, prompts, {
        sVisibleMask |= HUD_ACTION;
        *should = false;
    });
    COND_VB_SHOULD(VB_DRAW_EPONA_BOOST_CARROTS, counters, {
        // The cheat that never uses them up hides them; the cosmetics editor may have moved them
        if (!CVarGetInteger(CVAR_CHEAT("InfiniteEponaBoost"), 0) &&
            !CVarGetInteger(CVAR_COSMETIC("HUD.Carrots.PosType"), 0)) {
            sVisibleMask |= HUD_CARROTS;
            *should = false;
        }
    });
    // Not in the pages of the pause, which show (or hide) the original buttons themselves.
    COND_VB_SHOULD(VB_RENDER_ITEM_BUTTONS, prompts, {
        sVisibleMask |= HUD_BUTTONS;
        if (ModernItemsWanted(gPlayState)) {
            sVisibleMask |= HUD_ITEMS;
            ReadItems(gPlayState);
            *should = false;
        }
    });
}

static RegisterShipInitFunc initFunc(RegisterModernHud,
                                     { CVAR_MODERN_MODE, CVAR_MODERN_HUD_HEARTS, CVAR_MODERN_HUD_MAGIC,
                                       CVAR_MODERN_HUD_COUNTERS, CVAR_MODERN_HUD_ACTION_PROMPTS });

} // namespace

bool IsHudActive() {
    return sHudActive;
}

void HudWindow::Draw() {
    // The Modern pause menu covers the screen and shows its own information.
    if (!sHudActive || gPlayState == nullptr || sVisibleMask == 0 || Pause::IsActive()) {
        return;
    }

    Rect image;
    if (!Overlay::ComputeGameImage(&image)) {
        return;
    }

    DrawCtx ctx;
    ctx.image = image;
    ctx.frame = Layout::ComputeHudFrame(image, CVarGetInteger(CVAR_MODERN_HUD_ULTRAWIDE_FULL, 1) != 0);
    ctx.u = Layout::ComputeUnit(ctx.frame, GetUiScale());
    ctx.margin = Layout::ComputeSafeMargin(ctx.frame);
    // Left edge of the item buttons (B, right-anchored like Interface_DrawItemButtons).
    float buttonsLeft = Layout::N64ToScreen(image, OTRGetDimensionFromRightEdge(R_ITEM_BTN_X(0)), 0.0f).x;
    if (sVisibleMask & HUD_ITEMS) {
        const ItemPlace b = PlaceOfItem(ctx, 0);
        buttonsLeft = b.center.x - b.radius;
    }
    ctx.topRightLimit = std::min(ctx.frame.Right() - ctx.margin, buttonsLeft - ctx.margin * 0.5f);
    ctx.panelOpacity = GetPanelOpacity();
    ctx.reducedMotion = IsReducedMotion();
    ctx.showValues = CVarGetInteger(CVAR_MODERN_HUD_SHOW_VALUES, 0) != 0;
    ctx.time = ImGui::GetTime();

    ctx.dl = Overlay::Begin("OOT Modern HUD", image);

    const HeartsLayout hearts = ComputeHeartsLayout(ctx);
    if (sVisibleMask & HUD_LIFE) {
        DrawHearts(ctx, hearts);
    }
    if (sVisibleMask & HUD_MAGIC) {
        DrawMagic(ctx, hearts);
    }
    const bool showKeys = (sVisibleMask & HUD_KEYS) && SceneShowsSmallKeys(gPlayState->sceneNum);
    if ((sVisibleMask & HUD_RUPEES) || showKeys) {
        DrawCounters(ctx, (sVisibleMask & HUD_RUPEES) != 0, showKeys);
    }
    if (sVisibleMask & HUD_TIMER) {
        DrawTimer(ctx, hearts);
    }
    if (sVisibleMask & HUD_SCORE) {
        DrawArcheryScore(ctx);
    }
    if (sVisibleMask & HUD_CARROTS) {
        DrawCarrots(ctx);
    }
    if (sVisibleMask & HUD_ACTION) {
        DrawActionPrompt(ctx);
    }
    if (sVisibleMask & HUD_ITEMS) {
        DrawItemButtons(ctx);
    } else if (sVisibleMask & HUD_BUTTONS) {
        DrawButtonKeys(ctx);
    }

    Overlay::End();
}

} // namespace Modern

using namespace Modern;

namespace {

// The counters are Modern and this one is where the original HUD puts it.
bool CounterWanted(const char* place, const char* margins) {
    return IsModernMode() && CVarGetInteger(CVAR_MODERN_HUD_COUNTERS, 1) != 0 && CVarGetInteger(place, 0) == 0 &&
           CVarGetInteger(margins, 0) == 0;
}

} // namespace

extern "C" bool ModernHud_Timer(int32_t timerId) {
    if (!CounterWanted(CVAR_COSMETIC("HUD.Timers.PosType"), CVAR_COSMETIC("HUD.Timers.UseMargins"))) {
        return false;
    }
    ClockState clock;
    clock.x = gSaveContext.timerX[timerId];
    clock.sub = gSaveContext.timerState == TIMER_STATE_OFF;
    clock.seconds = std::max<int32_t>(clock.sub ? gSaveContext.subTimerSeconds : gSaveContext.timerSeconds, 0);
    clock.late = clock.seconds < 10 && (clock.sub ? gSaveContext.subTimerState <= SUBTIMER_STATE_RESPAWN
                                                  : gSaveContext.timerState <= TIMER_STATE_STOP);
    sClock = clock;
    sVisibleMask |= HUD_TIMER;
    return true;
}

extern "C" int16_t ModernHud_MinimapMargin(void) {
    if (!IsModernMode() || CVarGetInteger(CVAR_MODERN_HUD_ULTRAWIDE_FULL, 1) != 0 ||
        CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosType"), 0) != 0) {
        return 0;
    }
    const float right = OTRGetDimensionFromRightEdge(SCREEN_WIDTH);
    const Rect picture = { 0.0f, 0.0f, (right - SCREEN_WIDTH * 0.5f) * 2.0f, SCREEN_HEIGHT };
    return static_cast<int16_t>(Layout::ComputeHudFrame(picture, false).Right() - picture.Right());
}

extern "C" bool ModernHud_ArcheryScore(void) {
    if (!CounterWanted(CVAR_COSMETIC("HUD.ArcheryScore.PosType"), CVAR_COSMETIC("HUD.ArcheryScore.UseMargins"))) {
        return false;
    }
    sVisibleMask |= HUD_SCORE;
    return true;
}
