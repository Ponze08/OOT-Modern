#include "ModernFileSelect.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>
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
#include "soh/Enhancements/FileSelectEnhancements.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "soh/ResourceManagerHelpers.h"
#include "soh/SaveManager.h"
#include "soh/ShipInit.hpp"
#include "textures/icon_item_24_static/icon_item_24_static.h"
#include "textures/icon_item_static/icon_item_static.h"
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
// Change of screen: the old one leaves, then the new one comes in (the original turns the window around meanwhile).
constexpr float kLeaveSeconds = 0.16f;
constexpr float kEnterSeconds = 0.24f;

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

// The quests a new file can start, each with an item of the game as its emblem.
struct QuestInfo {
    uint8_t quest;
    Str name;
    Str text;
    const char* icon;
    const char* path;
};

const QuestInfo kQuests[] = {
    { QUEST_NORMAL, Str::QuestNormal, Str::QuestNormalText, "OOTModern_QuestNormal", gItemIconOcarinaOfTimeTex },
    { QUEST_MASTER, Str::FileSelectQuestMaster, Str::QuestMasterText, "OOTModern_QuestMaster",
      gItemIconSwordMasterTex },
    { QUEST_RANDOMIZER, Str::FileSelectQuestRandomizer, Str::QuestRandomizerText, "OOTModern_QuestRandomizer",
      gQuestIconDungeonCompassTex },
    { QUEST_BOSSRUSH, Str::FileSelectQuestBossRush, Str::QuestBossRushText, "OOTModern_QuestBossRush",
      gQuestIconDungeonBossKeyTex },
    { QUEST_SPEEDRUN, Str::QuestSpeedrun, Str::QuestSpeedrunText, "OOTModern_QuestSpeedrun",
      gItemIconMaskBunnyHoodTex },
    { QUEST_SPEEDRUN_MASTER, Str::QuestSpeedrunMaster, Str::QuestSpeedrunMasterText, "OOTModern_QuestSpeedrunMaster",
      gItemIconBootsHoverTex },
};

// Characters of the name keyboard, row by row: same order as gKeyboardCharactersAlphanumeric and D_808123F0.
constexpr char kNameKeys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz1234567890.- ";
constexpr int kKeyColumns = 13;
constexpr int kKeyRows = 5;
constexpr int kNameLength = 8;

// European games keep the name and the options in code and character codes of their own.
bool IsEuropean() {
    return ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL && gSaveContext.language != LANGUAGE_JPN;
}

bool HasLanguageRow() {
    const int version = ResourceMgr_GameHasMasterQuest() && ResourceMgr_GameHasOriginal();
    return IsEuropean() && ResourceMgr_GetGameRegion(version) == GAME_REGION_PAL &&
           ResourceMgr_GetGamePlatform(version) == GAME_PLATFORM_N64;
}

uint8_t EmptyNameCode() {
    return IsEuropean() ? 0x3E : 0xDF;
}

bool ModernHandles(const FileChooseContext* fc) {
    if (fc->menuMode == FS_MENU_MODE_SELECT) {
        return true;
    }
    if (fc->menuMode != FS_MENU_MODE_CONFIG) {
        return false;
    }
    switch (fc->configMode) {
        // Option lists of the Randomizer, Boss Rush and Speedrun quests
        case CM_BOSS_RUSH_MENU:
        case CM_START_BOSS_RUSH_MENU:
        case CM_SETTINGS_MENU:
        case CM_START_SETTINGS_MENU:
            return false;
        // The Japanese keyboard has three pages
        case CM_ROTATE_TO_NAME_ENTRY:
        case CM_START_NAME_ENTRY:
        case CM_NAME_ENTRY:
            return gSaveContext.language != LANGUAGE_JPN;
        default:
            return true;
    }
}

// --- Screens ------------------------------------------------------------------------------------------------------

enum class Screen { None, Files, Quest, Name, Options };

Screen ScreenOf(const FileChooseContext* fc) {
    if (fc->menuMode == FS_MENU_MODE_SELECT) {
        return Screen::Files;
    }
    switch (fc->configMode) {
        case CM_ROTATE_TO_QUEST_MENU:
        case CM_START_QUEST_MENU:
        case CM_QUEST_MENU:
        case CM_NAME_ENTRY_TO_QUEST_MENU:
        case CM_BOSS_RUSH_TO_QUEST:
        case CM_SETTINGS_MENU_TO_QUEST:
            return Screen::Quest;
        case CM_ROTATE_TO_NAME_ENTRY:
        case CM_START_NAME_ENTRY:
        case CM_NAME_ENTRY:
            return Screen::Name;
        case CM_MAIN_TO_OPTIONS:
        case CM_START_OPTIONS:
        case CM_OPTIONS_MENU:
            return Screen::Options;
        // An option list of the original menu comes next
        case CM_ROTATE_TO_BOSS_RUSH_MENU:
        case CM_ROTATE_TO_SETTINGS_MENU:
        case CM_NAME_ENTRY_TO_SETTINGS_MENU:
            return Screen::None;
        default:
            return Screen::Files;
    }
}

Screen sScreen = Screen::None;  // on screen, or coming in
Screen sLeaving = Screen::None; // going out
double sScreenStart = 0.0;
double sLastDraw = -1.0;

// What the screen of the files is being used for.
enum class FileUse { Main, CopyFrom, CopyTo, CopyConfirm, CopyDone, Erase, EraseConfirm, EraseDone, Open };

FileUse FileUseOf(const FileChooseContext* fc) {
    if (fc->menuMode == FS_MENU_MODE_SELECT) {
        return FileUse::Open;
    }
    switch (fc->configMode) {
        case CM_SETUP_COPY_SOURCE:
        case CM_SELECT_COPY_SOURCE:
        case CM_EXIT_TO_COPY_SOURCE_2:
            return FileUse::CopyFrom;
        case CM_SETUP_COPY_DEST_1:
        case CM_SETUP_COPY_DEST_2:
        case CM_SELECT_COPY_DEST:
        case CM_EXIT_TO_COPY_SOURCE_1:
        case CM_RETURN_TO_COPY_DEST:
            return FileUse::CopyTo;
        case CM_SETUP_COPY_CONFIRM_1:
        case CM_SETUP_COPY_CONFIRM_2:
        case CM_COPY_CONFIRM:
            return FileUse::CopyConfirm;
        case CM_COPY_ANIM_1:
        case CM_COPY_ANIM_2:
        case CM_COPY_ANIM_3:
        case CM_COPY_ANIM_4:
            return FileUse::CopyDone;
        case CM_SETUP_ERASE_SELECT:
        case CM_ERASE_SELECT:
        case CM_EXIT_TO_ERASE_SELECT_1:
        case CM_EXIT_TO_ERASE_SELECT_2:
            return FileUse::Erase;
        case CM_SETUP_ERASE_CONFIRM_1:
        case CM_SETUP_ERASE_CONFIRM_2:
        case CM_ERASE_CONFIRM:
            return FileUse::EraseConfirm;
        case CM_ERASE_ANIM_1:
        case CM_ERASE_ANIM_2:
            return FileUse::EraseDone;
        default:
            return FileUse::Main;
    }
}

