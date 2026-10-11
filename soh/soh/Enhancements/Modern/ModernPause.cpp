#include "ModernPause.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <fast/Fast3dGui.h>
#include <imgui.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>

#include "ModernFonts.h"
#include "ModernOverlay.h"
#include "ModernSettings.h"
#include "ModernStrings.h"
#include "ModernTheme.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"
#include "soh/SohGui/ImGuiUtils.h"
#include "soh/util.h"

extern "C" {
#include "z64.h"
#include "functions.h"
#include "macros.h"
#include "variables.h"
#include "src/overlays/misc/ovl_kaleido_scope/z_kaleido_scope.h"
extern PlayState* gPlayState;
// Declared for C only in OTRGlobals.h.
float OTRGetDimensionFromRightEdge(float v);
}

namespace Modern::Pause {

namespace {

using Layout::Point;
using Layout::Rect;

bool sOn = false;
bool sReplaced = false; // KaleidoScope_Draw asked and the original pages were clipped this frame

constexpr Theme::Rgb kCButtonColor = { 255, 200, 0 };
constexpr Theme::Rgb kAButtonColor = { 90, 90, 255 };
constexpr Theme::Rgb kBButtonColor = { 0, 160, 70 };

// Same tables as z_kaleido_equipment.c (static there).
const uint8_t kChildUpgrades[4] = { UPG_BULLET_BAG, UPG_BOMB_BAG, UPG_STRENGTH, UPG_SCALE };
const uint8_t kAdultUpgrades[4] = { UPG_QUIVER, UPG_BOMB_BAG, UPG_STRENGTH, UPG_SCALE };
const uint8_t kChildUpgradeItemBases[4] = { ITEM_BULLET_BAG_30, ITEM_BOMB_BAG_20, ITEM_BRACELET, ITEM_SCALE_SILVER };
const uint8_t kAdultUpgradeItemBases[4] = { ITEM_QUIVER_30, ITEM_BOMB_BAG_20, ITEM_BRACELET, ITEM_SCALE_SILVER };

bool ModernHandles(const PauseContext* pauseCtx) {
    return pauseCtx->state == 6 && pauseCtx->debugState == 0 &&
           (pauseCtx->pageIndex == PAUSE_ITEM || pauseCtx->pageIndex == PAUSE_EQUIP);
}

std::shared_ptr<Fast::Fast3dGui> Gui() {
    return std::dynamic_pointer_cast<Fast::Fast3dGui>(Ship::Context::GetRawInstance()->GetWindow()->GetGui());
}

ImTextureID ItemTexture(int32_t itemId) {
    const char* name = GetTextureForItemId(static_cast<uint32_t>(itemId));
    auto gui = Gui();
    if (name == nullptr || gui == nullptr) {
        return nullptr;
    }
    return gui->GetTextureByName(name);
}

float TextWidth(float size, const char* text) {
    return FontForSize(size)->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
}

void Text(ImDrawList* dl, float size, ImVec2 pos, Theme::Rgb color, float alpha, const char* text) {
    ImFont* font = FontForSize(size);
    const float shadow = std::max(1.0f, size * 0.05f);
    dl->AddText(font, size, ImVec2(pos.x + shadow, pos.y + shadow), Theme::Color(Theme::kOutline, alpha * 0.7f), text);
    dl->AddText(font, size, pos, Theme::Color(color, alpha), text);
}

void Tile(ImDrawList* dl, ImVec2 min, ImVec2 max, float u, float alpha, bool focused, double now, bool reducedMotion) {
    const float rounding = 12.0f * u;
    dl->AddRectFilled(min, max, Theme::Color(Theme::kPanel, alpha * (focused ? 0.92f : 0.7f)), rounding);
    if (focused) {
        const float glow = reducedMotion ? 1.0f : 0.75f + 0.25f * std::sin(static_cast<float>(now) * 5.0f);
        dl->AddRect(min, max, Theme::Color(Theme::kAccent, alpha * glow), rounding, 0, std::max(2.0f, 3.5f * u));
    } else {
        dl->AddRect(min, max, Theme::Color(Theme::kTextSecondary, alpha * 0.22f), rounding, 0, std::max(1.0f, u));
    }
}

void Icon(ImDrawList* dl, int32_t itemId, ImVec2 center, float size, bool greyed, float alpha) {
    ImTextureID tex = ItemTexture(itemId);
    if (tex == nullptr) {
        return;
    }
    const ImU32 tint = greyed ? IM_COL32(110, 110, 110, static_cast<int>(alpha * 255.0f))
                              : IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.0f));
    dl->AddImage(tex, ImVec2(center.x - size * 0.5f, center.y - size * 0.5f),
                 ImVec2(center.x + size * 0.5f, center.y + size * 0.5f), ImVec2(0, 0), ImVec2(1, 1), tint);
}

