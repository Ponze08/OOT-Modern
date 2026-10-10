#include "ModernHud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <imgui_internal.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>

#include "ModernLayout.h"
#include "ModernSettings.h"
#include "ModernStrings.h"
#include "ModernTheme.h"
#include "soh/Enhancements/cosmetics/cosmeticsTypes.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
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
uint32_t OTRGetGameRenderWidth();
uint32_t OTRGetGameRenderHeight();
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

constexpr int16_t kHealthPerHeart = 0x10;
constexpr int32_t kHeartsPerRow = 10;
constexpr double kDamageFlashSeconds = 0.35;

struct DrawCtx {
    ImDrawList* dl = nullptr;
    ImFont* font = nullptr;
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
    return ctx.font->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
}

void DrawHudText(const DrawCtx& ctx, float size, ImVec2 pos, Theme::Rgb color, float alpha, const char* text) {
    const float shadow = std::max(1.0f, 1.5f * ctx.u);
    ctx.dl->AddText(ctx.font, size, ImVec2(pos.x + shadow, pos.y + shadow), Theme::Color(Theme::kOutline, alpha * 0.8f),
                    text);
    ctx.dl->AddText(ctx.font, size, pos, Theme::Color(color, alpha), text);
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

void FormatHealthValue(const DrawCtx& ctx, char* buf, size_t len) {
    const int32_t health = std::max<int32_t>(gSaveContext.health, 0);
    const int32_t whole = health / kHealthPerHeart;
    const int32_t quarters = (health % kHealthPerHeart) / 4;
    const int32_t capacity = gSaveContext.healthCapacity / kHealthPerHeart;
    // Quarter glyphs (Latin-1) when the HUD font has them, otherwise a decimal value.
    static const unsigned int kQuarterCodepoints[] = { 0, 0xBC, 0xBD, 0xBE };
    static const char* kQuarterUtf8[] = { "", "\xC2\xBC", "\xC2\xBD", "\xC2\xBE" };
    if (quarters == 0) {
        snprintf(buf, len, "%d/%d", whole, capacity);
    } else if (ctx.font->FindGlyphNoFallback(static_cast<ImWchar>(kQuarterCodepoints[quarters])) != nullptr) {
        snprintf(buf, len, "%d%s/%d", whole, kQuarterUtf8[quarters], capacity);
    } else {
        snprintf(buf, len, "%d.%02d/%d", whole, quarters * 25, capacity);
    }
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
        FormatHealthValue(ctx, valueText, sizeof(valueText));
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
        ctx.dl->AddPolyline(path.Data, path.Size, Theme::Color(border, alpha), ImDrawFlags_Closed, outlineThickness);

        // Low health: accent ring on the current heart, pulsing or static (not color-only: shape + thickness)
        if (critical && i == currentHeart) {
            const float ringAlpha = ctx.reducedMotion ? 1.0f : 0.45f + 0.55f * pulse;
            BuildHeartPath(path, pos, layout.size, scale + 0.16f);
            ctx.dl->AddPolyline(path.Data, path.Size, Theme::Color(Theme::kAccent, alpha * ringAlpha),
                                ImDrawFlags_Closed, std::max(1.5f, 2.4f * ctx.u));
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
    const float hw = height * 0.32f;
    const float hh = height * 0.5f;
    const float shoulder = height * 0.22f;
    const ImVec2 pts[6] = {
        ImVec2(center.x, center.y - hh),             ImVec2(center.x + hw, center.y - hh + shoulder),
        ImVec2(center.x + hw, center.y + hh - shoulder), ImVec2(center.x, center.y + hh),
        ImVec2(center.x - hw, center.y + hh - shoulder), ImVec2(center.x - hw, center.y - hh + shoulder),
    };
    ctx.dl->AddConvexPolyFilled(pts, 6, Theme::Color(color, alpha));
    // Facet highlight
    const ImVec2 facet[4] = { ImVec2(center.x, center.y - hh * 0.55f), ImVec2(center.x + hw * 0.45f, center.y),
                              ImVec2(center.x, center.y + hh * 0.55f), ImVec2(center.x - hw * 0.45f, center.y) };
    ctx.dl->AddConvexPolyFilled(facet, 4, Theme::Color(Theme::kTextPrimary, alpha * 0.35f));
    ctx.dl->AddPolyline(pts, 6, Theme::Color(Theme::kOutline, alpha), ImDrawFlags_Closed, std::max(1.0f, 1.6f * ctx.u));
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

// --- Action prompt ----------------------------------------------------------------------------------------------

void DrawActionPrompt(const DrawCtx& ctx) {
    InterfaceContext* interfaceCtx = &gPlayState->interfaceCtx;
    const char* label = DoActionLabel(interfaceCtx->unk_1F0);
    if (label == nullptr) {
        return;
    }
    const float alpha = interfaceCtx->aAlpha / 255.0f;
    if (alpha <= 0.0f) {
        return;
    }

    // Original A-button color rules (z_parameter.c Interface_Draw): custom color, else N64/GameCube scheme.
    const bool gameCube =
        CVarGetInteger(CVAR_COSMETIC("DefaultColorScheme"), COLORSCHEME_N64) == COLORSCHEME_GAMECUBE;
    const Theme::Rgb aColor = CosmeticColor(CVAR_COSMETIC("HUD.AButton.Changed"), CVAR_COSMETIC("HUD.AButton.Value"),
                                            gameCube ? Theme::Rgb{ 0, 200, 50 } : Theme::Rgb{ 90, 90, 255 });

    // Anchor: right edge and bottom of the original C-button cluster (C-Right x, C-Down y), mapped to the screen.
    const float clusterRightN64 = OTRGetDimensionFromRightEdge(R_ITEM_BTN_X(3)) + R_ITEM_BTN_WIDTH(3);
    const float clusterBottomN64 = static_cast<float>(R_ITEM_BTN_Y(2) + R_ITEM_BTN_WIDTH(2)) + 4.0f;
    const Point anchor = Layout::N64ToScreen(ctx.image, clusterRightN64, clusterBottomN64);

    const float pad = Theme::kPanelPadding * ctx.u;
    const float textSize = Theme::kTextSize * ctx.u;
    const float glyph = Theme::kButtonGlyph * ctx.u;
    const float textW = TextWidth(ctx, textSize, label);
    const float height = std::max(glyph, textSize) + pad;
    const float width = pad * 0.6f + glyph + Theme::kSpaceSm * ctx.u + textW + pad;
    const float right = std::min(anchor.x, ctx.image.Right() - ctx.margin);
    const ImVec2 min(std::max(right - width, ctx.image.x + ctx.margin), anchor.y);
    const ImVec2 max(min.x + width, min.y + height);

    DrawPanel(ctx, min, max, alpha);
    const ImVec2 glyphCenter(min.x + pad * 0.6f + glyph * 0.5f, min.y + height * 0.5f);
    ctx.dl->AddCircleFilled(glyphCenter, glyph * 0.5f, Theme::Color(aColor, alpha), 24);
    ctx.dl->AddCircle(glyphCenter, glyph * 0.5f, Theme::Color(Theme::kOutline, alpha), 24,
                      std::max(1.0f, 1.5f * ctx.u));
    const float letterSize = glyph * 0.72f;
    const float letterW = TextWidth(ctx, letterSize, "A");
    ctx.dl->AddText(ctx.font, letterSize, ImVec2(glyphCenter.x - letterW * 0.5f, glyphCenter.y - letterSize * 0.5f),
                    Theme::Color(Theme::kTextPrimary, alpha), "A");
    const ImVec2 labelPos(glyphCenter.x + glyph * 0.5f + Theme::kSpaceSm * ctx.u, min.y + (height - textSize) * 0.5f);
    DrawHudText(ctx, textSize, labelPos, Theme::kTextPrimary, alpha, label);
}

// --- Game image rectangle ---------------------------------------------------------------------------------------

int32_t ComputeIntegerScaleFactor(const Rect& window, uint32_t renderW, uint32_t renderH) {
    // Mirrors Fast3dGui::GetIntegerScaleFactor (private in libultraship).
    if (renderW == 0 || renderH == 0 || window.w <= 0.0f) {
        return 1;
    }
    const bool windowWiderThanRender = (window.h / window.w) < (static_cast<float>(renderH) / renderW);
    int32_t factor;
    if (!CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".IntegerScale.FitAutomatically", 0)) {
        factor = CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".IntegerScale.Factor", 1);
        if (CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".IntegerScale.NeverExceedBounds", 1)) {
            const int32_t limit = windowWiderThanRender
                                      ? static_cast<int32_t>(window.h) / static_cast<int32_t>(renderH)
                                      : static_cast<int32_t>(window.w) / static_cast<int32_t>(renderW);
            factor = std::min(factor, limit);
        }
    } else {
        factor = windowWiderThanRender ? static_cast<int32_t>(window.h) / static_cast<int32_t>(renderH)
                                       : static_cast<int32_t>(window.w) / static_cast<int32_t>(renderW);
        factor += CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".IntegerScale.ExceedBoundsBy", 0);
    }
    return std::max(factor, 1);
}

