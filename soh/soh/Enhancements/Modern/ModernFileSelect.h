#pragma once

#ifdef __cplusplus

#include <cstdint>

#include "ModernLayout.h"

struct FileChooseContext;
struct ImDrawList;

// Modern presentation of the file select: main menu, copy, erase, quest choice, name entry, options and the
// "open this file?" confirmation. The original FileChoose state machine keeps handling input, saves and sounds;
// only the option lists of the Randomizer, Boss Rush and Speedrun quests and the Japanese keyboard are still
// drawn by the original code. Draw-only, no input capture (Modern::Input turns the mouse into cursor moves).
namespace Modern::FileSelect {

// True while FileChoose ran this frame and the Modern presentation replaced the original menu.
bool IsActive();

void Draw(ImDrawList* dl, const Layout::Rect& image);

// --- Used by the mouse and keyboard scheme ---

// The Modern name entry takes letters. `fc` is the file select while it runs its own frame, null between the frames
// (then the one drawn last counts).
bool IsNameEntry(const FileChooseContext* fc = nullptr);
// Place of a typed character on the keyboard of the name entry (0..64), or -1 when it has no key.
int32_t NameKeyFor(uint32_t codepoint);
// True when the name has no room for another letter.
bool IsNameFull(const FileChooseContext* fc);
// Empties the name, like erasing it one letter at a time.
void ClearName(FileChooseContext* fc);

// Row of the options menu under the cursor, and what the rows hold.
uint8_t* OptionsRow();
int32_t OptionsValue(int32_t row);
void SetOptionsValue(int32_t row, int32_t value);

} // namespace Modern::FileSelect

#endif // __cplusplus