void Glyph(ImDrawList* dl, ImVec2 center, float diameter, const char* label, Theme::Rgb color, float alpha) {
    dl->AddCircleFilled(center, diameter * 0.5f, Theme::Color(color, alpha), 32);
    const float size = diameter * (strlen(label) > 1 ? 0.5f : 0.66f);
    dl->AddText(FontForSize(size), size, ImVec2(center.x - TextWidth(size, label) * 0.5f, center.y - size * 0.55f),
                Theme::Color(color.r + color.g > 400 ? Theme::kBackground : Theme::kTextPrimary, alpha), label);
}

// Small C-button badge with an arrow (0 = left, 1 = down, 2 = right), like the classic C buttons.
void CBadge(ImDrawList* dl, ImVec2 center, float diameter, int direction, float alpha) {
    dl->AddCircleFilled(center, diameter * 0.5f, Theme::Color(kCButtonColor, alpha), 24);
    dl->AddCircle(center, diameter * 0.5f, Theme::Color(Theme::kOutline, alpha), 24, std::max(1.0f, diameter * 0.06f));
    const float r = diameter * 0.26f;
    ImVec2 a, b, c;
    if (direction == 0) {
        a = ImVec2(center.x - r, center.y);
        b = ImVec2(center.x + r * 0.7f, center.y - r);
        c = ImVec2(center.x + r * 0.7f, center.y + r);
    } else if (direction == 1) {
        a = ImVec2(center.x, center.y + r);
        b = ImVec2(center.x - r, center.y - r * 0.7f);
        c = ImVec2(center.x + r, center.y - r * 0.7f);
    } else {
        a = ImVec2(center.x + r, center.y);
        b = ImVec2(center.x - r * 0.7f, center.y - r);
        c = ImVec2(center.x - r * 0.7f, center.y + r);
    }
    dl->AddTriangleFilled(a, b, c, Theme::Color(Theme::kBackground, alpha));
}

bool AmmoAtMax(int32_t item, int32_t ammo) {
    switch (item) {
        case ITEM_BOMB:
            return ammo == CUR_CAPACITY(UPG_BOMB_BAG);
        case ITEM_BOW:
            return ammo == CUR_CAPACITY(UPG_QUIVER);
        case ITEM_SLINGSHOT:
            return ammo == CUR_CAPACITY(UPG_BULLET_BAG);
        case ITEM_STICK:
            return ammo == CUR_CAPACITY(UPG_STICKS);
        case ITEM_NUT:
            return ammo == CUR_CAPACITY(UPG_NUTS);
        case ITEM_BOMBCHU:
            return ammo == 50;
        case ITEM_BEAN:
            return ammo == 15;
        default:
            return false;
    }
}

// --- Layout shared by both pages ---------------------------------------------------------------------------------

struct PauseLayout {
    Rect image;
    Rect frame;
    float u = 1.0f;
    float m = 0.0f;
    float alpha = 1.0f;
    double now = 0.0;
    bool reducedMotion = false;
    ImVec2 clusterMin; // classic B/A/C buttons, kept visible for C assignment feedback
    ImVec2 clusterMax;
    float contentTop = 0.0f;
    float contentBottom = 0.0f;
};

