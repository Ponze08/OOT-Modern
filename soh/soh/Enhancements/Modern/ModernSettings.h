#pragma once

#ifdef __cplusplus

#include <array>
#include <cstdint>

#include "soh/cvar_prefixes.h"

// OOT Modern settings live in the existing "gSettings" CVar category under a "Modern." sub-key,
// so they persist through the regular console-variable save path (shipofharkinian.json).
#define CVAR_MODERN(var) CVAR_SETTING("Modern." var)

#define CVAR_MODERN_MODE CVAR_MODERN("Mode")
#define CVAR_MODERN_UI_SCALE CVAR_MODERN("UIScale")
#define CVAR_MODERN_REDUCED_MOTION CVAR_MODERN("ReducedMotion")
#define CVAR_MODERN_LANGUAGE CVAR_MODERN("Language")
#define CVAR_MODERN_HUD_HEARTS CVAR_MODERN("Hud.Hearts")
#define CVAR_MODERN_HUD_MAGIC CVAR_MODERN("Hud.Magic")
#define CVAR_MODERN_HUD_COUNTERS CVAR_MODERN("Hud.Counters")
#define CVAR_MODERN_HUD_ACTION_PROMPTS CVAR_MODERN("Hud.ActionPrompts")
#define CVAR_MODERN_HUD_SHOW_VALUES CVAR_MODERN("Hud.ShowValues")
#define CVAR_MODERN_HUD_PANEL_OPACITY CVAR_MODERN("Hud.PanelOpacity")
#define CVAR_MODERN_HUD_ULTRAWIDE_FULL CVAR_MODERN("Hud.UltrawideFull")
#define CVAR_MODERN_FRONTEND_TITLE CVAR_MODERN("Frontend.Title")
#define CVAR_MODERN_FRONTEND_FILESELECT CVAR_MODERN("Frontend.FileSelect")
#define CVAR_MODERN_FRONTEND_PAUSE CVAR_MODERN("Frontend.Pause")
#define CVAR_MODERN_FRONTEND_DIALOGUE CVAR_MODERN("Frontend.Dialogue")
#define CVAR_MODERN_FRONTEND_PLACE_NAMES CVAR_MODERN("Frontend.PlaceNames")
#define CVAR_MODERN_FX_LEVEL CVAR_MODERN("Fx.Level")
#define CVAR_MODERN_RENDER_LIGHTING CVAR_MODERN("Render.Lighting")
#define CVAR_MODERN_RENDER_SHADOWS CVAR_MODERN("Render.Shadows")
#define CVAR_MODERN_RENDER_AO CVAR_MODERN("Render.AO")
#define CVAR_MODERN_RENDER_RELIEF CVAR_MODERN("Render.Relief")
#define CVAR_MODERN_RENDER_TEXTURES CVAR_MODERN("Render.Textures")
// Pictures redrawn on the player's computer (scripts/hd): used with the sharp textures when the file is there
#define CVAR_MODERN_RENDER_HD CVAR_MODERN("Render.HdPictures")
// Development only (not in the menu): writes the pictures without a redrawn version to hd-missing.bin
#define CVAR_MODERN_RENDER_COLLECT CVAR_MODERN("Render.CollectPictures")
// Smooth outlines of characters and objects
#define CVAR_MODERN_RENDER_ROUNDING CVAR_MODERN("Render.Rounding")
#define CVAR_MODERN_RENDER_GRASS CVAR_MODERN("Render.Grass")
#define CVAR_MODERN_RENDER_SKY CVAR_MODERN("Render.Sky")
#define CVAR_MODERN_RENDER_FOLIAGE CVAR_MODERN("Render.Foliage")
#define CVAR_MODERN_RENDER_REFLECTIONS CVAR_MODERN("Render.Reflections")
#define CVAR_MODERN_RENDER_ATMOSPHERE CVAR_MODERN("Render.Atmosphere")
// QA only (not in the menu): 1 tints the surfaces the renderer treats as leaves
#define CVAR_MODERN_RENDER_DEBUG CVAR_MODERN("Render.Debug")
// Controls (ModernInput.h). Scheme is the menu choice, Applied what the mappings currently hold.
#define CVAR_MODERN_INPUT_SCHEME CVAR_MODERN("Input.Scheme")
#define CVAR_MODERN_INPUT_APPLIED CVAR_MODERN("Input.Applied")
#define CVAR_MODERN_INPUT_PROMPTS CVAR_MODERN("Input.Prompts")
#define CVAR_MODERN_INPUT_SENSITIVITY CVAR_MODERN("Input.Sensitivity")
#define CVAR_MODERN_INPUT_INVERT_Y CVAR_MODERN("Input.InvertY")
#define CVAR_MODERN_INPUT_POINTER CVAR_MODERN("Input.MousePointer")
#define CVAR_MODERN_INPUT_GYRO CVAR_MODERN("Input.Gyro")

