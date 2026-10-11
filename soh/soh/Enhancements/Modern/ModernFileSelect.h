#pragma once

#ifdef __cplusplus

#include "ModernLayout.h"

struct ImDrawList;

// Modern presentation of the file select main menu and of the "open this file?" confirmation.
// The original FileChoose state machine keeps handling input, saves, copy/erase, name entry, options and
// quest menus; those sub-screens are still drawn by the original code. Draw-only, no input capture.
namespace Modern::FileSelect {

// True while FileChoose ran this frame and the Modern presentation replaced the original menu.
bool IsActive();

void Draw(ImDrawList* dl, const Layout::Rect& image);

} // namespace Modern::FileSelect

#endif // __cplusplus
