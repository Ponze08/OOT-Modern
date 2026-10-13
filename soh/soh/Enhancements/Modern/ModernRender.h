#pragma once

#ifdef __cplusplus

// Modern renderer (libultraship fast/modern_render.h): per-pixel lighting, sun shadows and screen-space effects
// for the 3D world. The game opens the world pass with this frame's scene lighting before its 3D geometry and
// closes it before the HUD, menus and text; everything is drawn by the original game code.
namespace Modern::Render {

// The active backend implements it (Direct3D 11).
bool IsSupported();
// Modern lighting is enabled and supported.
bool IsActive();

} // namespace Modern::Render

#endif // __cplusplus
