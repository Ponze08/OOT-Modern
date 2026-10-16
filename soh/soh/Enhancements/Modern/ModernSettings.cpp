#include "ModernSettings.h"

#include <algorithm>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>

#include "ModernGraphics.h"
#include "ModernInput.h"
#include "soh/ShipInit.hpp"

namespace Modern {

UiMode GetUiMode() {
    return CVarGetInteger(CVAR_MODERN_MODE, static_cast<int32_t>(UiMode::Classic)) ==
                   static_cast<int32_t>(UiMode::Modern)
               ? UiMode::Modern
               : UiMode::Classic;
}

bool IsModernMode() {
    return GetUiMode() == UiMode::Modern;
}

float GetUiScale() {
    return std::clamp(CVarGetFloat(CVAR_MODERN_UI_SCALE, kUiScaleDefault), kUiScaleMin, kUiScaleMax);
}

bool IsReducedMotion() {
    return CVarGetInteger(CVAR_MODERN_REDUCED_MOTION, 0) != 0;
}

LanguageSetting GetLanguageSetting() {
    switch (CVarGetInteger(CVAR_MODERN_LANGUAGE, static_cast<int32_t>(LanguageSetting::Auto))) {
        case static_cast<int32_t>(LanguageSetting::English):
            return LanguageSetting::English;
        case static_cast<int32_t>(LanguageSetting::Italian):
            return LanguageSetting::Italian;
        default:
            return LanguageSetting::Auto;
    }
}

float GetPanelOpacity() {
    return std::clamp(CVarGetFloat(CVAR_MODERN_HUD_PANEL_OPACITY, kPanelOpacityDefault), 0.0f, 1.0f);
}

void RestoreDefaults() {
    // Put back the player's own graphics values before forgetting the profile.
    ApplyGraphicsProfile(GraphicsProfile::Original);
    CVarClear(CVAR_MODERN_GRAPHICS_PROFILE);
    // Same for the controls: the player's own mappings and options come back.
    Input::ApplyScheme(Input::Scheme::Classic);
    for (const char* cvar : kAllCVars) {
        CVarClear(cvar);
    }
    Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
    for (const char* cvar : kAllCVars) {
        ShipInit::Init(cvar);
    }
}

} // namespace Modern
