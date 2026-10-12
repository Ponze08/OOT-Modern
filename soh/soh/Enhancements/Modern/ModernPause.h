#pragma once

#ifdef __cplusplus

#include "ModernLayout.h"

struct ImDrawList;

// Modern presentation of the pause menu: Items, Equipment and Quest Status pages, their opening/closing and
// page-switch transitions, and the save prompt. The original KaleidoScope code keeps running (its draw
// functions also move the cursor, equip items, assign C buttons and play the song demos); only its visual
// output is clipped while this overlay mirrors the real pause state. The Map page (and rotations to it) and
// game over stay original. Draw-only, no input capture.
namespace Modern::Pause {

bool IsActive();

void Draw(ImDrawList* dl, const Layout::Rect& image);

} // namespace Modern::Pause

#endif // __cplusplus
