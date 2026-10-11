#pragma once

#ifdef __cplusplus

#include "ModernLayout.h"

struct ImDrawList;

// Modern presentation of the pause menu Items and Equipment pages. The original KaleidoScope code keeps
// running (its draw functions also move the cursor, equip items and assign C buttons); only its visual
// output is clipped while this overlay mirrors the real pause state. Map and Quest pages, page rotations
// to them, the save prompt and game over stay original. Draw-only, no input capture.
namespace Modern::Pause {

bool IsActive();

void Draw(ImDrawList* dl, const Layout::Rect& image);

} // namespace Modern::Pause

#endif // __cplusplus