bool ComputeGameImage(Rect* outImage) {
    ImGuiWindow* gameWindow = ImGui::FindWindowByName("Main Game");
    if (gameWindow == nullptr || !gameWindow->WasActive) {
        return false;
    }
    const Rect window = { gameWindow->Pos.x, gameWindow->Pos.y, gameWindow->Size.x, gameWindow->Size.y };
    Layout::GameImageParams params;
    params.lowResMode = CVarGetInteger(CVAR_LOW_RES_MODE, 0);
    params.advancedResolution = CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".Enabled", 0) != 0;
    params.pixelPerfect = CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".PixelPerfectMode", 0) != 0;
    params.ignoreAspectCorrection = CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".IgnoreAspectCorrection", 0) != 0;
    if (params.advancedResolution) {
        params.renderWidth = OTRGetGameRenderWidth();
        params.renderHeight = OTRGetGameRenderHeight();
        if (params.pixelPerfect) {
            params.integerScaleFactor = ComputeIntegerScaleFactor(window, params.renderWidth, params.renderHeight);
        }
    }
    *outImage = Layout::ComputeGameImageRect(window, params);
    return !outImage->IsEmpty();
}

// The HUD belongs to the game image: keep it directly above the dock host that contains "Main Game"
// and below every other ImGui window (port menu, trackers, popups), whatever their creation order.
void KeepBehindOtherWindows(ImGuiWindow* self) {
    ImGuiWindow* deck = ImGui::FindWindowByName("Main - Deck");
    if (deck == nullptr) {
        return;
    }
    ImVector<ImGuiWindow*>& windows = ImGui::GetCurrentContext()->Windows;
    const int deckIndex = windows.index_from_ptr(windows.find(deck));
    // Child and docked windows render with their root (docked "Main Game" belongs to the deck), so only
    // the first root window above the deck matters.
    for (int i = deckIndex + 1; i < windows.Size; i++) {
        ImGuiWindow* candidate = windows[i];
        if (candidate->RootWindow != candidate) {
            continue;
        }
        if (candidate != self) {
            ImGui::BringWindowToDisplayBehind(self, candidate);
        }
        return;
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
}

static RegisterShipInitFunc initFunc(RegisterModernHud,
                                     { CVAR_MODERN_MODE, CVAR_MODERN_HUD_HEARTS, CVAR_MODERN_HUD_MAGIC,
                                       CVAR_MODERN_HUD_COUNTERS, CVAR_MODERN_HUD_ACTION_PROMPTS });

} // namespace