void DrawDim(ImDrawList* dl, const PauseLayout& L) {
    const ImU32 dim = Theme::Color(Theme::kBackground, L.alpha * 0.55f);
    const Rect& im = L.image;
    // Everything except the classic button cluster.
    dl->AddRectFilled(ImVec2(im.x, im.y), ImVec2(im.Right(), L.clusterMin.y), dim);
    dl->AddRectFilled(ImVec2(im.x, L.clusterMax.y), ImVec2(im.Right(), im.Bottom()), dim);
    dl->AddRectFilled(ImVec2(im.x, L.clusterMin.y), ImVec2(L.clusterMin.x, L.clusterMax.y), dim);
    dl->AddRectFilled(ImVec2(L.clusterMax.x, L.clusterMin.y), ImVec2(im.Right(), L.clusterMax.y), dim);
}

void DrawTabs(ImDrawList* dl, const PauseLayout& L, int pageIndex, int specialPos) {
    const Str labels[4] = { Str::PauseTabItems, Str::PauseTabMap, Str::PauseTabQuest, Str::PauseTabEquipment };
    const float u = L.u;
    const float glyph = 38.0f * u;
    const float left = L.frame.x + L.m;
    const float right = std::min(L.clusterMin.x - L.m * 0.5f, L.frame.Right() - L.m);
    const float y = L.frame.y + L.m;
    const float tabH = 54.0f * u;
    const float gap = 10.0f * u;
    const float tabsLeft = left + glyph + 14.0f * u;
    const float tabsRight = right - glyph - 14.0f * u;
    const float tabW = std::max(80.0f * u, (tabsRight - tabsLeft - 3 * gap) / 4.0f);

    // Z / R page hints (they also mirror the left/right page arrows of the cursor).
    const float zX = left + glyph * 0.5f;
    const float rX = tabsLeft + 4 * tabW + 3 * gap + 14.0f * u + glyph * 0.5f;
    Glyph(dl, ImVec2(zX, y + tabH * 0.5f), glyph, "Z", Theme::kTextSecondary,
          L.alpha * (specialPos == PAUSE_CURSOR_PAGE_LEFT ? 1.0f : 0.8f));
    Glyph(dl, ImVec2(rX, y + tabH * 0.5f), glyph, "R", Theme::kTextSecondary,
          L.alpha * (specialPos == PAUSE_CURSOR_PAGE_RIGHT ? 1.0f : 0.8f));
    if (specialPos == PAUSE_CURSOR_PAGE_LEFT || specialPos == PAUSE_CURSOR_PAGE_RIGHT) {
        const float cx = specialPos == PAUSE_CURSOR_PAGE_LEFT ? zX : rX;
        dl->AddCircle(ImVec2(cx, y + tabH * 0.5f), glyph * 0.62f, Theme::Color(Theme::kAccent, L.alpha), 32,
                      std::max(2.0f, 3.0f * u));
    }

    for (int i = 0; i < 4; i++) {
        const ImVec2 min(tabsLeft + i * (tabW + gap), y);
        const ImVec2 max(min.x + tabW, y + tabH);
        const bool active = i == pageIndex;
        dl->AddRectFilled(min, max, Theme::Color(active ? Theme::kPanel : Theme::kBackground, L.alpha * 0.85f),
                          10.0f * u);
        if (active) {
            dl->AddRectFilled(ImVec2(min.x + 12.0f * u, max.y - 5.0f * u), ImVec2(max.x - 12.0f * u, max.y),
                              Theme::Color(Theme::kAccent, L.alpha), 3.0f * u);
        }
        const char* label = Tr(labels[i]);
        float ts = 28.0f * u;
        while (ts > 14.0f * u && TextWidth(ts, label) > tabW - 16.0f * u) {
            ts -= 1.0f * u;
        }
        Text(dl, ts, ImVec2((min.x + max.x - TextWidth(ts, label)) * 0.5f, min.y + (tabH - ts) * 0.5f - 2.0f * u),
             active ? Theme::kTextPrimary : Theme::kTextSecondary, L.alpha, label);
    }
}

float DrawHint(ImDrawList* dl, ImVec2 pos, float u, const char* letter, Theme::Rgb color, const char* label,
               float alpha) {
    const float glyph = 34.0f * u;
    const float ts = 26.0f * u;
    Glyph(dl, ImVec2(pos.x + glyph * 0.5f, pos.y + glyph * 0.5f), glyph, letter, color, alpha);
    Text(dl, ts, ImVec2(pos.x + glyph + 8.0f * u, pos.y + (glyph - ts) * 0.5f), Theme::kTextPrimary, alpha, label);
    return glyph + 8.0f * u + TextWidth(ts, label);
}

