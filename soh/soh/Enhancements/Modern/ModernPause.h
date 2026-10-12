#pragma once

#ifdef __cplusplus

#include "ModernLayout.h"

struct ImDrawList;

// Modern presentation of the pause menu: Items, Map (world and dungeon), Quest Status and Equipment pages, their
// opening/closing and page-switch transitions, and the save prompt. The original KaleidoScope code keeps running
// (its draw functions also move the cursor, equip items, assign C buttons, switch dungeon floors and play the song
// demos); only its visual output is clipped while this overlay mirrors the real pause state. Game over stays
// original. Draw-only, no input capture.
namespace Modern::Pause {

bool IsActive();

void Draw(ImDrawList* dl, const Layout::Rect& image);

} // namespace Modern::Pause

#endif // __cplusplus
