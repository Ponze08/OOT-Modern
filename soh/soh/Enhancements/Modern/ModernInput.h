#pragma once

#ifdef __cplusplus

#include <cstdint>

struct ImVec2;

// OOT Modern control schemes, on top of the existing libultraship input mappings and Ship of Harkinian options:
// - Classic: the player's own mappings and options, untouched.
// - Mouse & keyboard: WASD movement, mouse camera (SoH free look + mouse), mouse aiming, context-sensitive mouse
//   buttons (sword/target in play, confirm/back and pointing in menus), keyboard keys for the other buttons.
// - Controller: modern layout for Xbox / PlayStation / Switch pads (right stick camera, items on the shoulders and
//   face buttons, right-stick/D-pad ocarina, gyro aiming and light bar when the pad has them).
// Applying a scheme saves the replaced mappings and options; Classic puts them back exactly.
namespace Modern::Input {

enum class Scheme : int32_t {
    Classic = 0,
    MouseKeyboard = 1,
    Controller = 2,
};

// Button prompts drawn by the Modern interface.
enum class PromptStyle : int32_t {
    Auto = 0, // follows the device used last
    Keyboard = 1,
    Xbox = 2,
    PlayStation = 3,
    Nintendo = 4,
    N64 = 5,
};

// Family of the device used last (Auto prompts follow it).
enum class Device : int32_t {
    Keyboard = 0,
    Xbox = 1,
    PlayStation = 2,
    Nintendo = 3,
};

// Scheme currently applied to the mappings.
Scheme GetAppliedScheme();
// Applies `scheme` (menu action): restores what the previous scheme replaced, then applies the new one.
void ApplyScheme(Scheme scheme);
// Re-applies camera sensitivity, Y inversion and gyro to the active scheme (menu action).
void ApplyCameraOptions();

Device ActiveDevice();
// Auto resolved to a concrete style (never Auto).
PromptStyle ResolvedPromptStyle();
// Name and family of the first connected pad, for the menu. Returns false when no pad is connected.
bool ConnectedPad(const char** name, Device* family);

// Mouse pointing in the Modern menus: overlays register clickable areas while drawing, the next game frame turns
// hover into the menu's own cursor position and a click into the confirm button.
enum class Hit : uint8_t {
    PauseItem,    // index: item slot 0..23
    PauseEquip,   // index: col + row * 4
    PauseQuest,   // index: quest cursor point
    PausePage,    // index: page (PAUSE_ITEM..PAUSE_EQUIP)
    PauseZ,       // page arrow left
    PauseR,       // page arrow right
    PromptChoice, // index: promptChoice value (0 = yes, 4 = no)
    FileCard,      // index: buttonIndex 0..2
    FileButton,    // index: buttonIndex 3..5 (copy, erase, options; 3 is back while copying and erasing)
    FileConfirm,   // index: 0 = yes, 1 = back
    FileQuest,     // index: quest of a new file (QUEST_NORMAL..)
    FileKey,       // index: charIndex of the name keyboard, 0..64
    FileKeyButton, // index: FS_KBD_BTN_BACKSPACE or FS_KBD_BTN_END
    FileOptionRow, // index: row of the options (FS_SETTING_AUDIO..)
    FileOption,    // index: row * 8 + value
    FileBack,      // the way back of any file select screen
};
void BeginHits();
void AddHit(Hit kind, int32_t index, const ImVec2& min, const ImVec2& max);
// True while the mouse is a pointer in menus (Mouse & keyboard scheme, pointer option on, cursor free).
bool PointerActive();
// Mouse button (0 left, 1 right, 2 middle) that currently stands for the N64 button `bitmask` in the Mouse &
// keyboard scheme (e.g. B is the left button in play, the right one in menus), or -1 when only keys do.
int32_t MouseButtonFor(uint32_t bitmask);
// Takes the letters typed on the computer keyboard since the last frame for the name entry of the file select
// (Mouse & keyboard scheme). Called while the Modern name entry is drawn.
void CollectTyping();

} // namespace Modern::Input

extern "C" {
#endif

// Called by PadMgr right after the controllers are read (pads: OSContPad[4]).
void ModernInput_ProcessPads(void* pads);

#ifdef __cplusplus
}
#endif