void DrawHintBar(ImDrawList* dl, const PauseLayout& L, bool itemsPage) {
    const float u = L.u;
    float x = L.frame.x + L.m;
    const float y = L.frame.Bottom() - L.m - 34.0f * u;
    const float gap = 30.0f * u;
    if (itemsPage) {
        x += DrawHint(dl, ImVec2(x, y), u, "C", kCButtonColor, Tr(Str::PauseHintAssign), L.alpha) + gap;
    } else {
        x += DrawHint(dl, ImVec2(x, y), u, "A", kAButtonColor, Tr(Str::PauseHintEquip), L.alpha) + gap;
    }
    x += DrawHint(dl, ImVec2(x, y), u, "B", kBButtonColor, Tr(Str::PauseHintSave), L.alpha) + gap;
    DrawHint(dl, ImVec2(x, y), u, "St", Theme::kTextSecondary, Tr(Str::PauseHintClose), L.alpha);
}

// Detail panel: large icon, original item name (game language), state line.
void DrawDetail(ImDrawList* dl, const PauseLayout& L, ImVec2 min, ImVec2 max, int32_t itemId, const char* stateLine,
                Theme::Rgb stateColor) {
    const float u = L.u;
    dl->AddRectFilled(min, max, Theme::Color(Theme::kPanel, L.alpha * 0.85f), 14.0f * u);
    dl->AddRect(min, max, Theme::Color(Theme::kTextSecondary, L.alpha * 0.22f), 14.0f * u, 0, std::max(1.0f, u));
    if (itemId == PAUSE_ITEM_NONE || itemId < 0 || itemId >= ITEM_NONE_FE) {
        return;
    }
    const float pad = 26.0f * u;
    const float iconSize = std::min(150.0f * u, (max.x - min.x) * 0.5f);
    const bool greyed = !CHECK_AGE_REQ_ITEM(itemId);
    Icon(dl, itemId, ImVec2((min.x + max.x) * 0.5f, min.y + pad + iconSize * 0.5f), iconSize, greyed, L.alpha);
    // SohUtils::GetItemName covers the vanilla item table (ids 0..0x9D) and logs for anything else.
    static const std::string kNoName;
    const std::string& name = itemId <= 0x9D ? SohUtils::GetItemName(itemId) : kNoName;
    float ts = 38.0f * u;
    while (ts > 18.0f * u && TextWidth(ts, name.c_str()) > max.x - min.x - pad * 2.0f) {
        ts -= 1.0f * u;
    }
    const float nameY = min.y + pad * 2.0f + iconSize;
    Text(dl, ts, ImVec2((min.x + max.x - TextWidth(ts, name.c_str())) * 0.5f, nameY), Theme::kTextPrimary, L.alpha,
         name.c_str());
    if (greyed) {
        stateLine = Tr(Str::PauseWrongAge);
        stateColor = Theme::kTextSecondary;
    }
    if (stateLine != nullptr) {
        float ss = 26.0f * u;
        while (ss > 14.0f * u && TextWidth(ss, stateLine) > max.x - min.x - pad * 2.0f) {
            ss -= 1.0f * u;
        }
        Text(dl, ss, ImVec2((min.x + max.x - TextWidth(ss, stateLine)) * 0.5f, nameY + ts + 14.0f * u), stateColor,
             L.alpha, stateLine);
    }
}

// --- Items page --------------------------------------------------------------------------------------------------