const char* FilesTitle(FileUse use) {
    switch (use) {
        case FileUse::CopyFrom:
            return Tr(Str::FileSelectCopyFromTitle);
        case FileUse::CopyTo:
            return Tr(Str::FileSelectCopyToTitle);
        case FileUse::CopyConfirm:
            return Tr(Str::FileSelectCopyConfirmTitle);
        case FileUse::CopyDone:
            return Tr(Str::FileSelectCopyDoneTitle);
        case FileUse::Erase:
            return Tr(Str::FileSelectEraseTitle);
        case FileUse::EraseConfirm:
            return Tr(Str::FileSelectEraseConfirmTitle);
        case FileUse::EraseDone:
            return Tr(Str::FileSelectEraseDoneTitle);
        case FileUse::Open:
            return Tr(Str::FileSelectOpenTitle);
        default:
            return Tr(Str::FileSelectTitle);
    }
}

// Everything a screen is drawn with.
struct View {
    const FileChooseContext* fc;
    Rect image;
    Rect frame;
    float u;
    float m;
    double now;
    bool reducedMotion;
    bool live; // the screen in use: its entries answer the mouse
};

void AddHit(const View& v, Input::Hit kind, int index, ImVec2 min, ImVec2 max) {
    if (v.live) {
        Input::AddHit(kind, index, min, max);
    }
}

// --- Pieces -------------------------------------------------------------------------------------------------------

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
    for (const QuestInfo& quest : kQuests) {
        if (!gui->HasTextureByName(quest.icon)) {
            gui->LoadGuiTexture(quest.icon, quest.path, "", ImVec4(1, 1, 1, 1));
        }
    }
    loaded = true;
}

std::string DecodeName(const SaveFileMetaInfo* meta) {
    std::string name;
    for (int i = 0; i < kNameLength; i++) {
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

// Text on a filled accent area: dark, without the shadow.
void DarkText(ImDrawList* dl, float size, ImVec2 pos, float alpha, const char* text) {
    dl->AddText(FontForSize(size), size, pos, Theme::Color(Theme::kBackground, alpha), text);
}

std::vector<std::string> Wrap(float size, float width, const char* text) {
    std::vector<std::string> lines;
    std::string line;
    for (const char* p = text; *p != '\0';) {
        const char* space = strchr(p, ' ');
        const std::string word = space != nullptr ? std::string(p, space) : std::string(p);
        const std::string joined = line.empty() ? word : line + " " + word;
        if (!line.empty() && TextWidth(size, joined.c_str()) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = joined;
        }
        if (space == nullptr) {
            break;
        }
        p = space + 1;
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    return lines;
}

void Panel(ImDrawList* dl, ImVec2 min, ImVec2 max, float u, float alpha, bool focused, double now, bool reducedMotion,
           bool marked = false) {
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
    } else if (marked) {
        dl->AddRect(min, max, Theme::Color(Theme::kAccent, alpha * 0.7f), rounding, 0, std::max(1.0f, 2.0f * u));
    } else {
        dl->AddRect(min, max, Theme::Color(Theme::kTextSecondary, alpha * 0.25f), rounding, 0, std::max(1.0f, u));
    }
}

void PanelButton(ImDrawList* dl, const View& v, ImVec2 min, ImVec2 max, float alpha, bool focused, float textSize,
                 const char* label) {
    Panel(dl, min, max, v.u, alpha, focused, v.now, v.reducedMotion);
    Text(dl, textSize,
         ImVec2((min.x + max.x - TextWidth(textSize, label)) * 0.5f, (min.y + max.y - textSize) * 0.5f),
         Theme::kTextPrimary, alpha, label);
}

// Title of the screen; returns where the content starts.
float Title(ImDrawList* dl, const View& v, float alpha, const char* title) {
    const float size = 54.0f * v.u;
    const float x = v.frame.x + v.m;
    const float y = v.frame.y + v.m;
    Text(dl, size, ImVec2(x, y), Theme::kTextPrimary, alpha, title);
    dl->AddLine(ImVec2(x, y + size + 10.0f * v.u), ImVec2(x + 160.0f * v.u, y + size + 10.0f * v.u),
                Theme::Color(Theme::kAccent, alpha), std::max(1.5f, 3.0f * v.u));
    return y + size + 44.0f * v.u;
}

// "(A) Confirm": a button of the pad, or a key of the computer keyboard by its scancode.
struct HintInfo {
    Glyphs::Button button;
    int scancode;
    const char* label;
    bool back; // clicking it goes back
};

HintInfo ButtonHint(Glyphs::Button button, const char* label, bool back = false) {
    return { button, 0, label, back };
}

HintInfo KeyHint(int scancode, const char* label) {
    return { Glyphs::Button::A, scancode, label, false };
}

// Hints in the bottom right corner, in reading order.
void Hints(ImDrawList* dl, const View& v, float alpha, std::initializer_list<HintInfo> hints) {
    const float u = v.u;
    const float glyph = 34.0f * u;
    const float textSize = 28.0f * u;
    const float gap = 10.0f * u;
    const auto glyphWidth = [&](const HintInfo& hint) {
        return hint.scancode != 0 ? Glyphs::KeyWidth(hint.scancode, glyph) : Glyphs::Width(hint.button, glyph);
    };
    float width = 30.0f * u * (static_cast<float>(hints.size()) - 1.0f);
    for (const HintInfo& hint : hints) {
        width += glyphWidth(hint) + gap + TextWidth(textSize, hint.label);
    }
    float x = v.frame.Right() - v.m - width;
    const float y = v.frame.Bottom() - v.m - glyph;
    for (const HintInfo& hint : hints) {
        const float start = x;
        x += hint.scancode != 0 ? Glyphs::DrawKey(dl, x, y + glyph * 0.5f, glyph, hint.scancode, alpha)
                                : Glyphs::Draw(dl, x, y + glyph * 0.5f, glyph, hint.button, alpha);
        x += gap;
        Text(dl, textSize, ImVec2(x, y + (glyph - textSize) * 0.5f), Theme::kTextPrimary, alpha, hint.label);
        x += TextWidth(textSize, hint.label);
        if (hint.back) {
            AddHit(v, Input::Hit::FileBack, 0, ImVec2(start - gap, y - gap), ImVec2(x + gap, y + glyph + gap));
        }
        x += 30.0f * u;
    }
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
    if (meta->quest == QUEST_NORMAL) {
        return nullptr;
    }
    for (const QuestInfo& quest : kQuests) {
        if (quest.quest == meta->quest) {
            return Tr(quest.name);
        }
    }
    return nullptr;
}

// Name of the quest in a filled label whose top right corner is at `corner`.
void QuestLabel(ImDrawList* dl, ImVec2 corner, float u, float size, float alpha, const char* tag) {
    const float pad = size * 0.5f;
    const float w = TextWidth(size, tag) + pad * 2.0f;
    const ImVec2 min(corner.x - w, corner.y);
    dl->AddRectFilled(min, ImVec2(corner.x, corner.y + size + pad), Theme::Color(Theme::kAccent, alpha * 0.85f),
                      8.0f * u);
    DarkText(dl, size, ImVec2(min.x + pad, min.y + pad * 0.5f), alpha, tag);
}

// --- Files --------------------------------------------------------------------------------------------------------

void DrawCard(ImDrawList* dl, int fileIndex, ImVec2 min, ImVec2 max, float u, float alpha, bool focused, bool marked,
              const char* emptyLabel, double now, bool reducedMotion) {
    if (alpha <= 0.0f) {
        return;
    }
    Panel(dl, min, max, u, alpha, focused, now, reducedMotion, marked);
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
             emptyLabel);
        return;
    }

    const std::string name = DecodeName(meta);
    Text(dl, 44.0f * u, ImVec2(min.x + pad, min.y + pad * 0.7f + 26.0f * u), Theme::kTextPrimary, alpha, name.c_str());
    const int hearts = std::clamp<int>(meta->healthCapacity / 0x10, 0, 20);
    HeartRow(dl, ImVec2(min.x + pad, max.y - pad - 22.0f * u), 22.0f * u, 3.0f * u, hearts, 20,
             meta->isDoubleDefenseAcquired, alpha);

    if (const char* tag = QuestTag(meta)) {
        QuestLabel(dl, ImVec2(max.x - pad, min.y + pad * 0.6f), u, 20.0f * u, alpha, tag);
    }
    const float icon = 28.0f * u;
    QuestRow(dl, ImVec2(max.x - pad - 9 * (icon + 4.0f * u), min.y + pad * 0.7f + 34.0f * u), icon, 4.0f * u,
             meta->questItems, false, alpha);
}

