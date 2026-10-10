#pragma once

#ifdef __cplusplus

#include <cstdint>

// Layout math for OOT Modern overlays. Pure functions (no ImGui/game state) so the rules stay explicit:
// every size is derived from the real game image rectangle and the user's UI scale, never from a fixed resolution.
namespace Modern::Layout {

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    float Right() const {
        return x + w;
    }
    float Bottom() const {
        return y + h;
    }
    bool IsEmpty() const {
        return w <= 1.0f || h <= 1.0f;
    }
};

struct Point {
    float x = 0.0f;
    float y = 0.0f;
};

// Mirrors how libultraship (Fast3dGui::DrawGame) places the game framebuffer inside the "Main Game" window.
struct GameImageParams {
    int32_t lowResMode = 0; // CVAR_LOW_RES_MODE: 1 = N64 mode (pillarboxed 4:3)
    bool advancedResolution = false;
    bool pixelPerfect = false;
    bool ignoreAspectCorrection = false;
    uint32_t renderWidth = 0;
    uint32_t renderHeight = 0;
    int32_t integerScaleFactor = 1;
};

Rect ComputeGameImageRect(const Rect& gameWindow, const GameImageParams& params);

// Area the Modern HUD is laid out in. On screens wider than 16:9 the HUD is kept inside a centered 16:9 frame
// unless `fullWidth` is requested; narrower screens (4:3, 16:10) use the whole image.
Rect ComputeHudFrame(const Rect& image, bool fullWidth);

// One layout unit: 1px at 1080 lines of game image and 100% scale.
float ComputeUnit(const Rect& frame, float uiScale);

// Safe margin from the frame edges, independent of UI scale so larger HUDs grow inwards.
float ComputeSafeMargin(const Rect& frame);

// Converts N64 HUD coordinates (320x240 space, horizontally extended for widescreen like
// OTRGetDimensionFromLeftEdge/RightEdge) into screen coordinates inside `image`.
Point N64ToScreen(const Rect& image, float n64X, float n64Y);

// Horizontal fill fractions of a heart whose filled *area* equals 1/4, 2/4 and 3/4.
// Returned as fractions of the heart width, computed once from the heart outline.
const float* HeartQuarterWidthFractions();

// Unit heart outline (x,y in [0,1], y down), shared by the drawing code and the fill-fraction computation.
const Point* HeartOutline(int32_t* count);

} // namespace Modern::Layout

#endif // __cplusplus
