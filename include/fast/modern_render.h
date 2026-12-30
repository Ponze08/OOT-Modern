#pragma once

#include <stddef.h>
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
    float player[4];      // xyz: player position; w: radius within which grass bends away from the player
    float wind[4];        // x, y: wind direction on the ground (x, z); z: strength; w: unused
    float grass[4];       // x: density (0 off), y: blade height, z: radius around the camera, w: unused
    float sky[4];         // x: procedural sky (0 off), y: vertical field of view (degrees), z: overcast, w: unused
    float up[4];          // xyz: camera up vector
    float sunPos[4];      // xyz: unit vector towards the sun (the moon is opposite), w: unused
    float water[16][4];   // water surfaces near the camera: min x, min z, max x, max z
    float waterY[4][4];   // their heights (16 values)
    float waterInfo[4];   // x: number of water surfaces, y..w: unused
    float pointPos[8][4]; // point lights near the camera (torches, fires): x, y, z, radius
    float pointColor[8][4];
    float pointInfo[4];   // x: number of point lights
    float foliage[4];     // x: leaves on tree crowns (0 off), y: wind sway (world units), z, w: unused
    float reflect[4];     // x: shine of polished floors (0..1), y: wetness of the ground in rain (0..1)
    float atmosphere[4];  // x: light shafts (0 off), y: floating dust (0 off), z: eye adaptation (0 off),
                          // w: brightness above which pixels give light shafts besides the sky (windows indoors)
    float cinema[4];      // x: depth of field strength (cutscenes; 0 off), y: focus distance (0: autofocus),
                          // z, w: unused
    float shape[4];       // x: how much the models of characters and objects are rounded (0 off, 1 full)
    float gameLight[5][4]; // the lights the game shades the characters with: colour from everywhere, then direction and
                           // colour of the key light and of the other one
    float debug[4];       // x: 1 tints surfaces recognised as foliage (QA only)
} ModernSceneParams;

#define MODERN_WORLD_BEGIN 1
#define MODERN_WORLD_END 2
#define MODERN_WORLD_OPAQUE_END 3

// Texture quality: 0 = original sampling, 1 = mipmaps and anisotropic filtering.
void gfx_modern_set_texture_quality(int quality);
// Walkable ground of the current scene for procedural grass: 3 vertices per triangle, each x, y, z and a grass flag
// (1 = grass, 0 = other ground that hides grass under it). The data is copied.
void gfx_modern_set_ground(const float* vertices, size_t numTriangles);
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
    float prerender[4];   // pre-rendered background drawn in this pass (target uv x0, y0, x1, y1), empty if x1 <= x0
    bool valid;
};

// Surfaces with holes (tree crowns, fences, gates) for the shadow map, which needs the shape of their texture
struct ModernCutoutBatch {
    uint32_t textureId;
    uint32_t numVertices;
};
struct ModernCutouts {
    const float* vertices; // 8 floats each: world position, texture coordinates, their limits (0: none), 1 for leaves
    size_t numVertices;
    const ModernCutoutBatch* batches; // runs of vertices that share a texture, in order
    size_t numBatches;
};

} // namespace Fast
#endif
