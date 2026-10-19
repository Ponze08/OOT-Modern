#pragma once

#include <stdbool.h>
#include <stdint.h>

// OOT Modern message box: hooks the message renderer (z_message_PAL.c) calls so the Modern interface can draw the
// real input in place of the N64 button icons of the game's texts and of the ocarina staff notes. Positions are in
// 320x240 units, as the message renderer uses them.

#ifdef __cplusplus
extern "C" {
#endif

// A button icon character of the message font (0x9F A, 0xA0 B, 0xA1 C, 0xA2 L, 0xA3 R, 0xA4 Z, 0xA5..0xA8 C-Up,
// C-Down, C-Left, C-Right) is about to be drawn in a 16 * charScale cell at (x, y). Returns the advance to use when
// the Modern interface draws the real input there instead (at least `originalAdvance`), 0 to draw the original icon.
int16_t ModernDialogue_ButtonIcon(uint8_t character, int16_t x, int16_t y, float charScale, uint8_t alpha,
                                  int16_t originalAdvance);

// An ocarina note (OCARINA_BTN_A, C_DOWN, C_RIGHT, C_LEFT, C_UP) is about to be drawn on the staff as a 16x16 icon at
// (x, y); `demo` for the grey notes of a song being taught. Returns true when the Modern interface draws it instead.
bool ModernDialogue_OcarinaNote(uint8_t button, int16_t x, int16_t y, uint8_t alpha, bool demo);

#ifdef __cplusplus
}

namespace Modern::Dialogue {

// Draws the real-input prompts and the ocarina staff recorded during the latest game frame (ImGui overlay).
void DrawOverlay();

} // namespace Modern::Dialogue

#endif
