#pragma once

#include <stdint.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

// Modern renderer: per-pixel lighting, sun shadows and post-processing for the 3D world.
// The game opens a "world pass" with gSPModernWorldBegin (scene lighting for that frame) before its 3D geometry and
// closes it with gSPModernWorldEnd after it, so menus and HUD drawn later are left untouched. World space is the
// space of the modelview stack (OoT folds its camera into the projection matrix).

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ModernSceneParams {
    float sunDir[4];      // xyz: unit vector towards the key light; w: 1 outdoors (sun or moon), 0 indoors
    float sunColor[4];    // rgb: key light colour (0..1); a: shadow darkness (0..1)
    float skyColor[4];    // rgb: ambient light from above
    float groundColor[4]; // rgb: ambient light from below
    float fogColor[4];    // rgb: scene fog colour
    float eye[4];         // xyz: camera position; w: time in seconds (animation)
    float at[4];          // xyz: camera target
    float lighting[4];    // x: lighting strength, y: surface relief, z: specular, w: rim light
    float post[4];        // x: ambient occlusion, y: bloom, z: colour grading, w: sharpening
    float extra[4];       // x: shadow quality (0 off, 1 medium, 2 high), y: vignette, z: AO radius, w: fog distance
} ModernSceneParams;

#define MODERN_WORLD_BEGIN 1
#define MODERN_WORLD_END 2

// Texture quality: 0 = original sampling, 1 = mipmaps and anisotropic filtering.
void gfx_modern_set_texture_quality(int quality);
// True when the active rendering backend implements the modern renderer.
bool gfx_modern_supported(void);

#ifdef __cplusplus
}

namespace Fast {

// The 3D view of a world pass, captured from the first world triangle (used by screen-space effects).
struct ModernViewInfo {
    float viewProj[4][4]; // RSP projection (camera included): clip = world * viewProj (row vectors)
    float aspectScale;    // clip x multiplier applied for widescreen
    int viewport[4];      // x, y (bottom-left origin), width, height in render target pixels
    bool valid;
};

} // namespace Fast
#endif
