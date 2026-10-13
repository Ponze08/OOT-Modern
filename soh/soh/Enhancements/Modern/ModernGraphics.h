#pragma once

#ifdef __cplusplus

#include <cstdint>

#include "ModernSettings.h"

#define CVAR_MODERN_GRAPHICS_PROFILE CVAR_MODERN("GraphicsProfile")

// Graphics profiles only switch options that already exist in Ship of Harkinian and are purely visual
// (frame interpolation, MSAA, internal resolution, LOD, culling/fade, 3D drops, animated pause Link), the
// OOT Modern visual effects level (Modern: subtle, Maximum: vivid) and the modern renderer (lighting, sun
// shadows (Modern: medium, Maximum: high), ambient occlusion, surface relief, sharp textures).
// Gameplay-affecting options (e.g. actor draw/update distance) are never touched.
namespace Modern {

enum class GraphicsProfile : int32_t {
    Original = 0, // values the player had before the first profile was applied (or SoH defaults)
    Modern = 1,   // 60 FPS interpolation, 4x MSAA, high LOD, widescreen culling, 3D drops
    Maximum = 2,  // Modern + display refresh rate interpolation + 1.5x internal resolution
};

// Applies the profile, saving the player's previous values the first time a non-original profile is used.
void ApplyGraphicsProfile(GraphicsProfile profile);

} // namespace Modern

#endif // __cplusplus