// The two buttons and the line of text of a question about a file.
struct Question {
    const char* yes = nullptr; // nullptr: nothing is asked
    std::string note;
    int index = 1; // 0 = yes, 1 = back
    float alpha = 0.0f;
};

void DrawDetail(ImDrawList* dl, const View& v, int fileIndex, ImVec2 min, ImVec2 max, float alpha,
                const Question& question) {
    if (alpha <= 0.0f || fileIndex < 0 || fileIndex > 2) {
        return;
    }
    const float u = v.u;
    Panel(dl, min, max, u, alpha, false, v.now, v.reducedMotion);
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
        QuestLabel(dl, ImVec2(max.x - pad, min.y + pad), u, 24.0f * u, alpha, tag);
    }

    const float asked = alpha * question.alpha;
    if (question.yes == nullptr || asked <= 0.0f) {
        return;
    }
    const float bh = 64.0f * u;
    const float bw = (max.x - min.x - pad * 3.0f) * 0.5f;
    if (!question.note.empty()) {
        Text(dl, 26.0f * u, ImVec2(min.x + pad, max.y - pad - bh - 40.0f * u), Theme::kAccent, asked,
             question.note.c_str());
    }
    const char* labels[2] = { question.yes, Tr(Str::FileSelectBack) };
    for (int i = 0; i < 2; i++) {
        const ImVec2 bmin(min.x + pad + i * (bw + pad), max.y - pad - bh);
        const ImVec2 bmax(bmin.x + bw, bmin.y + bh);
        AddHit(v, Input::Hit::FileConfirm, i, bmin, bmax);
        PanelButton(dl, v, bmin, bmax, asked, question.index == i, 34.0f * u, labels[i]);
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

float GameAlpha(s16 alpha) {
    return std::clamp(alpha / 200.0f, 0.0f, 1.0f);
}

void DrawFiles(ImDrawList* dl, const View& v, float alpha) {
    const FileChooseContext* fc = v.fc;
    const float u = v.u;
    const FileUse use = FileUseOf(fc);
    const bool open = use == FileUse::Open;
    const int cursor = fc->buttonIndex;
    const int source = fc->selectedFileIndex;
    const float top = Title(dl, v, alpha, FilesTitle(use));

    // Which card is under the cursor, which one is only marked, which file the panel on the right describes
    int focused = -1;
    int marked = -1;
    int shown = -1;
    bool choosing = false; // the cards can be picked
    Question question;
    switch (use) {
        case FileUse::Main:
            focused = shown = cursor;
            choosing = fc->configMode == CM_MAIN_MENU;
            break;
        case FileUse::Open:
            focused = shown = cursor;
            question.yes = Tr(Str::FileSelectStart);
            question.index = fc->confirmButtonIndex;
            question.alpha = fc->selectMode == SM_CONFIRM_FILE ? 1.0f : 0.0f;
            break;
        case FileUse::CopyFrom:
            focused = shown = fc->configMode == CM_SELECT_COPY_SOURCE ? cursor : -1;
            choosing = fc->configMode == CM_SELECT_COPY_SOURCE;
            break;
        case FileUse::CopyTo:
            focused = fc->configMode == CM_SELECT_COPY_DEST ? cursor : -1;
            marked = shown = source;
            choosing = fc->configMode == CM_SELECT_COPY_DEST;
            break;
        case FileUse::CopyConfirm: {
            char note[64];
            snprintf(note, sizeof(note), Tr(Str::FileSelectCopyNote), source + 1, fc->copyDestFileIndex + 1);
            focused = fc->copyDestFileIndex;
            marked = shown = source;
            question.yes = Tr(Str::FileSelectCopy);
            question.note = note;
            question.index = fc->configMode == CM_COPY_CONFIRM ? cursor : 1;
            question.alpha = GameAlpha(fc->confirmButtonAlpha[FS_BTN_CONFIRM_YES]);
            break;
        }
        case FileUse::CopyDone:
            focused = shown = fc->copyDestFileIndex;
            marked = source;
            break;
        case FileUse::Erase:
            focused = shown = fc->configMode == CM_ERASE_SELECT ? cursor : -1;
            choosing = fc->configMode == CM_ERASE_SELECT;
            break;
        case FileUse::EraseConfirm:
            focused = shown = source;
            question.yes = Tr(Str::FileSelectErase);
            question.note = Tr(Str::FileSelectEraseNote);
            question.index = fc->configMode == CM_ERASE_CONFIRM ? cursor : 1;
            question.alpha = GameAlpha(fc->confirmButtonAlpha[FS_BTN_CONFIRM_YES]);
            break;
        case FileUse::EraseDone:
            break;
    }

    // An empty file is a new game only where one can be started; elsewhere it is an empty place and has no details
    const bool starting = use == FileUse::Main || open;
    const char* emptyLabel = Tr(starting ? Str::FileSelectNewGame : Str::FileSelectEmpty);
    if (!starting && shown >= 0 && shown <= 2 && !Save_GetSaveMetaInfo(shown)->valid) {
        shown = -1;
    }

    const float cardW = std::min(v.frame.w * 0.46f, 760.0f * u);
    const float cardH = 150.0f * u;
    const float gap = 18.0f * u;
    const float left = v.frame.x + v.m;
    for (int i = 0; i < 3; i++) {
        const ImVec2 cmin(left, top + i * (cardH + gap));
        const ImVec2 cmax(cmin.x + cardW, cmin.y + cardH);
        float cardAlpha = alpha * (open && i == cursor ? 1.0f : GameAlpha(fc->fileButtonAlpha[i]));
        // Cards the present question cannot take: empty files to copy or erase, used ones to copy to
        const bool valid = Save_GetSaveMetaInfo(i)->valid != 0;
        if (((use == FileUse::CopyFrom || use == FileUse::Erase) && !valid) ||
            (use == FileUse::CopyTo && valid && i != source)) {
            cardAlpha *= 0.55f;
        }
        if (choosing && !(use == FileUse::CopyTo && i == source)) {
            AddHit(v, Input::Hit::FileCard, i, cmin, cmax);
        }
        DrawCard(dl, i, cmin, cmax, u, cardAlpha, i == focused, i == marked, emptyLabel, v.now, v.reducedMotion);
    }

    const ImVec2 dmin(left + cardW + 32.0f * u, top);
    const ImVec2 dmax(v.frame.Right() - v.m, top + 3 * cardH + 2 * gap);
    if (dmax.x - dmin.x > 200.0f * u && shown >= 0 && shown <= 2) {
        const float info = open ? std::max(GameAlpha(fc->fileInfoAlpha[shown]), 0.35f) : 1.0f;
        DrawDetail(dl, v, shown, dmin, dmax, alpha * info, question);
    }

    // Bottom row: copy, erase and options, or the way back while files are copied and erased
    const float by = top + 3 * (cardH + gap) + 6.0f * u;
    const float bh = 60.0f * u;
    const float bw = (cardW - 2 * gap) / 3.0f;
    if (use == FileUse::Main) {
        const char* labels[3] = { Tr(Str::FileSelectCopy), Tr(Str::FileSelectErase), Tr(Str::FileSelectOptions) };
        for (int i = 0; i < 3; i++) {
            const ImVec2 bmin(left + i * (bw + gap), by);
            const ImVec2 bmax(bmin.x + bw, by + bh);
            const float a = alpha * GameAlpha(i == 2 ? fc->optionButtonAlpha : fc->actionButtonAlpha[i]);
            if (choosing) {
                AddHit(v, Input::Hit::FileButton, FS_BTN_MAIN_COPY + i, bmin, bmax);
            }
            PanelButton(dl, v, bmin, bmax, a, cursor == FS_BTN_MAIN_COPY + i, 30.0f * u, labels[i]);
        }
    } else if (use == FileUse::CopyFrom || use == FileUse::CopyTo || use == FileUse::Erase) {
        const ImVec2 bmin(left, by);
        const ImVec2 bmax(left + bw, by + bh);
        if (choosing) {
            AddHit(v, Input::Hit::FileButton, FS_BTN_COPY_QUIT, bmin, bmax);
        }
        PanelButton(dl, v, bmin, bmax, alpha * GameAlpha(fc->confirmButtonAlpha[FS_BTN_CONFIRM_QUIT]),
                    choosing && cursor == FS_BTN_COPY_QUIT, 30.0f * u, Tr(Str::FileSelectBack));
    }

    // Original warning labels, shown while the cursor is on something that cannot be used
    const char* warning = fc->emptyFileTextAlpha > 0 ? WarningText(fc->warningLabel) : nullptr;
    if (warning != nullptr) {
        const float ts = 30.0f * u;
        const float w = TextWidth(ts, warning) + 48.0f * u;
        const ImVec2 wmin(v.image.x + (v.image.w - w) * 0.5f, v.frame.Bottom() - v.m - 150.0f * u);
        Panel(dl, wmin, ImVec2(wmin.x + w, wmin.y + ts + 28.0f * u), u, alpha, false, v.now, v.reducedMotion);
        Text(dl, ts, ImVec2(wmin.x + 24.0f * u, wmin.y + 14.0f * u), Theme::kAccent, alpha, warning);
    }

    Hints(dl, v, alpha,
          { ButtonHint(Glyphs::Button::A, Tr(Str::FileSelectConfirm)),
            ButtonHint(Glyphs::Button::B, Tr(Str::FileSelectBack), true) });
}

// --- Quest --------------------------------------------------------------------------------------------------------

void DrawQuests(ImDrawList* dl, const View& v, float alpha) {
    const FileChooseContext* fc = v.fc;
    const float u = v.u;
    const float top = Title(dl, v, alpha, Tr(Str::QuestTitle)) + 24.0f * u;
    const int file = std::clamp<int>(fc->buttonIndex, 0, 2);

    struct Card {
        const QuestInfo* quest;
        std::vector<std::string> name;
        std::vector<std::string> text;
    };
    std::vector<Card> cards;
    for (const QuestInfo& quest : kQuests) {
        if (!SohFileSelect_IsQuestHidden(quest.quest)) {
            cards.push_back({ &quest, {}, {} });
        }
    }
    if (cards.empty()) {
        return;
    }
    const float gap = 24.0f * u;
    const float room = v.frame.w - v.m * 2.0f;
    const int count = static_cast<int>(cards.size());
    const float w = std::min((room - gap * (count - 1)) / count, 480.0f * u);
    const float pad = 26.0f * u;
    const float iconSize = 104.0f * u;
    const float nameSize = 38.0f * u;
    const float textSize = 27.0f * u;
    float h = 0.0f;
    size_t nameLines = 1;
    for (Card& card : cards) {
        card.name = Wrap(nameSize, w - pad * 2.0f, Tr(card.quest->name));
        card.text = Wrap(textSize, w - pad * 2.0f, Tr(card.quest->text));
        nameLines = std::max(nameLines, card.name.size());
    }
    const float nameTop = 44.0f * u + iconSize + 28.0f * u;
    const float textTop = nameTop + nameLines * nameSize * 1.15f + 34.0f * u;
    for (const Card& card : cards) {
        h = std::max(h, textTop + card.text.size() * textSize * 1.3f + 40.0f * u);
    }
    // In the middle of the room above the hints
    const float cardTop = top + std::max(0.0f, (v.frame.Bottom() - v.m - 80.0f * u - top - h) * 0.4f);

    auto gui = Gui();
    for (int i = 0; i < count; i++) {
        const Card& card = cards[i];
        const bool focused = fc->questType[file] == card.quest->quest;
        const ImVec2 min(v.frame.x + v.m + i * (w + gap), cardTop);
        const ImVec2 max(min.x + w, min.y + h);
        const float cx = (min.x + max.x) * 0.5f;
        AddHit(v, Input::Hit::FileQuest, card.quest->quest, min, max);
        Panel(dl, min, max, u, alpha, focused, v.now, v.reducedMotion);
        const float lit = alpha * (focused ? 1.0f : 0.62f);
        const ImVec2 icon(cx, min.y + 44.0f * u + iconSize * 0.5f);
        dl->AddCircleFilled(icon, iconSize * 0.74f, Theme::Color(Theme::kBackground, lit * 0.7f), 48);
        dl->AddCircle(icon, iconSize * 0.74f, Theme::Color(focused ? Theme::kAccent : Theme::kTextSecondary, lit * 0.6f),
                      48, std::max(1.0f, 2.0f * u));
        ImTextureID tex = gui != nullptr ? gui->GetTextureByName(card.quest->icon) : nullptr;
        if (tex != nullptr) {
            dl->AddImage(tex, ImVec2(icon.x - iconSize * 0.5f, icon.y - iconSize * 0.5f),
                         ImVec2(icon.x + iconSize * 0.5f, icon.y + iconSize * 0.5f), ImVec2(0, 0), ImVec2(1, 1),
                         Theme::Color({ 255, 255, 255 }, lit));
        }
        float y = min.y + nameTop;
        for (const std::string& line : card.name) {
            Text(dl, nameSize, ImVec2(cx - TextWidth(nameSize, line.c_str()) * 0.5f, y), Theme::kTextPrimary,
                 alpha * (focused ? 1.0f : 0.8f), line.c_str());
            y += nameSize * 1.15f;
        }
        y = min.y + textTop - 18.0f * u;
        dl->AddLine(ImVec2(cx - 36.0f * u, y), ImVec2(cx + 36.0f * u, y),
                    Theme::Color(Theme::kAccent, alpha * (focused ? 1.0f : 0.4f)), std::max(1.0f, 2.0f * u));
        y = min.y + textTop;
        for (const std::string& line : card.text) {
            Text(dl, textSize, ImVec2(cx - TextWidth(textSize, line.c_str()) * 0.5f, y), Theme::kTextSecondary,
                 alpha * (focused ? 1.0f : 0.8f), line.c_str());
            y += textSize * 1.3f;
        }
    }

    Hints(dl, v, alpha,
          { ButtonHint(Glyphs::Button::Stick, Tr(Str::FileSelectChoose)),
            ButtonHint(Glyphs::Button::A, Tr(Str::FileSelectConfirm)),
            ButtonHint(Glyphs::Button::B, Tr(Str::FileSelectBack), true) });
}

// --- Name ---------------------------------------------------------------------------------------------------------

void DrawName(ImDrawList* dl, const View& v, float alpha) {
    const FileChooseContext* fc = v.fc;
    const float u = v.u;
    const float top = Title(dl, v, alpha, Tr(Str::NameTitle));
    const uint8_t* name = Save_GetSaveMetaInfo(std::clamp<int>(fc->buttonIndex, 0, 2))->playerName;
    const float cx = v.frame.x + v.frame.w * 0.5f;

    // The letters of the name; the bar shows where the next one goes
    const float slotW = 74.0f * u;
    const float slotH = 88.0f * u;
    const float slotGap = 12.0f * u;
    const float slotsX = cx - (kNameLength * slotW + (kNameLength - 1) * slotGap) * 0.5f;
    const float slotsY = top + 10.0f * u;
    for (int i = 0; i < kNameLength; i++) {
        const ImVec2 min(slotsX + i * (slotW + slotGap), slotsY);
        const ImVec2 max(min.x + slotW, min.y + slotH);
        const bool caret = i == fc->newFileNameCharCount;
        dl->AddRectFilled(min, max, Theme::Color(Theme::kPanel, alpha * (caret ? 0.9f : 0.72f)), 10.0f * u);
        dl->AddRect(min, max, Theme::Color(caret ? Theme::kAccent : Theme::kTextSecondary, alpha * (caret ? 0.9f : 0.25f)),
                    10.0f * u, 0, std::max(1.0f, (caret ? 2.5f : 1.0f) * u));
        const std::string letter =
            IsEuropean() ? std::string(1, z2ASCII(name[i])) : decodeNTSCPlayerNameChar(name[i]);
        if (letter != " ") {
            const float size = 58.0f * u;
            Text(dl, size, ImVec2((min.x + max.x - TextWidth(size, letter.c_str())) * 0.5f, min.y + 12.0f * u),
                 Theme::kTextPrimary, alpha, letter.c_str());
        }
        const float blink = v.reducedMotion || std::fmod(v.now, 1.0) < 0.6 ? 1.0f : 0.25f;
        dl->AddRectFilled(ImVec2(min.x + 14.0f * u, max.y - 12.0f * u), ImVec2(max.x - 14.0f * u, max.y - 8.0f * u),
                          Theme::Color(caret ? Theme::kAccent : Theme::kTextSecondary,
                                       alpha * (caret ? blink : 0.35f)));
    }

    // Keyboard
    const float keyW = 66.0f * u;
    const float keyH = 62.0f * u;
    const float keyGap = 8.0f * u;
    const float gridW = kKeyColumns * keyW + (kKeyColumns - 1) * keyGap;
    const float gridH = (kKeyRows + 1) * keyH + kKeyRows * keyGap + 8.0f * u;
    const float pad = 24.0f * u;
    const ImVec2 grid(cx - gridW * 0.5f, slotsY + slotH + 28.0f * u + pad);
    Panel(dl, ImVec2(grid.x - pad, grid.y - pad), ImVec2(grid.x + gridW + pad, grid.y + gridH + pad), u, alpha, false,
          v.now, v.reducedMotion);
    const auto key = [&](ImVec2 min, ImVec2 max, bool focused) {
        if (focused) {
            dl->AddRectFilled(min, max, Theme::Color(Theme::kAccent, alpha * 0.92f), 9.0f * u);
        } else {
            dl->AddRectFilled(min, max, Theme::Color(Theme::kBackground, alpha * 0.55f), 9.0f * u);
            dl->AddRect(min, max, Theme::Color(Theme::kTextSecondary, alpha * 0.18f), 9.0f * u, 0, std::max(1.0f, u));
        }
    };
    const auto label = [&](ImVec2 min, ImVec2 max, bool focused, float size, const char* text) {
        const ImVec2 pos((min.x + max.x - TextWidth(size, text)) * 0.5f, (min.y + max.y - size) * 0.5f);
        if (focused) {
            DarkText(dl, size, pos, alpha, text);
        } else {
            Text(dl, size, pos, Theme::kTextPrimary, alpha, text);
        }
    };
    for (int i = 0; i < kKeyColumns * kKeyRows; i++) {
        const ImVec2 min(grid.x + (i % kKeyColumns) * (keyW + keyGap), grid.y + (i / kKeyColumns) * (keyH + keyGap));
        const ImVec2 max(min.x + keyW, min.y + keyH);
        const bool focused = fc->kbdY != kKeyRows && fc->charIndex == i;
        AddHit(v, Input::Hit::FileKey, i, min, max);
        key(min, max, focused);
        if (kNameKeys[i] == ' ') {
            // The space, drawn as the usual open box
            const ImVec2 points[4] = { ImVec2(min.x + keyW * 0.26f, min.y + keyH * 0.5f),
                                       ImVec2(min.x + keyW * 0.26f, min.y + keyH * 0.66f),
                                       ImVec2(min.x + keyW * 0.74f, min.y + keyH * 0.66f),
                                       ImVec2(min.x + keyW * 0.74f, min.y + keyH * 0.5f) };
            dl->AddPolyline(points, 4, Theme::Color(focused ? Theme::kBackground : Theme::kTextPrimary, alpha), 0,
                            std::max(1.5f, 3.0f * u));
        } else {
            const char text[2] = { kNameKeys[i], '\0' };
            label(min, max, focused, 36.0f * u, text);
        }
    }

    // Delete and Done lie under the columns the cursor reaches them from (9-10 and 11-13)
    const float rowY = grid.y + kKeyRows * (keyH + keyGap) + 8.0f * u;
    const struct {
        int button;
        int column;
        int columns;
        Str text;
    } buttons[2] = { { FS_KBD_BTN_BACKSPACE, 8, 2, Str::NameDelete }, { FS_KBD_BTN_END, 10, 3, Str::NameDone } };
    for (const auto& button : buttons) {
        const ImVec2 min(grid.x + button.column * (keyW + keyGap), rowY);
        const ImVec2 max(min.x + button.columns * keyW + (button.columns - 1) * keyGap, rowY + keyH);
        const bool focused = fc->kbdY == kKeyRows && fc->kbdX == button.button;
        AddHit(v, Input::Hit::FileKeyButton, button.button, min, max);
        key(min, max, focused);
        label(min, max, focused, 30.0f * u, Tr(button.text));
    }

    const bool typing = Input::GetAppliedScheme() == Input::Scheme::MouseKeyboard &&
                        Input::ActiveDevice() == Input::Device::Keyboard;
    if (typing) {
        const float size = 27.0f * u;
        Text(dl, size, ImVec2(grid.x + 6.0f * u, rowY + (keyH - size) * 0.5f), Theme::kTextSecondary, alpha,
             Tr(Str::NameTypeHint));
        Hints(dl, v, alpha,
              { KeyHint(28, Tr(Str::NameDone)), KeyHint(14, Tr(Str::NameDelete)),
                ButtonHint(Glyphs::Button::B, Tr(Str::FileSelectBack), true) });
    } else {
        Hints(dl, v, alpha,
              { ButtonHint(Glyphs::Button::A, Tr(Str::FileSelectChoose)),
                ButtonHint(Glyphs::Button::B, Tr(Str::NameDelete)),
                ButtonHint(Glyphs::Button::Start, Tr(Str::NameDone)) });
    }
    Input::CollectTyping();
}

// --- Options ------------------------------------------------------------------------------------------------------

void DrawOptions(ImDrawList* dl, const View& v, float alpha) {
    const float u = v.u;
    const float top = Title(dl, v, alpha, Tr(Str::FileSelectOptions)) + 12.0f * u;

    struct Choice {
        const char* name;
        const char* text; // what it does, under the name of the row
    };
    struct Row {
        const char* name;
        std::vector<Choice> choices;
    };
    std::vector<Row> rows = {
        { Tr(Str::OptionSound),
          { { Tr(Str::OptionStereo), Tr(Str::OptionStereoText) },
            { Tr(Str::OptionMono), Tr(Str::OptionMonoText) },
            { Tr(Str::OptionHeadset), Tr(Str::OptionHeadsetText) },
            { Tr(Str::OptionSurround), Tr(Str::OptionSurroundText) } } },
        { Tr(Str::OptionTargeting),
          { { Tr(Str::OptionSwitch), Tr(Str::OptionSwitchText) }, { Tr(Str::OptionHold), Tr(Str::OptionHoldText) } } },
    };
    if (HasLanguageRow()) {
        rows.push_back({ Tr(Str::OptionLanguage),
                         { { "English", Tr(Str::OptionLanguageText) },
                           { "Deutsch", Tr(Str::OptionLanguageText) },
                           { "Fran\xC3\xA7"
                             "ais",
                             Tr(Str::OptionLanguageText) } } });
    }

    const float width = std::min(v.frame.w - v.m * 2.0f, 1480.0f * u);
    const float rowH = 150.0f * u;
    const float gap = 18.0f * u;
    const float pad = 30.0f * u;
    const float pillW = 186.0f * u;
    const float pillH = 66.0f * u;
    const float pillGap = 12.0f * u;
    const float left = v.frame.x + v.m;
    const int selected = *OptionsRow();
    for (int r = 0; r < static_cast<int>(rows.size()); r++) {
        const Row& row = rows[r];
        const ImVec2 min(left, top + r * (rowH + gap));
        const ImVec2 max(left + width, min.y + rowH);
        const bool focused = r == selected;
        const int value = OptionsValue(r);
        AddHit(v, Input::Hit::FileOptionRow, r, min, max);
        Panel(dl, min, max, u, alpha, focused, v.now, v.reducedMotion);

        const float pills = row.choices.size() * pillW + (row.choices.size() - 1) * pillGap;
        const float px = max.x - pad - pills;
        const std::vector<std::string> text =
            value >= 0 && value < static_cast<int>(row.choices.size())
                ? Wrap(25.0f * u, px - min.x - pad * 2.0f, row.choices[value].text)
                : std::vector<std::string>();
        const float block = 40.0f * u + text.size() * 32.0f * u;
        float y = min.y + (rowH - block) * 0.5f - 2.0f * u;
        Text(dl, 36.0f * u, ImVec2(min.x + pad, y), Theme::kTextPrimary, alpha, row.name);
        y += 46.0f * u;
        for (const std::string& line : text) {
            Text(dl, 25.0f * u, ImVec2(min.x + pad, y), Theme::kTextSecondary, alpha, line.c_str());
            y += 32.0f * u;
        }

        for (int c = 0; c < static_cast<int>(row.choices.size()); c++) {
            const ImVec2 bmin(px + c * (pillW + pillGap), min.y + (rowH - pillH) * 0.5f);
            const ImVec2 bmax(bmin.x + pillW, bmin.y + pillH);
            const float size = 29.0f * u;
            const ImVec2 pos((bmin.x + bmax.x - TextWidth(size, row.choices[c].name)) * 0.5f,
                             (bmin.y + bmax.y - size) * 0.5f);
            AddHit(v, Input::Hit::FileOption, r * 8 + c, bmin, bmax);
            if (c == value) {
                dl->AddRectFilled(bmin, bmax, Theme::Color(Theme::kAccent, alpha * (focused ? 0.95f : 0.7f)),
                                  12.0f * u);
                DarkText(dl, size, pos, alpha, row.choices[c].name);
            } else {
                dl->AddRectFilled(bmin, bmax, Theme::Color(Theme::kBackground, alpha * 0.55f), 12.0f * u);
                dl->AddRect(bmin, bmax, Theme::Color(Theme::kTextSecondary, alpha * 0.25f), 12.0f * u, 0,
                            std::max(1.0f, u));
                Text(dl, size, pos, Theme::kTextPrimary, alpha * 0.85f, row.choices[c].name);
            }
        }
    }

    Text(dl, 26.0f * u, ImVec2(left + 4.0f * u, top + rows.size() * (rowH + gap) + 10.0f * u), Theme::kTextSecondary,
         alpha, Tr(Str::OptionSavedHint));
    Hints(dl, v, alpha,
          { ButtonHint(Glyphs::Button::Stick, Tr(Str::FileSelectChoose)),
            ButtonHint(Glyphs::Button::B, Tr(Str::FileSelectBack), true) });
}

void DrawScreen(ImDrawList* dl, const View& v, Screen screen, float alpha) {
    if (alpha <= 0.0f) {
        return;
    }
    switch (screen) {
        case Screen::Files:
            DrawFiles(dl, v, alpha);
            break;
        case Screen::Quest:
            DrawQuests(dl, v, alpha);
            break;
        case Screen::Name:
            DrawName(dl, v, alpha);
            break;
        case Screen::Options:
            DrawOptions(dl, v, alpha);
            break;
        default:
            break;
    }
}

// --- Hooks --------------------------------------------------------------------------------------------------------

// The Modern screens lay out some choices differently from the original: the buttons follow what is on screen.
void AdaptInput(FileChooseContext* fc) {
    ::Input* input = &fc->state.input[0];
    const bool config = fc->menuMode == FS_MENU_MODE_CONFIG;
    if (config && fc->configMode == CM_QUEST_MENU && CHECK_BTN_ALL(input->press.button, BTN_START)) {
        // Start confirms here too, as in the rest of the menu
        input->press.button |= BTN_A;
    }
    if ((config && (fc->configMode == CM_COPY_CONFIRM || fc->configMode == CM_ERASE_CONFIRM)) ||
        (fc->menuMode == FS_MENU_MODE_SELECT && fc->selectMode == SM_CONFIRM_FILE)) {
        // The two answers are side by side instead of one above the other
        if (std::abs(input->rel.stick_x) > 30 && std::abs(input->rel.stick_y) <= 30) {
            input->rel.stick_y = input->rel.stick_x;
        }
        if (CHECK_BTN_ANY(input->press.button, BTN_DLEFT | BTN_DRIGHT)) {
            input->press.button |= BTN_DDOWN;
        }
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
        if (ModernHandles(sCtx)) {
            AdaptInput(sCtx);
        }
    });
    // Called where the original draws each window of the menu and the controls text.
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

bool IsNameEntry(const FileChooseContext* fc) {
    if (fc == nullptr) {
        fc = IsActive() ? sCtx : nullptr;
    }
    return sOn && fc != nullptr && ModernHandles(fc) && fc->menuMode == FS_MENU_MODE_CONFIG &&
           fc->configMode == CM_NAME_ENTRY;
}

int32_t NameKeyFor(uint32_t codepoint) {
    // Accented letters of European keyboards write their plain letter
    static const struct {
        uint32_t first;
        uint32_t last;
        char letter;
    } kPlain[] = {
        { 0xC0, 0xC5, 'A' }, { 0xC7, 0xC7, 'C' }, { 0xC8, 0xCB, 'E' }, { 0xCC, 0xCF, 'I' }, { 0xD1, 0xD1, 'N' },
        { 0xD2, 0xD6, 'O' }, { 0xD9, 0xDC, 'U' }, { 0xE0, 0xE5, 'a' }, { 0xE7, 0xE7, 'c' }, { 0xE8, 0xEB, 'e' },
        { 0xEC, 0xEF, 'i' }, { 0xF1, 0xF1, 'n' }, { 0xF2, 0xF6, 'o' }, { 0xF9, 0xFC, 'u' },
    };
    for (const auto& range : kPlain) {
        if (codepoint >= range.first && codepoint <= range.last) {
            codepoint = static_cast<uint32_t>(range.letter);
        }
    }
    if (codepoint < 0x20 || codepoint > 0x7E) {
        return -1;
    }
    const char* key = strchr(kNameKeys, static_cast<char>(codepoint));
    return key != nullptr ? static_cast<int32_t>(key - kNameKeys) : -1;
}

bool IsNameFull(const FileChooseContext* fc) {
    const uint8_t* name = Save_GetSaveMetaInfo(std::clamp<int>(fc->buttonIndex, 0, 2))->playerName;
    return fc->newFileNameCharCount == kNameLength - 1 && name[kNameLength - 1] != EmptyNameCode();
}

void ClearName(FileChooseContext* fc) {
    uint8_t* name = Save_GetSaveMetaInfo(std::clamp<int>(fc->buttonIndex, 0, 2))->playerName;
    std::fill(name, name + kNameLength, EmptyNameCode());
    fc->newFileNameCharCount = 0;
}

uint8_t* OptionsRow() {
    return IsEuropean() ? FileChoose_GetSelectedSetting() : FileChoose_GetSelectedSettingNES();
}

int32_t OptionsValue(int32_t row) {
    switch (row) {
        case FS_SETTING_AUDIO:
            return gSaveContext.audioSetting;
        case FS_SETTING_TARGET:
            return gSaveContext.zTargetSetting;
        case FS_SETTING_LANGUAGE:
            return gSaveContext.language;
        default:
            return -1;
    }
}

void SetOptionsValue(int32_t row, int32_t value) {
    switch (row) {
        case FS_SETTING_AUDIO:
            gSaveContext.audioSetting = static_cast<u8>(value);
            break;
        case FS_SETTING_TARGET:
            gSaveContext.zTargetSetting = static_cast<u8>(value);
            break;
        case FS_SETTING_LANGUAGE:
            // As FileChoose_UpdateOptionsMenu does when the stick changes it
            gSaveContext.language = static_cast<u8>(value);
            CVarSetInteger(CVAR_SETTING("Languages"), value);
            GameInteractor_ExecuteOnSetGameLanguage();
            break;
        default:
            break;
    }
}

void Draw(ImDrawList* dl, const Rect& image) {
    if (!IsActive()) {
        sFadeOutStart = -1.0;
        return;
    }
    EnsureTextures();
    const FileChooseContext* fc = sCtx;
    View v;
    v.fc = fc;
    v.image = image;
    v.frame = Layout::ComputeHudFrame(image, false);
    v.m = Layout::ComputeSafeMargin(v.frame);
    // The tallest screen needs 750 units: a larger interface scale stops there
    v.u = std::min(Layout::ComputeUnit(v.frame, GetUiScale()), (v.frame.h - v.m * 2.0f) / 750.0f);
    v.now = ImGui::GetTime();
    v.reducedMotion = IsReducedMotion();
    v.live = false;

    const bool selectMode = fc->menuMode == FS_MENU_MODE_SELECT;
    float master = std::clamp(fc->windowAlpha / 200.0f, 0.0f, 1.0f);
    if (selectMode && fc->selectMode >= SM_FADE_OUT) {
        if (sFadeOutStart < 0.0) {
            sFadeOutStart = v.now;
        }
        master *= std::max(0.0f, 1.0f - static_cast<float>((v.now - sFadeOutStart) / kFadeOutSeconds));
    } else {
        sFadeOutStart = -1.0;
    }

    // Change of screen
    if (v.now - sLastDraw > 0.5) {
        sScreen = sLeaving = Screen::None; // back from the game or from a list of the original menu
    }
    sLastDraw = v.now;
    const Screen screen = ScreenOf(fc);
    if (screen != sScreen) {
        sLeaving = sScreen;
        sScreen = screen;
        sScreenStart = v.now;
    }
    const float elapsed = static_cast<float>(v.now - sScreenStart);
    const float leave = sLeaving != Screen::None ? std::max(0.0f, 1.0f - elapsed / kLeaveSeconds) : 0.0f;
    const float enter =
        std::clamp((elapsed - (sLeaving != Screen::None ? kLeaveSeconds : 0.0f)) / kEnterSeconds, 0.0f, 1.0f);
    if (master <= 0.0f) {
        return;
    }

    // Soft vignette behind the menu so text stays readable over the bright sky.
    const float shade =
        master * (sScreen == Screen::None ? leave : sLeaving == Screen::None ? enter : 1.0f);
    dl->AddRectFilledMultiColor(ImVec2(image.x, image.y), ImVec2(image.Right(), image.Bottom()),
                                Theme::Color(Theme::kBackground, shade * 0.55f),
                                Theme::Color(Theme::kBackground, shade * 0.15f),
                                Theme::Color(Theme::kBackground, shade * 0.15f),
                                Theme::Color(Theme::kBackground, shade * 0.55f));

    if (leave > 0.0f) {
        DrawScreen(dl, v, sLeaving, master * leave);
    } else {
        v.live = enter > 0.5f;
        DrawScreen(dl, v, sScreen, master * enter);
    }
}

} // namespace Modern::FileSelect
