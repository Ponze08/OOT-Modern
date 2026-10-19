#include "ModernGraphics.h"

#include <algorithm>
#include <array>
#include <string>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>

#include "soh/ShipInit.hpp"

namespace Modern {

namespace {

struct ManagedSetting {
    const char* cvar;
    bool isFloat;
    float defaultValue; // Ship of Harkinian default
    float modernValue;
    float maximumValue;
};

// Every value here is a visual option already exposed in Settings > Graphics, Enhancements > Graphics or the
// OOT Modern page (visual effects level and modern renderer).
const std::array<ManagedSetting, 20> kSettings = { {
    { CVAR_SETTING("InterpolationFPS"), false, 20.0f, 60.0f, 60.0f },
    { CVAR_SETTING("MatchRefreshRate"), false, 0.0f, 0.0f, 1.0f },
    { CVAR_MSAA_VALUE, false, 1.0f, 4.0f, 4.0f },
    { CVAR_INTERNAL_RESOLUTION, true, 1.0f, 1.0f, 1.5f },
    { CVAR_ENHANCEMENT("DisableLOD"), false, 0.0f, 1.0f, 1.0f },
    { CVAR_ENHANCEMENT("WidescreenActorCulling"), false, 0.0f, 1.0f, 1.0f },
    { CVAR_ENHANCEMENT("DisableKokiriDrawDistance"), false, 0.0f, 1.0f, 1.0f },
    { CVAR_ENHANCEMENT("NewDrops"), false, 0.0f, 1.0f, 1.0f },
    { CVAR_ENHANCEMENT("PauseMenuAnimatedLink"), false, 0.0f, 1.0f, 1.0f },
    { CVAR_MODERN_FX_LEVEL, false, 0.0f, 1.0f, 2.0f },
    { CVAR_MODERN_RENDER_LIGHTING, false, 0.0f, 1.0f, 1.0f },
    { CVAR_MODERN_RENDER_SHADOWS, false, 0.0f, 1.0f, 2.0f },
    { CVAR_MODERN_RENDER_AO, false, 0.0f, 1.0f, 1.0f },
    { CVAR_MODERN_RENDER_RELIEF, false, 0.0f, 1.0f, 1.0f },
    { CVAR_MODERN_RENDER_TEXTURES, false, 0.0f, 1.0f, 1.0f },
    { CVAR_MODERN_RENDER_GRASS, false, 0.0f, 1.0f, 2.0f },
    { CVAR_MODERN_RENDER_SKY, false, 0.0f, 1.0f, 1.0f },
    { CVAR_MODERN_RENDER_FOLIAGE, false, 0.0f, 1.0f, 1.0f },
    { CVAR_MODERN_RENDER_REFLECTIONS, false, 0.0f, 1.0f, 1.0f },
    { CVAR_MODERN_RENDER_ATMOSPHERE, false, 0.0f, 1.0f, 1.0f },
} };

std::string BackupName(const char* cvar) {
    std::string name = CVAR_MODERN("GfxBackup.");
    for (const char* c = cvar; *c != '\0'; c++) {
        name += (*c == '.') ? '_' : *c;
    }
    return name;
}

float Read(const ManagedSetting& s) {
    return s.isFloat ? CVarGetFloat(s.cvar, s.defaultValue)
                     : static_cast<float>(CVarGetInteger(s.cvar, static_cast<int32_t>(s.defaultValue)));
}

void Write(const ManagedSetting& s, float value) {
    if (s.isFloat) {
        CVarSetFloat(s.cvar, value);
    } else {
        CVarSetInteger(s.cvar, static_cast<int32_t>(value));
    }
}

// Same side effects as the widgets in SohMenuSettings.cpp, plus ShipInit for hook-based enhancements.
void Refresh() {
    auto window = Ship::Context::GetRawInstance()->GetWindow();
    window->SetMsaaLevel(CVarGetInteger(CVAR_MSAA_VALUE, 1));
    window->SetResolutionMultiplier(CVarGetFloat(CVAR_INTERNAL_RESOLUTION, 1.0f));
    for (const ManagedSetting& s : kSettings) {
        ShipInit::Init(s.cvar);
    }
    window->GetGui()->SaveConsoleVariablesNextFrame();
}

} // namespace

void ApplyGraphicsProfile(GraphicsProfile profile) {
    // CVarExists is declared by the bridge but not implemented in this libultraship revision.
    const bool hasBackup = CVarGet(BackupName(kSettings[0].cvar).c_str()) != nullptr;

    if (profile == GraphicsProfile::Original) {
        // Without a backup nothing was changed by a profile: leave the player's settings alone.
        if (hasBackup) {
            for (const ManagedSetting& s : kSettings) {
                const std::string backup = BackupName(s.cvar);
                Write(s, CVarGetFloat(backup.c_str(), s.defaultValue));
                CVarClear(backup.c_str());
            }
        }
    } else {
        if (!hasBackup) {
            for (const ManagedSetting& s : kSettings) {
                CVarSetFloat(BackupName(s.cvar).c_str(), Read(s));
            }
        }
        for (const ManagedSetting& s : kSettings) {
            Write(s, profile == GraphicsProfile::Maximum ? s.maximumValue : s.modernValue);
        }
    }

    CVarSetInteger(CVAR_MODERN_GRAPHICS_PROFILE, static_cast<int32_t>(profile));
    Refresh();
}

} // namespace Modern