void DrawItemsPage(ImDrawList* dl, const PauseLayout& L, const PauseContext* pauseCtx) {
    const float u = L.u;
    const int cols = 6;
    const int rows = 4;
    const float gap = 12.0f * u;
    const float left = L.frame.x + L.m;
    const float availH = L.contentBottom - L.contentTop;
    const float gridMaxW = (L.frame.w - 2.0f * L.m) * 0.62f;
    const float tile =
        std::min({ 120.0f * u, (gridMaxW - (cols - 1) * gap) / cols, (availH - (rows - 1) * gap) / rows });
    const bool cursorOnGrid = pauseCtx->cursorSpecialPos == 0;
    const int cursorSlot = pauseCtx->cursorPoint[PAUSE_ITEM];

    for (int slot = 0; slot < 24; slot++) {
        const ImVec2 min(left + (slot % cols) * (tile + gap), L.contentTop + (slot / cols) * (tile + gap));
        const ImVec2 max(min.x + tile, min.y + tile);
        const bool focused = cursorOnGrid && slot == cursorSlot;
        Tile(dl, min, max, u, L.alpha, focused, L.now, L.reducedMotion);
        const int32_t item = gSaveContext.inventory.items[slot];
        if (item == ITEM_NONE) {
            continue;
        }
        const bool greyed = !CHECK_AGE_REQ_SLOT(slot) || !CHECK_AGE_REQ_ITEM(item);
        const float iconSize = tile * (focused ? 0.8f : 0.72f);
        Icon(dl, item, ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f), iconSize, greyed, L.alpha);

        if (slot < 15 && gAmmoItems[slot] != ITEM_NONE) {
            const int32_t ammo = AMMO(item);
            char text[8];
            snprintf(text, sizeof(text), "%d", ammo);
            const float ts = 24.0f * u;
            const Theme::Rgb color = greyed      ? Theme::kTextSecondary
                                     : ammo == 0 ? Theme::kTextSecondary
                                     : AmmoAtMax(item, ammo) ? Theme::kWalletFull
                                                             : Theme::kTextPrimary;
            Text(dl, ts, ImVec2(max.x - 8.0f * u - TextWidth(ts, text), max.y - 6.0f * u - ts), color, L.alpha, text);
        }
    }

    // Items currently on C-Left / C-Down / C-Right
    for (int c = 0; c < 3; c++) {
        const uint8_t buttonItem = gSaveContext.equips.buttonItems[c + 1];
        if (buttonItem == ITEM_NONE || (buttonItem >= ITEM_SHIELD_DEKU && buttonItem <= ITEM_BOOTS_HOVER)) {
            continue;
        }
        const int slot = gSaveContext.equips.cButtonSlots[c];
        if (slot < 0 || slot >= 24) {
            continue;
        }
        const ImVec2 min(left + (slot % cols) * (tile + gap), L.contentTop + (slot / cols) * (tile + gap));
        const float d = tile * 0.3f;
        CBadge(dl, ImVec2(min.x + d * 0.55f, min.y + d * 0.55f), d, c, L.alpha);
    }

    const float detailLeft = left + cols * tile + (cols - 1) * gap + 28.0f * u;
    const ImVec2 dmin(detailLeft, std::max(L.contentTop, L.clusterMax.y + L.m * 0.5f));
    const ImVec2 dmax(L.frame.Right() - L.m, L.contentTop + rows * tile + (rows - 1) * gap);
    if (dmax.x - dmin.x > 160.0f * u && dmax.y - dmin.y > 160.0f * u) {
        const int32_t item = cursorOnGrid ? pauseCtx->cursorItem[PAUSE_ITEM] : PAUSE_ITEM_NONE;
        DrawDetail(dl, L, dmin, dmax, item, item != PAUSE_ITEM_NONE ? Tr(Str::PauseAssignLine) : nullptr,
                   Theme::kAccent);
    }
}

// --- Equipment page ----------------------------------------------------------------------------------------------

