#pragma once

#ifdef __cplusplus
extern "C" {
#endif
// Lights_DrawGlow (z_lights.c): loads a softer texture for the light around flames, to be drawn stronger than the
// original one. Returns where the display list goes on, null when the Modern renderer is off.
union Gfx* ModernRender_SoftGlow(union Gfx* gfx);
// Colour (red, green, blue) of a point light of the game as the Modern renderer shows it
void ModernRender_LightColor(const unsigned char* color, unsigned char* out);
#ifdef __cplusplus
}
#endif

#ifdef __cplusplus

#include <cstddef>

// Modern renderer (libultraship fast/modern_render.h): per-pixel lighting, sun shadows and screen-space effects
// for the 3D world. The game opens the world pass with this frame's scene lighting before its 3D geometry and
// closes it before the HUD, menus and text; everything is drawn by the original game code.
namespace Modern::Render {

// The active backend implements it (Direct3D 11).
bool IsSupported();
// Modern lighting is enabled and supported.
bool IsActive();
// Pictures in the file of redrawn pictures (0: no file, or switched off).
size_t HdPictureCount();

} // namespace Modern::Render

#endif // __cplusplus
