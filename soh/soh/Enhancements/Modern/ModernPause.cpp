#include "ModernPause.h"
#include "ModernPausePrivate.h"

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
#include "ModernGlyphs.h"
#include "ModernInput.h"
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
}

namespace Modern::Pause {

namespace detail {

std::shared_ptr<Fast::Fast3dGui> Gui() {
    return std::dynamic_pointer_cast<Fast::Fast3dGui>(Ship::Context::GetRawInstance()->GetWindow()->GetGui());
}

ImTextureID ItemTexture(int32_t itemId) {
    if (ImTextureID rebuilt = ItemIconTexture(itemId)) {
        return rebuilt;
    }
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

void Panel(ImDrawList* dl, const PauseLayout& L, ImVec2 min, ImVec2 max) {
    dl->AddRectFilled(min, max, Theme::Color(Theme::kPanel, L.alpha * 0.85f), 14.0f * L.u);
    dl->AddRect(min, max, Theme::Color(Theme::kTextSecondary, L.alpha * 0.22f), 14.0f * L.u, 0, std::max(1.0f, L.u));
}

} // namespace detail

using namespace detail;

namespace {

using Layout::Rect;

bool sOn = false;
bool sReplaced = false; // KaleidoScope_Draw asked and the original pages were clipped this frame

// Same tables as z_kaleido_equipment.c (static there).
const uint8_t kChildUpgrades[4] = { UPG_BULLET_BAG, UPG_BOMB_BAG, UPG_STRENGTH, UPG_SCALE };
const uint8_t kAdultUpgrades[4] = { UPG_QUIVER, UPG_BOMB_BAG, UPG_STRENGTH, UPG_SCALE };
const uint8_t kChildUpgradeItemBases[4] = { ITEM_BULLET_BAG_30, ITEM_BOMB_BAG_20, ITEM_BRACELET, ITEM_SCALE_SILVER };
const uint8_t kAdultUpgradeItemBases[4] = { ITEM_QUIVER_30, ITEM_BOMB_BAG_20, ITEM_BRACELET, ITEM_SCALE_SILVER };

bool PageSupported(int32_t page) {
    return page == PAUSE_ITEM || page == PAUSE_MAP || page == PAUSE_EQUIP || page == PAUSE_QUEST;
}

// Page reached at the end of a page rotation (D_8082ABEC in z_kaleido_scope_PAL.c): even modes go right (R).
int32_t SwitchDestination(const PauseContext* pauseCtx) {
    return (pauseCtx->mode % 2 == 0) ? (pauseCtx->pageIndex + 1) % 4 : (pauseCtx->pageIndex + 3) % 4;
}

// Game over (KaleidoScope_Update 0xB..0x11): "GAME OVER", save prompt, saved, continue prompt, fade out.
bool IsGameOverState(int16_t state) {
    return state >= 0xB && state <= 0x11;
}

bool ModernHandles(const PauseContext* pauseCtx) {
    if (pauseCtx->debugState != 0 || !PageSupported(pauseCtx->pageIndex)) {
        return false;
    }
    switch (pauseCtx->state) {
        case 4:    // opening
        case 5:    // opening, fade completes
        case 7:    // save prompt
        case 0x12: // closing
            return true;
        case 6:
            return pauseCtx->unk_1E4 != 1 || PageSupported(SwitchDestination(pauseCtx));
        default:
            return IsGameOverState(pauseCtx->state);
    }
}

// Small C-button badge with an arrow (0 = left, 1 = down, 2 = right, 3 = up), like the classic C buttons.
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
    } else if (direction == 3) {
        a = ImVec2(center.x, center.y - r);
        b = ImVec2(center.x + r, center.y + r * 0.7f);
        c = ImVec2(center.x - r, center.y + r * 0.7f);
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

void DrawDim(ImDrawList* dl, const PauseLayout& L) {
    // The classic B/A/C buttons are clipped too (VB_RENDER_ITEM_BUTTONS): C assignments show as badges.
    dl->AddRectFilled(ImVec2(L.image.x, L.image.y), ImVec2(L.image.Right(), L.image.Bottom()),
                      Theme::Color(Theme::kBackground, L.alpha * 0.6f));
}

constexpr Str kPageNames[4] = { Str::PauseTabItems, Str::PauseTabMap, Str::PauseTabQuest, Str::PauseTabEquipment };

void DrawTabs(ImDrawList* dl, const PauseLayout& L, int pageIndex, int specialPos) {
    const float u = L.u;
    const float glyph = 38.0f * u;
    const float left = L.frame.x + L.m;
    const float right = L.frame.Right() - L.m;
    const float y = L.frame.y + L.m;
    const float tabH = 54.0f * u;
    const float gap = 10.0f * u;
    const float tabsLeft = left + glyph + 14.0f * u;
    const float tabsRight = right - glyph - 14.0f * u;
    const float tabW = std::max(80.0f * u, (tabsRight - tabsLeft - 3 * gap) / 4.0f);

    // Z / R page hints (they also mirror the left/right page arrows of the cursor).
    const float zX = left + glyph * 0.5f;
    const float rX = tabsLeft + 4 * tabW + 3 * gap + 14.0f * u + glyph * 0.5f;
    const float zW = Glyphs::Width(Glyphs::Button::Z, glyph);
    const float rW = Glyphs::Width(Glyphs::Button::R, glyph);
    Glyphs::Draw(dl, zX - zW * 0.5f, y + tabH * 0.5f, glyph, Glyphs::Button::Z,
                 L.alpha * (specialPos == PAUSE_CURSOR_PAGE_LEFT ? 1.0f : 0.8f));
    Glyphs::Draw(dl, rX - rW * 0.5f, y + tabH * 0.5f, glyph, Glyphs::Button::R,
                 L.alpha * (specialPos == PAUSE_CURSOR_PAGE_RIGHT ? 1.0f : 0.8f));
    Input::AddHit(Input::Hit::PauseZ, 0, ImVec2(zX - zW * 0.5f, y), ImVec2(zX + zW * 0.5f, y + tabH));
    Input::AddHit(Input::Hit::PauseR, 0, ImVec2(rX - rW * 0.5f, y), ImVec2(rX + rW * 0.5f, y + tabH));
    if (specialPos == PAUSE_CURSOR_PAGE_LEFT || specialPos == PAUSE_CURSOR_PAGE_RIGHT) {
        const float cx = specialPos == PAUSE_CURSOR_PAGE_LEFT ? zX : rX;
        dl->AddCircle(ImVec2(cx, y + tabH * 0.5f), glyph * 0.62f, Theme::Color(Theme::kAccent, L.alpha), 32,
                      std::max(2.0f, 3.0f * u));
    }

    for (int i = 0; i < 4; i++) {
        const ImVec2 min(tabsLeft + i * (tabW + gap), y);
        const ImVec2 max(min.x + tabW, y + tabH);
        const bool active = i == pageIndex;
        Input::AddHit(Input::Hit::PausePage, i, min, max);
        dl->AddRectFilled(min, max, Theme::Color(active ? Theme::kPanel : Theme::kBackground, L.alpha * 0.85f),
                          10.0f * u);
        if (active) {
            dl->AddRectFilled(ImVec2(min.x + 12.0f * u, max.y - 5.0f * u), ImVec2(max.x - 12.0f * u, max.y),
                              Theme::Color(Theme::kAccent, L.alpha), 3.0f * u);
        }
        const char* label = Tr(kPageNames[i]);
        float ts = 28.0f * u;
        while (ts > 14.0f * u && TextWidth(ts, label) > tabW - 16.0f * u) {
            ts -= 1.0f * u;
        }
        Text(dl, ts, ImVec2((min.x + max.x - TextWidth(ts, label)) * 0.5f, min.y + (tabH - ts) * 0.5f - 2.0f * u),
             active ? Theme::kTextPrimary : Theme::kTextSecondary, L.alpha, label);
    }
}

float DrawHint(ImDrawList* dl, ImVec2 pos, float u, Glyphs::Button button, const char* label, float alpha) {
    const float glyph = 34.0f * u;
    const float ts = 26.0f * u;
    const float w = Glyphs::Draw(dl, pos.x, pos.y + glyph * 0.5f, glyph, button, alpha);
    Text(dl, ts, ImVec2(pos.x + w + 8.0f * u, pos.y + (glyph - ts) * 0.5f), Theme::kTextPrimary, alpha, label);
    return w + 8.0f * u + TextWidth(ts, label);
}

float HintWidth(float u, Glyphs::Button button, const char* label) {
    return Glyphs::Width(button, 34.0f * u) + 8.0f * u + TextWidth(26.0f * u, label);
}

// `primary`: the page's own A/C action (nullptr when the cursor is on nothing usable).
void DrawHintBar(ImDrawList* dl, const PauseLayout& L, int32_t page, bool primary) {
    const float u = L.u;
    float x = L.frame.x + L.m;
    const float y = L.frame.Bottom() - L.m - 34.0f * u;
    const float gap = 30.0f * u;
    if (page == PAUSE_ITEM) {
        x += DrawHint(dl, ImVec2(x, y), u, Glyphs::Button::CItems, Tr(Str::PauseHintAssign), L.alpha) + gap;
    } else if (page == PAUSE_EQUIP) {
        x += DrawHint(dl, ImVec2(x, y), u, Glyphs::Button::A, Tr(Str::PauseHintEquip), L.alpha) + gap;
    } else if (page == PAUSE_QUEST && primary) {
        x += DrawHint(dl, ImVec2(x, y), u, Glyphs::Button::A, Tr(Str::PauseHintListen), L.alpha) + gap;
    }
    x += DrawHint(dl, ImVec2(x, y), u, Glyphs::Button::B, Tr(Str::PauseHintSave), L.alpha) + gap;
    DrawHint(dl, ImVec2(x, y), u, Glyphs::Button::Start, Tr(Str::PauseHintClose), L.alpha);
}

// Health and rupees on the right of the hint bar (the HUD is hidden under the menu).
void DrawStatus(ImDrawList* dl, const PauseLayout& L) {
    const float u = L.u;
    const float ts = 28.0f * u;
    const float iconH = 32.0f * u;
    const float cy = L.frame.Bottom() - L.m - 17.0f * u;
    const float thickness = std::max(1.0f, 1.5f * u);

    char rupees[12];
    snprintf(rupees, sizeof(rupees), "%d", std::max<int32_t>(gSaveContext.rupees, 0));
    const bool walletFull = gSaveContext.rupees == CUR_CAPACITY(UPG_WALLET);
    float x = L.frame.Right() - L.m - TextWidth(ts, rupees);
    Text(dl, ts, ImVec2(x, cy - ts * 0.55f), walletFull ? Theme::kWalletFull : Theme::kTextPrimary, L.alpha, rupees);
    x -= 8.0f * u + iconH * 0.32f;
    Overlay::DrawRupee(dl, ImVec2(x, cy), iconH, Theme::Color(Theme::Rgb{ 0xC8, 0xFF, 0x64 }, L.alpha),
                       Theme::Color(Theme::kTextPrimary, L.alpha * 0.35f), Theme::Color(Theme::kOutline, L.alpha),
                       thickness);

    char health[24];
    Overlay::FormatHealth(health, sizeof(health), ts);
    x -= iconH * 0.32f + 30.0f * u + TextWidth(ts, health);
    Text(dl, ts, ImVec2(x, cy - ts * 0.55f), Theme::kTextPrimary, L.alpha, health);
    x -= 8.0f * u + iconH;
    Overlay::DrawHeart(dl, x, cy - iconH * 0.5f, iconH, Theme::Color(Theme::kHealth, L.alpha),
                       Theme::Color(Theme::kOutline, L.alpha), thickness);
}

// Detail panel: large icon, original item name (game language), state line.
void DrawDetail(ImDrawList* dl, const PauseLayout& L, ImVec2 min, ImVec2 max, int32_t itemId, const char* stateLine,
                Theme::Rgb stateColor) {
    const float u = L.u;
    Panel(dl, L, min, max);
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

// With the cursor on the arrow at the side of the page the empty panel names the page behind it.
void DrawPageHint(ImDrawList* dl, const PauseLayout& L, ImVec2 min, ImVec2 max, const PauseContext* pauseCtx) {
    const bool previous = pauseCtx->cursorSpecialPos == PAUSE_CURSOR_PAGE_LEFT;
    if (!previous && pauseCtx->cursorSpecialPos != PAUSE_CURSOR_PAGE_RIGHT) {
        return;
    }
    const float u = L.u;
    const char* line = Tr(previous ? Str::PausePagePrevious : Str::PausePageNext);
    const char* name = Tr(kPageNames[(pauseCtx->pageIndex + (previous ? 3 : 1)) % 4]);
    const float ls = 26.0f * u;
    const float ns = 38.0f * u;
    const float y = (min.y + max.y - ls - ns - 10.0f * u) * 0.5f;
    Text(dl, ls, ImVec2((min.x + max.x - TextWidth(ls, line)) * 0.5f, y), Theme::kTextSecondary, L.alpha, line);
    Text(dl, ns, ImVec2((min.x + max.x - TextWidth(ns, name)) * 0.5f, y + ls + 10.0f * u), Theme::kTextPrimary,
         L.alpha, name);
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
        Input::AddHit(Input::Hit::PauseItem, slot, min, max);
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
        if (Glyphs::IsN64Style()) {
            CBadge(dl, ImVec2(min.x + d * 0.55f, min.y + d * 0.55f), d, c, L.alpha);
        } else {
            static constexpr Glyphs::Button kItemButtons[3] = { Glyphs::Button::CLeft, Glyphs::Button::CDown,
                                                                Glyphs::Button::CRight };
            Glyphs::Draw(dl, min.x + d * 0.08f, min.y + d * 0.58f, d, kItemButtons[c], L.alpha);
        }
    }

    const float detailLeft = left + cols * tile + (cols - 1) * gap + 28.0f * u;
    const ImVec2 dmin(detailLeft, L.contentTop);
    const ImVec2 dmax(L.frame.Right() - L.m, L.contentTop + rows * tile + (rows - 1) * gap);
    if (dmax.x - dmin.x > 160.0f * u && dmax.y - dmin.y > 160.0f * u) {
        const int32_t item = cursorOnGrid ? pauseCtx->cursorItem[PAUSE_ITEM] : PAUSE_ITEM_NONE;
        DrawDetail(dl, L, dmin, dmax, item, item != PAUSE_ITEM_NONE ? Tr(Str::PauseAssignLine) : nullptr,
                   Theme::kAccent);
        DrawPageHint(dl, L, dmin, dmax, pauseCtx);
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
                    Input::AddHit(Input::Hit::PauseEquip, col + row * 4, min, max);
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
            Input::AddHit(Input::Hit::PauseEquip, col + row * 4, min, max);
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
    const ImVec2 dmin(detailLeft, L.contentTop);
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
        DrawPageHint(dl, L, dmin, dmax, pauseCtx);
    }
}

// --- Quest Status page -------------------------------------------------------------------------------------------

// Cursor points of z_kaleido_collect.c, laid out like the original page (top-left corners in page units, y up,
// from D_8082B138 / D_8082B198 in z_kaleido_scope_PAL.c) so that stick navigation matches what is on screen.
constexpr int kQuestPoints = 25;
constexpr int kQuestHeartPoint = 24;
const int16_t kQuestX[kQuestPoints] = { 74,   74,  46,  18,  18,  46,  -108, -90, -72,  -54, -36, -18, -108,
                                        -90, -72, -54, -36, -18, 20,  46,   72,  -110, -86, -110, -54 };
const int16_t kQuestY[kQuestPoints] = { 38, 6, -12, 6, 38, 56, -20, -20, -20, -20, -20, -20, 2,
                                        2,  2, 2,   2, 2,  -46, -46, -46, 58, 58,  34,  58 };
constexpr float kQuestLeft = -112.0f;
constexpr float kQuestTop = 60.0f;
constexpr float kQuestWidth = 212.0f;
constexpr float kQuestHeight = 132.0f;

bool IsSongPoint(int point) {
    return point >= QUEST_SONG_MINUET && point < QUEST_KOKIRI_EMERALD;
}

bool QuestOwned(int point) {
    if (point == kQuestHeartPoint) {
        return (gSaveContext.inventory.questItems & 0xF0000000) != 0;
    }
    return point >= 0 && point < kQuestHeartPoint && CHECK_QUEST_ITEM(point) != 0;
}

int32_t QuestItemId(int point) {
    if (point < QUEST_SONG_MINUET) {
        return ITEM_MEDALLION_FOREST + point;
    }
    if (point >= QUEST_KOKIRI_EMERALD && point <= QUEST_ZORA_SAPPHIRE) {
        return ITEM_KOKIRI_EMERALD + point - QUEST_KOKIRI_EMERALD;
    }
    switch (point) {
        case QUEST_STONE_OF_AGONY:
            return ITEM_STONE_OF_AGONY;
        case QUEST_GERUDO_CARD:
            return ITEM_GERUDO_CARD;
        case QUEST_SKULL_TOKEN:
            return ITEM_SKULL_TOKEN;
        default:
            return -1;
    }
}

// Note icon tinted with the original per-song color (ImGuiUtils registers these from gSongNoteTex).
ImTextureID SongTexture(int point) {
    auto gui = Gui();
    if (gui == nullptr) {
        return nullptr;
    }
    for (const auto& entry : vanillaSongMapping) {
        if (static_cast<int>(entry.id) == point) {
            return gui->GetTextureByName(entry.name);
        }
    }
    return nullptr;
}

void SongIcon(ImDrawList* dl, int point, ImVec2 center, float height, float alpha) {
    ImTextureID tex = SongTexture(point);
    if (tex == nullptr) {
        return;
    }
    const float width = height * 16.0f / 24.0f;
    dl->AddImage(tex, ImVec2(center.x - width * 0.5f, center.y - height * 0.5f),
                 ImVec2(center.x + width * 0.5f, center.y + height * 0.5f), ImVec2(0, 0), ImVec2(1, 1),
                 IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.0f)));
}

// Heart outline filled by quarters, like the life meter (pieces 0..3).
void HeartPieces(ImDrawList* dl, ImVec2 center, float size, int pieces, float alpha) {
    const float x = center.x - size * 0.5f;
    const float y = center.y - size * 0.5f;
    const float thickness = std::max(1.5f, size * 0.035f);
    Overlay::DrawHeart(dl, x, y, size, Theme::Color(Theme::kBackground, alpha * 0.7f),
                       Theme::Color(Theme::kTextSecondary, alpha * 0.8f), thickness);
    if (pieces > 0) {
        const float fraction = Layout::HeartQuarterWidthFractions()[std::min(pieces, 3) - 1];
        dl->PushClipRect(ImVec2(x, y), ImVec2(x + size * fraction, y + size), true);
        Overlay::DrawHeart(dl, x, y, size, Theme::Color(Theme::kHealth, alpha), Theme::Color(Theme::kOutline, alpha),
                           thickness);
        dl->PopClipRect();
    }
}

// Ocarina button glyph: A (blue disc) or a C arrow badge.
void NoteGlyph(ImDrawList* dl, ImVec2 center, float diameter, uint8_t button, float alpha) {
    if (!Glyphs::IsN64Style()) {
        Glyphs::Button b = Glyphs::Button::A;
        switch (button) {
            case OCARINA_BTN_C_DOWN:
                b = Glyphs::Button::CDown;
                break;
            case OCARINA_BTN_C_RIGHT:
                b = Glyphs::Button::CRight;
                break;
            case OCARINA_BTN_C_LEFT:
                b = Glyphs::Button::CLeft;
                break;
            case OCARINA_BTN_C_UP:
                b = Glyphs::Button::CUp;
                break;
            default:
                break;
        }
        const float w = Glyphs::Width(b, diameter);
        Glyphs::Draw(dl, center.x - w * 0.5f, center.y, diameter, b, alpha);
        return;
    }
    switch (button) {
        case OCARINA_BTN_A:
            Glyph(dl, center, diameter, "A", kAButtonColor, alpha);
            break;
        case OCARINA_BTN_C_DOWN:
            CBadge(dl, center, diameter, 1, alpha);
            break;
        case OCARINA_BTN_C_RIGHT:
            CBadge(dl, center, diameter, 2, alpha);
            break;
        case OCARINA_BTN_C_LEFT:
            CBadge(dl, center, diameter, 0, alpha);
            break;
        case OCARINA_BTN_C_UP:
            CBadge(dl, center, diameter, 3, alpha);
            break;
        default:
            break;
    }
}

struct SongState {
    const char* line = nullptr;
    Theme::Rgb color = Theme::kAccent;
    int lit = -1; // notes already played (playback or player); -1 = all shown normally
};

// Mirrors the song demo/practice flow of KaleidoScope_DrawQuestStatus (pauseCtx->unk_1E4: 8 notes shown,
// 9/2 playback, 4/5 player's turn, 6 result).
SongState CurrentSongState(const PauseContext* pauseCtx) {
    SongState st;
    const OcarinaStaff* staff = pauseCtx->ocarinaStaff;
    switch (pauseCtx->unk_1E4) {
        case 9:
            st.line = Tr(Str::PauseSongListening);
            st.lit = 0;
            break;
        case 2:
            st.line = Tr(Str::PauseSongListening);
            st.lit = staff != nullptr ? staff->pos : 0;
            break;
        case 4:
        case 5:
            st.line = Tr(Str::PauseSongYourTurn);
            st.lit = (pauseCtx->unk_1E4 == 5 && staff != nullptr) ? staff->pos : 0;
            break;
        case 6:
            if (staff != nullptr && staff->state == pauseCtx->ocarinaSongIdx) {
                st.line = Tr(Str::PauseSongCorrect);
                st.color = Theme::kWalletFull;
            } else {
                st.line = Tr(Str::PauseSongWrong);
                st.color = Theme::kHealth;
            }
            break;
        default:
            st.line = Tr(Str::PauseSongListenLine);
            break;
    }
    return st;
}

void DrawQuestDetail(ImDrawList* dl, const PauseLayout& L, ImVec2 min, ImVec2 max, const PauseContext* pauseCtx) {
    const float u = L.u;
    Panel(dl, L, min, max);
    const int point = pauseCtx->cursorPoint[PAUSE_QUEST];
    if (pauseCtx->cursorSpecialPos != 0 || point < 0 || point >= kQuestPoints || !QuestOwned(point)) {
        return;
    }
    const float pad = 26.0f * u;
    const float width = max.x - min.x;
    const float iconSize = std::min(130.0f * u, width * 0.45f);
    const ImVec2 iconCenter((min.x + max.x) * 0.5f, min.y + pad + iconSize * 0.5f);

    std::string name;
    char line[48] = { 0 };
    Theme::Rgb lineColor = Theme::kTextSecondary;
    if (point == kQuestHeartPoint) {
        const int pieces = static_cast<int>((gSaveContext.inventory.questItems & 0xF0000000) >> 28);
        HeartPieces(dl, iconCenter, iconSize, pieces, L.alpha);
        name = Tr(Str::PauseHeartPieces);
        snprintf(line, sizeof(line), "%d / 4", pieces);
    } else if (IsSongPoint(point)) {
        SongIcon(dl, point, iconCenter, iconSize, L.alpha);
        name = SohUtils::GetQuestItemName(point);
    } else {
        Icon(dl, QuestItemId(point), iconCenter, iconSize, false, L.alpha);
        name = SohUtils::GetQuestItemName(point);
        if (point == QUEST_SKULL_TOKEN) {
            snprintf(line, sizeof(line), "%s: %d", Tr(Str::PauseCollected), gSaveContext.inventory.gsTokens);
            lineColor = gSaveContext.inventory.gsTokens >= 100 ? Theme::kWalletFull : Theme::kTextSecondary;
        }
    }

    float ts = 38.0f * u;
    while (ts > 18.0f * u && TextWidth(ts, name.c_str()) > width - pad * 2.0f) {
        ts -= 1.0f * u;
    }
    float y = min.y + pad * 2.0f + iconSize;
    Text(dl, ts, ImVec2((min.x + max.x - TextWidth(ts, name.c_str())) * 0.5f, y), Theme::kTextPrimary, L.alpha,
         name.c_str());
    y += ts + 14.0f * u;

    if (IsSongPoint(point)) {
        const int songIdx = gOcarinaSongItemMap[point - QUEST_SONG_MINUET];
        const OcarinaSongButtons& song = gOcarinaSongButtons[songIdx];
        const int count = std::min<int>(song.numButtons, 8);
        const SongState st = CurrentSongState(pauseCtx);
        const float glyph = std::min(44.0f * u, (width - pad * 2.0f) / std::max(count, 1) - 6.0f * u);
        const float step = glyph + 6.0f * u;
        float x = (min.x + max.x - step * count + 6.0f * u) * 0.5f + glyph * 0.5f;
        for (int i = 0; i < count; i++, x += step) {
            const bool lit = st.lit < 0 || i < st.lit;
            NoteGlyph(dl, ImVec2(x, y + glyph * 0.5f), glyph, song.buttonsIndex[i], L.alpha * (lit ? 1.0f : 0.3f));
        }
        y += glyph + 14.0f * u;
        if (st.line != nullptr) {
            float ss = 26.0f * u;
            while (ss > 14.0f * u && TextWidth(ss, st.line) > width - pad * 2.0f) {
                ss -= 1.0f * u;
            }
            Text(dl, ss, ImVec2((min.x + max.x - TextWidth(ss, st.line)) * 0.5f, y), st.color, L.alpha, st.line);
        }
    } else if (line[0] != '\0') {
        const float ss = 26.0f * u;
        Text(dl, ss, ImVec2((min.x + max.x - TextWidth(ss, line)) * 0.5f, y), lineColor, L.alpha, line);
    }
}

void DrawQuestPage(ImDrawList* dl, const PauseLayout& L, const PauseContext* pauseCtx) {
    const float u = L.u;
    const float left = L.frame.x + L.m;
    const float availW = (L.frame.w - 2.0f * L.m) * 0.62f;
    const float availH = L.contentBottom - L.contentTop;
    const float s = std::min(availW / kQuestWidth, availH / kQuestHeight);
    const float top = L.contentTop;
    auto toScreen = [&](float px, float py) {
        return ImVec2(left + (px - kQuestLeft) * s, top + (kQuestTop - py) * s);
    };
    const bool cursorOnGrid = pauseCtx->cursorSpecialPos == 0;
    const int cursorPoint = pauseCtx->cursorPoint[PAUSE_QUEST];

    // Ring joining the six medallions (centres from the layout above).
    dl->AddCircle(toScreen(58.0f, 10.0f), 32.0f * s, Theme::Color(Theme::kAccent, L.alpha * 0.35f), 64,
                  std::max(1.0f, 2.0f * u));

    for (int point = 0; point < kQuestPoints; point++) {
        float w = 22.0f;
        float h = 22.0f;
        ImVec2 center = toScreen(kQuestX[point] + 12.0f, kQuestY[point] - 12.0f);
        if (IsSongPoint(point)) {
            w = 16.0f;
            h = 20.0f;
            center = toScreen(kQuestX[point] + 8.0f, kQuestY[point] - 12.0f);
        } else if (point == kQuestHeartPoint) {
            w = h = 44.0f;
            center = toScreen(kQuestX[point] + 24.0f, kQuestY[point] - 24.0f);
        }
        const ImVec2 min(center.x - w * s * 0.5f, center.y - h * s * 0.5f);
        const ImVec2 max(center.x + w * s * 0.5f, center.y + h * s * 0.5f);
        const bool focused = cursorOnGrid && point == cursorPoint;
        const bool owned = QuestOwned(point);
        Tile(dl, min, max, u, L.alpha * (owned || focused ? 1.0f : 0.45f), focused, L.now, L.reducedMotion);
        if (!owned) {
            continue;
        }
        Input::AddHit(Input::Hit::PauseQuest, point, min, max);
        const float grow = focused ? 0.86f : 0.76f;
        if (point == kQuestHeartPoint) {
            const int pieces = static_cast<int>((gSaveContext.inventory.questItems & 0xF0000000) >> 28);
            HeartPieces(dl, center, w * s * grow, pieces, L.alpha);
        } else if (IsSongPoint(point)) {
            SongIcon(dl, point, center, h * s * grow, L.alpha);
        } else {
            Icon(dl, QuestItemId(point), center, w * s * grow, false, L.alpha);
        }
    }

    // Gold Skulltula count next to the token, as on the original page.
    if (QuestOwned(QUEST_SKULL_TOKEN)) {
        char text[8];
        snprintf(text, sizeof(text), "%d", gSaveContext.inventory.gsTokens);
        const float ts = std::max(18.0f * u, 10.0f * s);
        const ImVec2 pos = toScreen(kQuestX[QUEST_SKULL_TOKEN] + 26.0f, kQuestY[QUEST_SKULL_TOKEN] - 12.0f);
        Text(dl, ts, ImVec2(pos.x, pos.y - ts * 0.5f),
             gSaveContext.inventory.gsTokens >= 100 ? Theme::kHealth : Theme::kTextPrimary, L.alpha, text);
    }

    const float detailLeft = left + kQuestWidth * s + 28.0f * u;
    const ImVec2 dmin(detailLeft, L.contentTop);
    const ImVec2 dmax(L.frame.Right() - L.m, L.contentTop + kQuestHeight * s);
    if (dmax.x - dmin.x > 160.0f * u && dmax.y - dmin.y > 160.0f * u) {
        DrawQuestDetail(dl, L, dmin, dmax, pauseCtx);
        DrawPageHint(dl, L, dmin, dmax, pauseCtx);
    }
}

// --- Prompt card (pause save prompt, game over) ------------------------------------------------------------------

// `choices`: Yes/No with the focus from promptChoice (0 = yes, 4 = no), as KaleidoScope_UpdatePrompt sets it.
void DrawPromptCard(ImDrawList* dl, const PauseLayout& L, const char* title, bool choices, int16_t promptChoice,
                    float blend, float centerY) {
    const float u = L.u;
    const float alpha = L.alpha * blend;
    const float w = std::min(L.frame.w - 2.0f * L.m, 720.0f * u);
    const float h = 300.0f * u;
    const float cx = L.frame.x + L.frame.w * 0.5f;
    const float cy = centerY;
    const float lift = L.reducedMotion ? 0.0f : (1.0f - blend) * 30.0f * u;
    const ImVec2 min(cx - w * 0.5f, cy - h * 0.5f + lift);
    const ImVec2 max(cx + w * 0.5f, cy + h * 0.5f + lift);
    dl->AddRectFilled(min, max, Theme::Color(Theme::kPanel, alpha * 0.95f), 18.0f * u);
    dl->AddRect(min, max, Theme::Color(Theme::kAccent, alpha * 0.6f), 18.0f * u, 0, std::max(1.0f, 2.0f * u));

    float ts = 44.0f * u;
    while (ts > 20.0f * u && TextWidth(ts, title) > w - 60.0f * u) {
        ts -= 1.0f * u;
    }
    const float titleY = choices ? min.y + 52.0f * u : (min.y + max.y - ts) * 0.5f;
    Text(dl, ts, ImVec2(cx - TextWidth(ts, title) * 0.5f, titleY), Theme::kTextPrimary, alpha, title);
    if (!choices) {
        return;
    }

    const Str labels[2] = { Str::PauseSaveYes, Str::PauseSaveNo };
    const float bw = std::min(220.0f * u, (w - 100.0f * u) * 0.5f);
    const float bh = 70.0f * u;
    const float by = max.y - 52.0f * u - bh;
    for (int i = 0; i < 2; i++) {
        const bool focused = (promptChoice == 0) == (i == 0);
        const float bx = cx + (i == 0 ? -bw - 20.0f * u : 20.0f * u);
        const ImVec2 bmin(bx, by);
        const ImVec2 bmax(bx + bw, by + bh);
        Input::AddHit(Input::Hit::PromptChoice, i == 0 ? 0 : 4, bmin, bmax);
        dl->AddRectFilled(bmin, bmax, Theme::Color(focused ? Theme::kAccent : Theme::kBackground, alpha * 0.9f),
                          bh * 0.5f);
        if (!focused) {
            dl->AddRect(bmin, bmax, Theme::Color(Theme::kTextSecondary, alpha * 0.4f), bh * 0.5f, 0,
                        std::max(1.0f, 1.5f * u));
        }
        const char* label = Tr(labels[i]);
        const float ls = 32.0f * u;
        Text(dl, ls, ImVec2(bx + (bw - TextWidth(ls, label)) * 0.5f, by + (bh - ls) * 0.5f - 2.0f * u),
             focused ? Theme::kBackground : Theme::kTextPrimary, alpha, label);
    }
}

// --- Game over ----------------------------------------------------------------------------------------------------

double sGameOverStart = -1.0;
double sGameOverLastSeen = -1.0;

// Text with extra letter spacing, centred on `cx`.
void SpacedText(ImDrawList* dl, float size, float spacing, float cx, float y, Theme::Rgb color, float alpha,
                const char* text) {
    float width = 0.0f;
    char letter[2] = { 0, 0 };
    for (const char* c = text; *c != '\0'; c++) {
        letter[0] = *c;
        width += TextWidth(size, letter) + (c[1] != '\0' ? spacing : 0.0f);
    }
    float x = cx - width * 0.5f;
    for (const char* c = text; *c != '\0'; c++) {
        letter[0] = *c;
        Text(dl, size, ImVec2(x, y), color, alpha, letter);
        x += TextWidth(size, letter) + spacing;
    }
}

void DrawGameOver(ImDrawList* dl, const PauseLayout& L, const PauseContext* pauseCtx) {
    if (sGameOverLastSeen < 0.0 || L.now - sGameOverLastSeen > 0.5) {
        sGameOverStart = L.now;
    }
    sGameOverLastSeen = L.now;
    const float u = L.u;
    const Rect& im = L.image;
    const int16_t state = pauseCtx->state;
    // The game fades to black itself at the end (interfaceCtx->unk_244); this overlay sits above it, so it fades too.
    const float fadeOut = state == 0x11 ? 1.0f - std::clamp(gPlayState->interfaceCtx.unk_244 / 255.0f, 0.0f, 1.0f)
                                        : 1.0f;
    const float elapsed = static_cast<float>(L.now - sGameOverStart);
    const float appear = L.reducedMotion ? 1.0f : std::clamp(elapsed / 1.2f, 0.0f, 1.0f);
    const float alpha = appear * fadeOut;

    // Darkened scene with a red tint at the top and bottom.
    dl->AddRectFilled(ImVec2(im.x, im.y), ImVec2(im.Right(), im.Bottom()), Theme::Color(Theme::kOutline, alpha * 0.5f));
    const Theme::Rgb red = { 90, 8, 12 };
    const float band = im.h * 0.45f;
    dl->AddRectFilledMultiColor(ImVec2(im.x, im.y), ImVec2(im.Right(), im.y + band), Theme::Color(red, alpha * 0.7f),
                                Theme::Color(red, alpha * 0.7f), Theme::Color(red, 0.0f), Theme::Color(red, 0.0f));
    dl->AddRectFilledMultiColor(ImVec2(im.x, im.Bottom() - band), ImVec2(im.Right(), im.Bottom()),
                                Theme::Color(red, 0.0f), Theme::Color(red, 0.0f), Theme::Color(red, alpha * 0.7f),
                                Theme::Color(red, alpha * 0.7f));

    // Prompts arrive while the original would rotate to the save page (state 0xD ramps pauseCtx->alpha).
    const float prompts = state >= 0xE ? 1.0f : state == 0xD ? std::clamp(pauseCtx->alpha / 255.0f, 0.0f, 1.0f) : 0.0f;
    const float cx = im.x + im.w * 0.5f;
    const float titleSize = std::min(150.0f * u, im.w * 0.11f);
    const float settle = L.reducedMotion ? 0.0f : (1.0f - appear) * 20.0f * u;
    const float titleCenter = im.y + im.h * (0.46f - 0.18f * prompts) - settle;
    const char* title = Tr(Str::GameOverTitle);
    SpacedText(dl, titleSize, titleSize * 0.18f, cx, titleCenter - titleSize * 0.5f, Theme::kHealth, alpha, title);
    const float lineW = titleSize * 2.6f * appear;
    dl->AddRectFilledMultiColor(ImVec2(cx - lineW, titleCenter + titleSize * 0.62f),
                                ImVec2(cx, titleCenter + titleSize * 0.62f + std::max(1.5f, 2.0f * u)),
                                Theme::Color(Theme::kHealth, 0.0f), Theme::Color(Theme::kHealth, alpha * 0.8f),
                                Theme::Color(Theme::kHealth, alpha * 0.8f), Theme::Color(Theme::kHealth, 0.0f));
    dl->AddRectFilledMultiColor(ImVec2(cx, titleCenter + titleSize * 0.62f),
                                ImVec2(cx + lineW, titleCenter + titleSize * 0.62f + std::max(1.5f, 2.0f * u)),
                                Theme::Color(Theme::kHealth, alpha * 0.8f), Theme::Color(Theme::kHealth, 0.0f),
                                Theme::Color(Theme::kHealth, 0.0f), Theme::Color(Theme::kHealth, alpha * 0.8f));

    if (prompts <= 0.0f) {
        return;
    }
    const char* question = Tr(Str::PauseSavePrompt);
    bool choices = true;
    if (state == 0xF) {
        question = Tr(Str::PauseSaved);
        choices = false;
    } else if (state >= 0x10) {
        question = Tr(Str::GameOverContinue);
    }
    PauseLayout card = L;
    card.alpha = fadeOut;
    DrawPromptCard(dl, card, question, choices, pauseCtx->promptChoice, prompts, im.y + im.h * 0.64f);
    if (choices) {
        const float glyph = 34.0f * u;
        const char* hint = Tr(Str::PauseHintConfirm);
        const float hintW = HintWidth(u, Glyphs::Button::A, hint);
        DrawHint(dl, ImVec2(cx - hintW * 0.5f, L.frame.Bottom() - L.m - glyph), u, Glyphs::Button::A, hint,
                 prompts * fadeOut);
    }
}

void RegisterModernPause() {
    sOn = IsModernMode() && CVarGetInteger(CVAR_MODERN_FRONTEND_PAUSE, 1) != 0;
    sReplaced = false;

    COND_HOOK(OnPlayDrawBegin, sOn, []() { sReplaced = false; });
    COND_VB_SHOULD(VB_RENDER_ITEM_BUTTONS, sOn, {
        if (gPlayState != nullptr && ModernHandles(&gPlayState->pauseCtx)) {
            *should = false;
        }
    });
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

    L.contentTop = L.frame.y + L.m + 54.0f * L.u + 30.0f * L.u;
    L.contentBottom = L.frame.Bottom() - L.m - 34.0f * L.u - 24.0f * L.u;

    if (IsGameOverState(pauseCtx->state)) {
        DrawGameOver(dl, L, pauseCtx);
        return;
    }
    DrawDim(dl, L);

    // Page shown and its motion: the original rotates the page cube while opening/closing (pauseCtx->alpha
    // ramps) and over 16 frames when switching pages (unk_1EA 0..64, pageIndex changes at the end).
    int32_t page = pauseCtx->pageIndex;
    if (pauseCtx->state == 4 || pauseCtx->state == 5) {
        page = SwitchDestination(pauseCtx); // opening: pageIndex is the neighbour the cube starts from
    }
    float contentAlpha = 1.0f;
    float offsetX = 0.0f;
    const float offsetY = L.reducedMotion ? 0.0f : (1.0f - L.alpha) * 40.0f * L.u;
    if (pauseCtx->state == 6 && pauseCtx->unk_1E4 == 1) {
        const float progress = std::clamp(pauseCtx->unk_1EA / 64.0f, 0.0f, 1.0f);
        const float dir = (pauseCtx->mode % 2 == 0) ? 1.0f : -1.0f; // R: next page comes from the right
        const float slide = L.reducedMotion ? 0.0f : 80.0f * L.u;
        if (progress < 0.5f) {
            contentAlpha = 1.0f - progress * 2.0f;
            offsetX = -dir * (1.0f - contentAlpha) * slide;
        } else {
            page = SwitchDestination(pauseCtx);
            contentAlpha = (progress - 0.5f) * 2.0f;
            offsetX = dir * (1.0f - contentAlpha) * slide;
        }
    }
    // Save prompt (state 7): the cube turns to the prompt (unk_204 -314 -> -628) and back.
    float promptBlend = 0.0f;
    if (pauseCtx->state == 7) {
        switch (pauseCtx->unk_1EC) {
            case 0:
            case 3:
            case 6:
                promptBlend = std::clamp((-314.0f - pauseCtx->unk_204) / 314.0f, 0.0f, 1.0f);
                break;
            default:
                promptBlend = 1.0f;
                break;
        }
    }

    DrawTabs(dl, L, page, pauseCtx->cursorSpecialPos);
    PauseLayout content = L;
    content.frame.x += offsetX;
    content.frame.y += offsetY;
    content.contentTop += offsetY;
    content.contentBottom += offsetY;
    content.alpha = L.alpha * contentAlpha * (1.0f - promptBlend);
    if (content.alpha > 0.01f) {
        switch (page) {
            case PAUSE_ITEM:
                DrawItemsPage(dl, content, pauseCtx);
                break;
            case PAUSE_MAP:
                DrawMapPage(dl, content, pauseCtx);
                break;
            case PAUSE_QUEST:
                DrawQuestPage(dl, content, pauseCtx);
                break;
            default:
                DrawEquipmentPage(dl, content, pauseCtx);
                break;
        }
    }
    if (promptBlend > 0.0f) {
        const bool saved = pauseCtx->unk_1EC == 4 || pauseCtx->unk_1EC == 5;
        DrawPromptCard(dl, L, Tr(saved ? Str::PauseSaved : Str::PauseSavePrompt), !saved, pauseCtx->promptChoice,
                       promptBlend, L.frame.y + L.frame.h * 0.5f);
        PauseLayout hints = L;
        hints.alpha = L.alpha * promptBlend;
        float x = L.frame.x + L.m;
        const float y = L.frame.Bottom() - L.m - 34.0f * L.u;
        if (pauseCtx->unk_1EC == 1) {
            x += DrawHint(dl, ImVec2(x, y), L.u, Glyphs::Button::A, Tr(Str::PauseHintConfirm), hints.alpha) +
                 30.0f * L.u;
            DrawHint(dl, ImVec2(x, y), L.u, Glyphs::Button::B, Tr(Str::PauseHintClose), hints.alpha);
        }
    } else {
        const int point = pauseCtx->cursorPoint[PAUSE_QUEST];
        const bool songFocused = page == PAUSE_QUEST && pauseCtx->cursorSpecialPos == 0 && IsSongPoint(point) &&
                                 QuestOwned(point);
        DrawHintBar(dl, L, page, songFocused);
    }
    DrawStatus(dl, L);
}

} // namespace Modern::Pause