void DrawEquipmentPage(ImDrawList* dl, const PauseLayout& L, const PauseContext* pauseCtx) {
    const float u = L.u;
    const float gap = 12.0f * u;
    const float labelW = 170.0f * u;
    const float left = L.frame.x + L.m + labelW;
    const float availH = L.contentBottom - L.contentTop;
    const float gridMaxW = (L.frame.w - 2.0f * L.m) * 0.62f - labelW;
    const float tile = std::min({ 128.0f * u, (gridMaxW - 3 * gap) / 4.0f, (availH - 3 * gap) / 4.0f });
    const bool cursorOnGrid = pauseCtx->cursorSpecialPos == 0;
    const bool child = LINK_AGE_IN_YEARS == YEARS_CHILD;
    const Str rowLabels[4] = { Str::PauseRowSwords, Str::PauseRowShields, Str::PauseRowTunics, Str::PauseRowBoots };

    for (int row = 0; row < 4; row++) {
        const float y = L.contentTop + row * (tile + gap);
        const char* label = Tr(rowLabels[row]);
        const float ls = 26.0f * u;
        Text(dl, ls, ImVec2(L.frame.x + L.m, y + (tile - ls) * 0.5f), Theme::kTextSecondary, L.alpha, label);

        for (int col = 0; col < 4; col++) {
            const ImVec2 min(left + col * (tile + gap), y);
            const ImVec2 max(min.x + tile, min.y + tile);
            const bool focused = cursorOnGrid && pauseCtx->cursorX[PAUSE_EQUIP] == col &&
                                 pauseCtx->cursorY[PAUSE_EQUIP] == row;
            Tile(dl, min, max, u, L.alpha * (col == 0 ? 0.85f : 1.0f), focused, L.now, L.reducedMotion);
            const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
            const float iconSize = tile * (focused ? 0.8f : 0.72f);

            if (col == 0) {
                // Upgrade column, same item selection as KaleidoScope_DrawEquipment.
                int32_t upgradeItem = -1;
                if (child) {
                    const int32_t level = CUR_UPG_VALUE(kChildUpgrades[row]);
                    if (level != 0) {
                        upgradeItem = kChildUpgradeItemBases[row] + level - 1;
                    }
                } else if (row == 0 && CUR_UPG_VALUE(kAdultUpgrades[row]) == 0) {
                    const int32_t level = CUR_UPG_VALUE(kChildUpgrades[row]);
                    if (level != 0) {
                        upgradeItem = kChildUpgradeItemBases[row] + level - 1;
                    }
                } else if (CUR_UPG_VALUE(kAdultUpgrades[row]) != 0) {
                    upgradeItem = kAdultUpgradeItemBases[row] + CUR_UPG_VALUE(kAdultUpgrades[row]) - 1;
                }
                if (upgradeItem >= 0) {
                    Icon(dl, upgradeItem, center, iconSize, !CHECK_AGE_REQ_ITEM(upgradeItem), L.alpha);
                }
                continue;
            }

            const int k = col - 1;
            const int bit = row * 4 + k;
            int32_t itemId = ITEM_SWORD_KOKIRI + row * 3 + k;
            bool owned = (gBitFlags[bit] & gSaveContext.inventory.equipment) != 0;
            if (row == 0 && k == 2) {
                if (gSaveContext.bgsFlag != 0) {
                    owned = true;
                } else if (gBitFlags[bit + 1] & gSaveContext.inventory.equipment) {
                    itemId = ITEM_SWORD_KNIFE;
                    owned = true;
                }
            }
            if (!owned) {
                continue;
            }
            Icon(dl, itemId, center, iconSize, !CHECK_AGE_REQ_ITEM(ITEM_SWORD_KOKIRI + row * 3 + k), L.alpha);
            if (CUR_EQUIP_VALUE(row) == k + 1) {
                // Equipped: accent corner tag (shape, not color only).
                const ImVec2 a(max.x - 30.0f * u, min.y + 4.0f * u);
                dl->AddTriangleFilled(ImVec2(a.x, min.y), ImVec2(max.x, min.y), ImVec2(max.x, min.y + 30.0f * u),
                                      Theme::Color(Theme::kAccent, L.alpha));
                dl->AddRect(ImVec2(min.x + 3.0f * u, min.y + 3.0f * u), ImVec2(max.x - 3.0f * u, max.y - 3.0f * u),
                            Theme::Color(Theme::kAccent, L.alpha * 0.6f), 10.0f * u, 0, std::max(1.0f, 2.0f * u));
            }
        }
    }

    const float detailLeft = left + 4 * tile + 3 * gap + 28.0f * u;
    const ImVec2 dmin(detailLeft, std::max(L.contentTop, L.clusterMax.y + L.m * 0.5f));
    const ImVec2 dmax(L.frame.Right() - L.m, L.contentTop + 4 * tile + 3 * gap);
    if (dmax.x - dmin.x > 160.0f * u && dmax.y - dmin.y > 160.0f * u) {
        const int32_t item = cursorOnGrid ? pauseCtx->cursorItem[PAUSE_EQUIP] : PAUSE_ITEM_NONE;
        const char* state = nullptr;
        Theme::Rgb stateColor = Theme::kAccent;
        if (item >= ITEM_SWORD_KOKIRI && item <= ITEM_BOOTS_HOVER && pauseCtx->cursorX[PAUSE_EQUIP] > 0) {
            const int row = pauseCtx->cursorY[PAUSE_EQUIP];
            const bool equipped = CUR_EQUIP_VALUE(row) == pauseCtx->cursorX[PAUSE_EQUIP];
            state = equipped ? Tr(Str::PauseEquipped) : Tr(Str::PauseEquipLine);
            stateColor = equipped ? Theme::kWalletFull : Theme::kAccent;
        }
        DrawDetail(dl, L, dmin, dmax, item, state, stateColor);
    }
}

