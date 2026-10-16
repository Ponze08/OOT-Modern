#include "ModernFileSelect.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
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
#include "soh/SaveManager.h"
#include "soh/ShipInit.hpp"
#include "textures/title_static/title_static.h"

extern "C" {
#include "z64.h"
#include "functions.h"
#include "macros.h"
#include "variables.h"
#include "src/overlays/gamestates/ovl_file_choose/file_choose.h"
SaveFileMetaInfo* Save_GetSaveMetaInfo(int fileNum);
}

// Player name decoding shared with the save editor and hint tracker (debugSaveEditor.cpp).
char z2ASCII(int code);
std::string decodeNTSCPlayerNameChar(int code);

namespace Modern::FileSelect {

namespace {

using Layout::Rect;

constexpr double kFadeOutSeconds = 0.35;

bool sOn = false;
FileChooseContext* sCtx = nullptr;
bool sRanThisFrame = false; // FileChoose_Main ran during the latest game frame
bool sReplaced = false;     // the Modern presentation replaced the original menu this frame
double sFadeOutStart = -1.0;

struct QuestIcon {
    const char* name;
    const char* path;
    Theme::Rgb tint; // medallions are greyscale textures tinted like the original file select
    uint32_t flag;   // gBitFlags index in questItems
};

// Same order, colors and flags as sQuestItemTextures/sQuestItemRed.../sQuestItemFlags in z_file_choose.c.
const QuestIcon kQuestIcons[9] = {
    { "OOTModern_KokiriEmerald", gFileSelKokiriEmeraldTex, { 255, 255, 255 }, 0x12 },
    { "OOTModern_GoronRuby", gFileSelGoronRubyTex, { 255, 255, 255 }, 0x13 },
    { "OOTModern_ZoraSapphire", gFileSelZoraSapphireTex, { 255, 255, 255 }, 0x14 },
    { "OOTModern_ForestMedallion", gFileSelForestMedallionTex, { 0, 255, 0 }, 0x00 },
    { "OOTModern_FireMedallion", gFileSelFireMedallionTex, { 255, 60, 0 }, 0x01 },
    { "OOTModern_WaterMedallion", gFileSelWaterMedallionTex, { 0, 100, 255 }, 0x02 },
    { "OOTModern_SpiritMedallion", gFileSelSpiritMedallionTex, { 255, 130, 0 }, 0x03 },
    { "OOTModern_ShadowMedallion", gFileSelShadowMedallionTex, { 200, 50, 255 }, 0x04 },
    { "OOTModern_LightMedallion", gFileSelLightMedallionTex, { 200, 200, 0 }, 0x05 },
};

bool ModernHandles(const FileChooseContext* fc) {
    if (fc->menuMode == FS_MENU_MODE_SELECT) {
        return true;
    }
    return fc->menuMode == FS_MENU_MODE_CONFIG &&
           (fc->configMode == CM_FADE_IN_START || fc->configMode == CM_FADE_IN_END || fc->configMode == CM_MAIN_MENU);
}

std::shared_ptr<Fast::Fast3dGui> Gui() {
    return std::dynamic_pointer_cast<Fast::Fast3dGui>(Ship::Context::GetRawInstance()->GetWindow()->GetGui());
}

void EnsureTextures() {
    static bool loaded = false;
    if (loaded) {
        return;
    }
    auto gui = Gui();
    if (gui == nullptr) {
        return;
    }
    for (const QuestIcon& icon : kQuestIcons) {
        if (!gui->HasTextureByName(icon.name)) {
            gui->LoadGuiTexture(icon.name, icon.path, "", ImVec4(1, 1, 1, 1));
        }
    }
    loaded = true;
}

std::string DecodeName(const SaveFileMetaInfo* meta) {
    std::string name;
    for (int i = 0; i < 8; i++) {
        if (meta->filenameLanguage == NAME_LANGUAGE_PAL) {
            name += z2ASCII(meta->playerName[i]);
        } else {
            name += decodeNTSCPlayerNameChar(meta->playerName[i]);
        }
    }
    while (!name.empty() && name.back() == ' ') {
        name.pop_back();
    }
    return name;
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

void Panel(ImDrawList* dl, ImVec2 min, ImVec2 max, float u, float alpha, bool focused, double now, bool reducedMotion) {
    const float rounding = 14.0f * u;
    dl->AddRectFilled(min, max, Theme::Color(Theme::kPanel, alpha * (focused ? 0.88f : 0.72f)), rounding);
    if (focused) {
        float glow = 1.0f;
        if (!reducedMotion) {
            glow = 0.75f + 0.25f * std::sin(static_cast<float>(now) * 4.0f);
        }
        dl->AddRect(min, max, Theme::Color(Theme::kAccent, alpha * glow), rounding, 0, std::max(2.0f, 3.0f * u));
        // Focus marker on the left edge (shape, not only color).
        dl->AddRectFilled(ImVec2(min.x, min.y + rounding), ImVec2(min.x + 6.0f * u, max.y - rounding),
                          Theme::Color(Theme::kAccent, alpha), 3.0f * u);
    } else {
        dl->AddRect(min, max, Theme::Color(Theme::kTextSecondary, alpha * 0.25f), rounding, 0, std::max(1.0f, u));
    }
}

void ButtonGlyph(ImDrawList* dl, ImVec2 center, float diameter, const char* letter, Theme::Rgb color, float alpha) {
    dl->AddCircleFilled(center, diameter * 0.5f, Theme::Color(color, alpha), 32);
    const float size = diameter * 0.66f;
    dl->AddText(FontForSize(size), size, ImVec2(center.x - TextWidth(size, letter) * 0.5f, center.y - size * 0.55f),
                Theme::Color(Theme::kTextPrimary, alpha), letter);
}

// "(A) Confirm" style hint; returns its width.
float Hint(ImDrawList* dl, ImVec2 pos, float u, Glyphs::Button button, const char* label, float alpha) {
    const float glyph = 34.0f * u;
    const float textSize = 28.0f * u;
    float w = glyph;
    if (Glyphs::IsN64Style()) {
        const bool a = button == Glyphs::Button::A;
        ButtonGlyph(dl, ImVec2(pos.x + glyph * 0.5f, pos.y + glyph * 0.5f), glyph, a ? "A" : "B",
                    a ? Theme::Rgb{ 90, 90, 255 } : Theme::Rgb{ 0, 160, 70 }, alpha);
    } else {
        w = Glyphs::Draw(dl, pos.x, pos.y + glyph * 0.5f, glyph, button, alpha);
    }
    Text(dl, textSize, ImVec2(pos.x + w + 10.0f * u, pos.y + (glyph - textSize) * 0.5f), Theme::kTextPrimary, alpha,
         label);
    return w + 10.0f * u + TextWidth(textSize, label);
}

float HintWidth(float u, Glyphs::Button button, const char* label) {
    const float glyph = 34.0f * u;
    const float w = Glyphs::IsN64Style() ? glyph : Glyphs::Width(button, glyph);
    return w + 10.0f * u + TextWidth(28.0f * u, label);
}

void QuestRow(ImDrawList* dl, ImVec2 pos, float iconSize, float gap, uint32_t questItems, bool showMissing,
              float alpha) {
    auto gui = Gui();
    float x = pos.x;
    for (const QuestIcon& icon : kQuestIcons) {
        const bool owned = (questItems & gBitFlags[icon.flag]) != 0;
        if (owned && gui != nullptr) {
            ImTextureID tex = gui->GetTextureByName(icon.name);
            if (tex != nullptr) {
                dl->AddImage(tex, ImVec2(x, pos.y), ImVec2(x + iconSize, pos.y + iconSize), ImVec2(0, 0), ImVec2(1, 1),
                             Theme::Color(icon.tint, alpha));
            }
        } else if (showMissing) {
            dl->AddCircle(ImVec2(x + iconSize * 0.5f, pos.y + iconSize * 0.5f), iconSize * 0.36f,
                          Theme::Color(Theme::kTextSecondary, alpha * 0.35f), 20, std::max(1.0f, iconSize * 0.06f));
        }
        if (owned || showMissing) {
            x += iconSize + gap;
        }
    }
}

void HeartRow(ImDrawList* dl, ImVec2 pos, float size, float gap, int count, int perRow, bool doubleDefense,
              float alpha) {
    const unsigned int fill = Theme::Color(Theme::kHealth, alpha);
    const unsigned int outline = Theme::Color(doubleDefense ? Theme::kTextPrimary : Theme::kOutline, alpha);
    for (int i = 0; i < count; i++) {
        const float x = pos.x + (i % perRow) * (size + gap);
        const float y = pos.y + (i / perRow) * (size + gap);
        Overlay::DrawHeart(dl, x, y, size, fill, outline, std::max(1.0f, size * (doubleDefense ? 0.08f : 0.06f)));
    }
}

const char* QuestTag(const SaveFileMetaInfo* meta) {
    switch (meta->quest) {
        case QUEST_MASTER:
            return Tr(Str::FileSelectQuestMaster);
        case QUEST_RANDOMIZER:
            return Tr(Str::FileSelectQuestRandomizer);
        case QUEST_BOSSRUSH:
            return Tr(Str::FileSelectQuestBossRush);
        default:
            return nullptr;
    }
}

void DrawCard(ImDrawList* dl, int fileIndex, ImVec2 min, ImVec2 max, float u, float alpha, bool focused, double now,
              bool reducedMotion) {
    if (alpha <= 0.0f) {
        return;
    }
    Panel(dl, min, max, u, alpha, focused, now, reducedMotion);
    const SaveFileMetaInfo* meta = Save_GetSaveMetaInfo(fileIndex);
    const float pad = 22.0f * u;
    char slot[32];
    snprintf(slot, sizeof(slot), Tr(Str::FileSelectSlot), fileIndex + 1);
    Text(dl, 22.0f * u, ImVec2(min.x + pad, min.y + pad * 0.7f), Theme::kTextSecondary, alpha, slot);

    if (!meta->valid) {
        const float plus = 40.0f * u;
        const ImVec2 c(min.x + pad + plus * 0.5f, (min.y + max.y) * 0.5f + 8.0f * u);
        dl->AddCircle(c, plus * 0.5f, Theme::Color(Theme::kAccent, alpha), 32, std::max(1.5f, 2.5f * u));
        const ImU32 plusColor = Theme::Color(Theme::kAccent, alpha);
        const float plusThickness = std::max(1.5f, 3.0f * u);
        dl->AddLine(ImVec2(c.x - plus * 0.22f, c.y), ImVec2(c.x + plus * 0.22f, c.y), plusColor, plusThickness);
        dl->AddLine(ImVec2(c.x, c.y - plus * 0.22f), ImVec2(c.x, c.y + plus * 0.22f), plusColor, plusThickness);
        Text(dl, 38.0f * u, ImVec2(c.x + plus * 0.5f + 16.0f * u, c.y - 22.0f * u), Theme::kTextPrimary, alpha,
             Tr(Str::FileSelectNewGame));
        return;
    }

    const std::string name = DecodeName(meta);
    Text(dl, 44.0f * u, ImVec2(min.x + pad, min.y + pad * 0.7f + 26.0f * u), Theme::kTextPrimary, alpha, name.c_str());
    const int hearts = std::clamp<int>(meta->healthCapacity / 0x10, 0, 20);
    HeartRow(dl, ImVec2(min.x + pad, max.y - pad - 22.0f * u), 22.0f * u, 3.0f * u, hearts, 20,
             meta->isDoubleDefenseAcquired, alpha);

    if (const char* tag = QuestTag(meta)) {
        const float tagSize = 20.0f * u;
        const float w = TextWidth(tagSize, tag) + 20.0f * u;
        const ImVec2 tmin(max.x - pad - w, min.y + pad * 0.6f);
        dl->AddRectFilled(tmin, ImVec2(tmin.x + w, tmin.y + tagSize + 10.0f * u),
                          Theme::Color(Theme::kAccent, alpha * 0.85f), 8.0f * u);
        dl->AddText(FontForSize(tagSize), tagSize, ImVec2(tmin.x + 10.0f * u, tmin.y + 5.0f * u),
                    Theme::Color(Theme::kBackground, alpha), tag);
    }
    const float icon = 28.0f * u;
    QuestRow(dl, ImVec2(max.x - pad - 9 * (icon + 4.0f * u), min.y + pad * 0.7f + 34.0f * u), icon, 4.0f * u,
             meta->questItems, false, alpha);
}

void DrawDetail(ImDrawList* dl, int fileIndex, ImVec2 min, ImVec2 max, float u, float alpha, bool confirm,
                int confirmIndex, double now, bool reducedMotion) {
    if (alpha <= 0.0f || fileIndex < 0 || fileIndex > 2) {
        return;
    }
    Panel(dl, min, max, u, alpha, false, now, reducedMotion);
    const SaveFileMetaInfo* meta = Save_GetSaveMetaInfo(fileIndex);
    const float pad = 30.0f * u;
    float y = min.y + pad;

    if (!meta->valid) {
        Text(dl, 56.0f * u, ImVec2(min.x + pad, y), Theme::kTextPrimary, alpha, Tr(Str::FileSelectNewGame));
        y += 70.0f * u;
        char slot[32];
        snprintf(slot, sizeof(slot), Tr(Str::FileSelectSlot), fileIndex + 1);
        Text(dl, 28.0f * u, ImVec2(min.x + pad, y), Theme::kTextSecondary, alpha,
             (std::string(slot) + " - " + Tr(Str::FileSelectEmpty)).c_str());
        Text(dl, 30.0f * u, ImVec2(min.x + pad, max.y - pad - 30.0f * u), Theme::kAccent, alpha,
             Tr(Str::FileSelectNewGameHint));
        return;
    }

    const std::string name = DecodeName(meta);
    Text(dl, 64.0f * u, ImVec2(min.x + pad, y), Theme::kTextPrimary, alpha, name.c_str());
    y += 82.0f * u;
    const int hearts = std::clamp<int>(meta->healthCapacity / 0x10, 0, 20);
    HeartRow(dl, ImVec2(min.x + pad, y), 34.0f * u, 5.0f * u, hearts, 10, meta->isDoubleDefenseAcquired, alpha);
    y += (hearts > 10 ? 2 : 1) * 39.0f * u + 18.0f * u;

    QuestRow(dl, ImVec2(min.x + pad, y), 44.0f * u, 8.0f * u, meta->questItems, true, alpha);
    y += 62.0f * u;

    // Stats in two columns
    char value[32];
    struct Stat {
        const char* label;
        std::string value;
    };
    snprintf(value, sizeof(value), "%d", std::max<int>(meta->rupees, 0));
    const Stat stats[4] = {
        { Tr(Str::FileSelectRupees), value },
        { Tr(Str::FileSelectTokens), std::to_string(std::max<int>(meta->gsTokens, 0)) },
        { Tr(Str::FileSelectDeaths), std::to_string(meta->deaths) },
        { Tr(Str::FileSelectMagic), meta->isDoubleMagicAcquired ? "x2" : (meta->isMagicAcquired ? "x1" : "-") },
    };
    const float colW = (max.x - min.x - pad * 2.0f) * 0.5f;
    for (int i = 0; i < 4; i++) {
        const float sx = min.x + pad + (i % 2) * colW;
        const float sy = y + (i / 2) * 44.0f * u;
        Text(dl, 26.0f * u, ImVec2(sx, sy), Theme::kTextSecondary, alpha, stats[i].label);
        Text(dl, 30.0f * u, ImVec2(sx + colW * 0.55f, sy - 2.0f * u), Theme::kTextPrimary, alpha,
             stats[i].value.c_str());
    }

    if (const char* tag = QuestTag(meta)) {
        const float tagSize = 24.0f * u;
        const float w = TextWidth(tagSize, tag) + 24.0f * u;
        const ImVec2 tmin(max.x - pad - w, min.y + pad);
        dl->AddRectFilled(tmin, ImVec2(tmin.x + w, tmin.y + tagSize + 12.0f * u),
                          Theme::Color(Theme::kAccent, alpha * 0.85f), 8.0f * u);
        dl->AddText(FontForSize(tagSize), tagSize, ImVec2(tmin.x + 12.0f * u, tmin.y + 6.0f * u),
                    Theme::Color(Theme::kBackground, alpha), tag);
    }

    if (confirm) {
        // "Start" / "Back" mirror the original confirmButtonIndex (0 = yes, 1 = quit).
        const float bh = 64.0f * u;
        const float bw = (max.x - min.x - pad * 3.0f) * 0.5f;
        const char* labels[2] = { Tr(Str::FileSelectStart), Tr(Str::FileSelectBack) };
        for (int i = 0; i < 2; i++) {
            const ImVec2 bmin(min.x + pad + i * (bw + pad), max.y - pad - bh);
            const ImVec2 bmax(bmin.x + bw, bmin.y + bh);
            Input::AddHit(Input::Hit::FileConfirm, i, bmin, bmax);
            Panel(dl, bmin, bmax, u, alpha, confirmIndex == i, now, reducedMotion);
            const float ts = 34.0f * u;
            Text(dl, ts, ImVec2((bmin.x + bmax.x - TextWidth(ts, labels[i])) * 0.5f, bmin.y + (bh - ts) * 0.5f),
                 Theme::kTextPrimary, alpha, labels[i]);
        }
    }
}

const char* WarningText(s16 warning) {
    switch (warning) {
        case FS_WARNING_NO_FILE_COPY:
            return Tr(Str::FileSelectWarnNoCopy);
        case FS_WARNING_NO_FILE_ERASE:
            return Tr(Str::FileSelectWarnNoErase);
        case FS_WARNING_NO_EMPTY_FILES:
            return Tr(Str::FileSelectWarnNoEmpty);
        case FS_WARNING_FILE_EMPTY:
            return Tr(Str::FileSelectWarnEmpty);
        case FS_WARNING_FILE_IN_USE:
            return Tr(Str::FileSelectWarnInUse);
        default:
            return nullptr;
    }
}

void RegisterModernFileSelect() {
    sOn = IsModernMode() && CVarGetInteger(CVAR_MODERN_FRONTEND_FILESELECT, 1) != 0;
    sRanThisFrame = sReplaced = false;

    COND_HOOK(OnGameStateMainStart, sOn, []() {
        sRanThisFrame = false;
        sReplaced = false;
    });
    COND_HOOK(OnFileChooseMain, sOn, [](void* gameState) {
        sCtx = static_cast<FileChooseContext*>(gameState);
        sRanThisFrame = true;
    });
    // Called where the original draws the main window, the selected-file window and the controls text.
    COND_VB_SHOULD(VB_DRAW_FILE_SELECT_MENU, sOn, {
        FileChooseContext* fc = va_arg(args, FileChooseContext*);
        if (ModernHandles(fc)) {
            sReplaced = true;
            *should = false;
        }
    });
}

static RegisterShipInitFunc initFunc(RegisterModernFileSelect, { CVAR_MODERN_MODE, CVAR_MODERN_FRONTEND_FILESELECT });

} // namespace

bool IsActive() {
    return sOn && sRanThisFrame && sReplaced && sCtx != nullptr;
}

void Draw(ImDrawList* dl, const Rect& image) {
    if (!IsActive()) {
        sFadeOutStart = -1.0;
        return;
    }
    EnsureTextures();
    const FileChooseContext* fc = sCtx;
    const double now = ImGui::GetTime();
    const bool reducedMotion = IsReducedMotion();
    const Rect frame = Layout::ComputeHudFrame(image, false);
    const float u = Layout::ComputeUnit(frame, GetUiScale());
    const float m = Layout::ComputeSafeMargin(frame);

    const bool selectMode = fc->menuMode == FS_MENU_MODE_SELECT;
    float master = std::clamp(fc->windowAlpha / 200.0f, 0.0f, 1.0f);
    if (selectMode && fc->selectMode >= SM_FADE_OUT) {
        if (sFadeOutStart < 0.0) {
            sFadeOutStart = now;
        }
        master *= std::max(0.0f, 1.0f - static_cast<float>((now - sFadeOutStart) / kFadeOutSeconds));
    } else {
        sFadeOutStart = -1.0;
    }
    if (master <= 0.0f) {
        return;
    }

    // Soft vignette behind the menu so text stays readable over the bright sky.
    dl->AddRectFilledMultiColor(ImVec2(image.x, image.y), ImVec2(image.Right(), image.Bottom()),
                                Theme::Color(Theme::kBackground, master * 0.55f),
                                Theme::Color(Theme::kBackground, master * 0.15f),
                                Theme::Color(Theme::kBackground, master * 0.15f),
                                Theme::Color(Theme::kBackground, master * 0.55f));

    const char* title = selectMode ? Tr(Str::FileSelectOpenTitle) : Tr(Str::FileSelectTitle);
    const float titleSize = 54.0f * u;
    Text(dl, titleSize, ImVec2(frame.x + m, frame.y + m), Theme::kTextPrimary, master, title);
    dl->AddLine(ImVec2(frame.x + m, frame.y + m + titleSize + 10.0f * u),
                ImVec2(frame.x + m + 160.0f * u, frame.y + m + titleSize + 10.0f * u),
                Theme::Color(Theme::kAccent, master), std::max(1.5f, 3.0f * u));

    const float top = frame.y + m + titleSize + 44.0f * u;
    const float cardW = std::min(frame.w * 0.46f, 760.0f * u);
    const float cardH = 150.0f * u;
    const float gap = 18.0f * u;
    const float left = frame.x + m;
    const int focusedFile = (fc->buttonIndex >= 0 && fc->buttonIndex <= 2) ? fc->buttonIndex : -1;

    for (int i = 0; i < 3; i++) {
        const ImVec2 cmin(left, top + i * (cardH + gap));
        const float cardAlpha = master * std::clamp(fc->fileButtonAlpha[i] / 200.0f, 0.0f, 1.0f);
        const bool focused = selectMode ? (i == fc->buttonIndex) : (i == focusedFile);
        if (!selectMode) {
            Input::AddHit(Input::Hit::FileCard, i, cmin, ImVec2(cmin.x + cardW, cmin.y + cardH));
        }
        DrawCard(dl, i, cmin, ImVec2(cmin.x + cardW, cmin.y + cardH), u, selectMode && i == fc->buttonIndex ? master
                                                                                                         : cardAlpha,
                 focused, now, reducedMotion);
    }

    // Detail panel for the focused (or selected) file
    const float detailX = left + cardW + 32.0f * u;
    const ImVec2 dmin(detailX, top);
    const ImVec2 dmax(frame.Right() - m, top + 3 * cardH + 2 * gap);
    if (dmax.x - dmin.x > 200.0f * u) {
        if (selectMode) {
            const float infoAlpha = master * std::clamp(fc->fileInfoAlpha[fc->buttonIndex] / 200.0f, 0.0f, 1.0f);
            DrawDetail(dl, fc->buttonIndex, dmin, dmax, u, std::max(infoAlpha, master * 0.35f),
                       fc->selectMode == SM_CONFIRM_FILE, fc->confirmButtonIndex, now, reducedMotion);
        } else if (focusedFile >= 0) {
            DrawDetail(dl, focusedFile, dmin, dmax, u, master, false, 0, now, reducedMotion);
        }
    }

    // Copy / Erase / Options (main menu buttonIndex 3..5)
    if (!selectMode) {
        const float by = top + 3 * (cardH + gap) + 6.0f * u;
        const float bh = 60.0f * u;
        const float bw = (cardW - 2 * gap) / 3.0f;
        const char* labels[3] = { Tr(Str::FileSelectCopy), Tr(Str::FileSelectErase), Tr(Str::FileSelectOptions) };
        for (int i = 0; i < 3; i++) {
            const ImVec2 bmin(left + i * (bw + gap), by);
            const ImVec2 bmax(bmin.x + bw, by + bh);
            const float a = master * std::clamp((i == 2 ? fc->optionButtonAlpha : fc->actionButtonAlpha[i]) / 200.0f,
                                                0.0f, 1.0f);
            Input::AddHit(Input::Hit::FileButton, FS_BTN_MAIN_COPY + i, bmin, bmax);
            Panel(dl, bmin, bmax, u, a, fc->buttonIndex == FS_BTN_MAIN_COPY + i, now, reducedMotion);
            const float ts = 30.0f * u;
            Text(dl, ts, ImVec2((bmin.x + bmax.x - TextWidth(ts, labels[i])) * 0.5f, by + (bh - ts) * 0.5f),
                 Theme::kTextPrimary, a, labels[i]);
        }
    }

    // Warning toast (original warning labels)
    if (const char* warning = WarningText(fc->warningLabel)) {
        const float ts = 30.0f * u;
        const float w = TextWidth(ts, warning) + 48.0f * u;
        const ImVec2 wmin(image.x + (image.w - w) * 0.5f, frame.Bottom() - m - 150.0f * u);
        Panel(dl, wmin, ImVec2(wmin.x + w, wmin.y + ts + 28.0f * u), u, master, false, now, reducedMotion);
        Text(dl, ts, ImVec2(wmin.x + 24.0f * u, wmin.y + 14.0f * u), Theme::kAccent, master, warning);
    }

    // Controller hints (bottom right)
    const float hy = frame.Bottom() - m - 34.0f * u;
    float hx = frame.Right() - m;
    const float backW = HintWidth(u, Glyphs::Button::B, Tr(Str::FileSelectBack));
    hx -= backW;
    Hint(dl, ImVec2(hx, hy), u, Glyphs::Button::B, Tr(Str::FileSelectBack), master);
    const float confirmW = HintWidth(u, Glyphs::Button::A, Tr(Str::FileSelectConfirm));
    hx -= confirmW + 30.0f * u;
    Hint(dl, ImVec2(hx, hy), u, Glyphs::Button::A, Tr(Str::FileSelectConfirm), master);
}

} // namespace Modern::FileSelect
