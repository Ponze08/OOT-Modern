#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Rebuilds a small RGBA picture at 4x (edge-directed interpolation plus edge steepening, the same reconstruction the
// Modern renderer applies to the title pictures), for game-side GUI textures such as the pause maps and the item
// icons. The transparency of the picture is kept.
// `out` must hold (width * 4) * (height * 4) * 4 bytes. Returns false for sizes it does not handle (over 512).
bool gfx_modern_upscale_picture(const uint8_t* rgba, uint32_t width, uint32_t height, uint8_t* out);

#ifdef __cplusplus
}
#endif