void RegisterModernPause() {
    sOn = IsModernMode() && CVarGetInteger(CVAR_MODERN_FRONTEND_PAUSE, 1) != 0;
    sReplaced = false;

    COND_HOOK(OnPlayDrawBegin, sOn, []() { sReplaced = false; });
    COND_VB_SHOULD(VB_DRAW_KALEIDO_PAGES, sOn, {
        PauseContext* pauseCtx = va_arg(args, PauseContext*);
        if (ModernHandles(pauseCtx)) {
            sReplaced = true;
            *should = false;
        }
    });
}

static RegisterShipInitFunc initFunc(RegisterModernPause, { CVAR_MODERN_MODE, CVAR_MODERN_FRONTEND_PAUSE });

} // namespace

bool IsActive() {
    return sOn && sReplaced && gPlayState != nullptr && ModernHandles(&gPlayState->pauseCtx);
}

void Draw(ImDrawList* dl, const Rect& image) {
    if (!IsActive()) {
        return;
    }
    const PauseContext* pauseCtx = &gPlayState->pauseCtx;
    PauseLayout L;
    L.image = image;
    L.frame = Layout::ComputeHudFrame(image, false);
    L.u = Layout::ComputeUnit(L.frame, GetUiScale());
    L.m = Layout::ComputeSafeMargin(L.frame);
    L.alpha = std::clamp(pauseCtx->alpha / 255.0f, 0.0f, 1.0f);
    L.now = ImGui::GetTime();
    L.reducedMotion = IsReducedMotion();

    // Classic B/A/C cluster (B button left edge to C-Right right edge, C-Up top to C-Down bottom).
    const Point topLeft = Layout::N64ToScreen(image, OTRGetDimensionFromRightEdge(R_ITEM_BTN_X(0)) - 6.0f, 0.0f);
    const Point bottomRight =
        Layout::N64ToScreen(image, OTRGetDimensionFromRightEdge(R_ITEM_BTN_X(3)) + R_ITEM_BTN_WIDTH(3) + 6.0f,
                            static_cast<float>(R_ITEM_BTN_Y(2) + R_ITEM_BTN_WIDTH(2)) + 6.0f);
    L.clusterMin = ImVec2(topLeft.x, image.y);
    L.clusterMax = ImVec2(std::min(bottomRight.x, image.Right()), bottomRight.y);
    L.contentTop = L.frame.y + L.m + 54.0f * L.u + 30.0f * L.u;
    L.contentBottom = L.frame.Bottom() - L.m - 34.0f * L.u - 24.0f * L.u;

    DrawDim(dl, L);
    DrawTabs(dl, L, pauseCtx->pageIndex, pauseCtx->cursorSpecialPos);
    if (pauseCtx->pageIndex == PAUSE_ITEM) {
        DrawItemsPage(dl, L, pauseCtx);
    } else {
        DrawEquipmentPage(dl, L, pauseCtx);
    }
    DrawHintBar(dl, L, pauseCtx->pageIndex == PAUSE_ITEM);
}

} // namespace Modern::Pause