bool IsHudActive() {
    return sHudActive;
}

void HudWindow::Draw() {
    if (!sHudActive || gPlayState == nullptr || sVisibleMask == 0) {
        return;
    }

    Rect image;
    if (!ComputeGameImage(&image)) {
        return;
    }

    DrawCtx ctx;
    ctx.image = image;
    ctx.frame = Layout::ComputeHudFrame(image, CVarGetInteger(CVAR_MODERN_HUD_ULTRAWIDE_FULL, 0) != 0);
    ctx.u = Layout::ComputeUnit(ctx.frame, GetUiScale());
    ctx.margin = Layout::ComputeSafeMargin(ctx.frame);
    // Left edge of the classic B/A/C cluster (B button, right-anchored like Interface_DrawItemButtons).
    const Point buttonsLeft = Layout::N64ToScreen(image, OTRGetDimensionFromRightEdge(R_ITEM_BTN_X(0)), 0.0f);
    ctx.topRightLimit = std::min(ctx.frame.Right() - ctx.margin, buttonsLeft.x - ctx.margin * 0.5f);
    ctx.panelOpacity = GetPanelOpacity();
    ctx.reducedMotion = IsReducedMotion();
    ctx.showValues = CVarGetInteger(CVAR_MODERN_HUD_SHOW_VALUES, 0) != 0;
    ctx.time = ImGui::GetTime();
    ctx.font = (OTRGlobals::Instance != nullptr && OTRGlobals::Instance->fontStandardLargest != nullptr)
                   ? OTRGlobals::Instance->fontStandardLargest
                   : ImGui::GetFont();

    ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
    ImGui::SetNextWindowPos(ImVec2(image.x, image.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(image.w, image.h), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("OOT Modern HUD", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar(2);
    KeepBehindOtherWindows(ImGui::GetCurrentWindow());
    ctx.dl = ImGui::GetWindowDrawList();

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
    if (sVisibleMask & HUD_ACTION) {
        DrawActionPrompt(ctx);
    }

    ImGui::End();
}

} // namespace Modern
