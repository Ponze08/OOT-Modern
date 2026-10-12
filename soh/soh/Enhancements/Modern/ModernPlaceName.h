#pragma once

#ifdef __cplusplus

#include "ModernLayout.h"

struct ImDrawList;

// Modern frame around the original place-name title card (TitleCard_Draw). The localized name texture itself is
// unchanged; the overlay only adds accent lines that fade with the card. Draw-only, no input capture.
namespace Modern::PlaceName {

bool IsVisible();

void Draw(ImDrawList* dl, const Layout::Rect& image);

} // namespace Modern::PlaceName

#endif // __cplusplus
