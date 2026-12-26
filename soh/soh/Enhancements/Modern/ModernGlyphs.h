#pragma once

#ifdef __cplusplus

#include <cstdint>

struct ImDrawList;

// Button prompts of the Modern interface. A prompt names an N64 button (what the game asks for) and is drawn as
// the input that really triggers it: the original N64 discs, keyboard keys and mouse buttons, or Xbox,
// PlayStation and Nintendo pad glyphs, read from the current mappings (Input::ResolvedPromptStyle picks the
// family, normally the device used last).
namespace Modern::Glyphs {

enum class Button : uint8_t {
    A,
    B,
    Z,
    R,
    L,
    Start,
    CUp,
    CDown,
    CLeft,
    CRight,
    CItems, // the three item C buttons together (C-Left, C-Down, C-Right)
    DUp,
    DDown,
    DLeft,
    DRight,
    Stick, // the control stick (movement keys on a keyboard)
};

// Width of the prompt at `height` pixels.
float Width(Button button, float height);

// Draws the prompt with its left edge at `x`, vertically centred on `centerY`. Returns its width.
float Draw(ImDrawList* dl, float x, float centerY, float height, Button button, float alpha);

// A key of the computer keyboard by its scancode, e.g. 28 for Enter.
float KeyWidth(int scancode, float height);
float DrawKey(ImDrawList* dl, float x, float centerY, float height, int scancode, float alpha);

// True when prompts use the original N64 look (Classic-like discs).
bool IsN64Style();

} // namespace Modern::Glyphs

#endif // __cplusplus