namespace Modern {

enum class UiMode : int32_t {
    Classic = 0, // the Nintendo 64 interface, with its pictures redrawn in high resolution when available (default)
    Modern = 1,  // the overlay interface
};

enum class LanguageSetting : int32_t {
    Auto = 0,
    English = 1,
    Italian = 2,
};

constexpr float kUiScaleMin = 0.75f;
constexpr float kUiScaleMax = 2.0f;
constexpr float kUiScaleDefault = 1.0f;
constexpr float kPanelOpacityDefault = 0.6f;

// Every CVar owned by OOT Modern, used by "restore defaults" and ShipInit update paths (the input backups are
// consumed by Input::ApplyScheme(Classic) first).
constexpr std::array<const char*, 37> kAllCVars = {
    CVAR_MODERN_MODE,          CVAR_MODERN_UI_SCALE,          CVAR_MODERN_REDUCED_MOTION,
    CVAR_MODERN_LANGUAGE,      CVAR_MODERN_HUD_HEARTS,        CVAR_MODERN_HUD_MAGIC,
    CVAR_MODERN_HUD_COUNTERS,  CVAR_MODERN_HUD_ACTION_PROMPTS, CVAR_MODERN_HUD_SHOW_VALUES,
    CVAR_MODERN_HUD_PANEL_OPACITY, CVAR_MODERN_HUD_ULTRAWIDE_FULL, CVAR_MODERN_FRONTEND_TITLE,
    CVAR_MODERN_FRONTEND_FILESELECT, CVAR_MODERN_FRONTEND_PAUSE, CVAR_MODERN_FRONTEND_DIALOGUE,
    CVAR_MODERN_FRONTEND_PLACE_NAMES, CVAR_MODERN_FX_LEVEL, CVAR_MODERN_RENDER_LIGHTING,
    CVAR_MODERN_RENDER_SHADOWS, CVAR_MODERN_RENDER_AO, CVAR_MODERN_RENDER_RELIEF, CVAR_MODERN_RENDER_TEXTURES,
    CVAR_MODERN_RENDER_GRASS,  CVAR_MODERN_RENDER_SKY, CVAR_MODERN_RENDER_FOLIAGE, CVAR_MODERN_RENDER_DEBUG,
    CVAR_MODERN_RENDER_REFLECTIONS, CVAR_MODERN_INPUT_SCHEME, CVAR_MODERN_INPUT_PROMPTS,
    CVAR_MODERN_INPUT_SENSITIVITY, CVAR_MODERN_INPUT_INVERT_Y, CVAR_MODERN_INPUT_POINTER, CVAR_MODERN_INPUT_GYRO,
    CVAR_MODERN_RENDER_ATMOSPHERE, CVAR_MODERN_RENDER_HD, CVAR_MODERN_RENDER_COLLECT,
    CVAR_MODERN_RENDER_ROUNDING,
};

UiMode GetUiMode();
bool IsModernMode();
float GetUiScale();
bool IsReducedMotion();
LanguageSetting GetLanguageSetting();
float GetPanelOpacity();

// Clears every OOT Modern CVar (back to the defaults), gives the player's own controls and graphics options back,
// saves, and re-runs dependent registrations.
void RestoreDefaults();

} // namespace Modern

#endif // __cplusplus
