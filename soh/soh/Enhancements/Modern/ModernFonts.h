#pragma once

#ifdef __cplusplus

struct ImFont;

namespace Modern {

// Large Montserrat face added to the ImGui atlas by OTRGlobals::Initialize, so titles and big HUD text
// stay sharp instead of upscaling the 24 px menu font.
void SetDisplayFont(ImFont* font);

// Best available face for text drawn at `pixelSize` (falls back to the menu/default font).
ImFont* FontForSize(float pixelSize);

} // namespace Modern

#endif // __cplusplus
