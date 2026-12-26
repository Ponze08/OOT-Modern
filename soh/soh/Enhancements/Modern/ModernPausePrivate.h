#pragma once

#ifdef __cplusplus

#include <cstdint>
#include <memory>
#include <imgui.h>

#include "ModernLayout.h"
#include "ModernTheme.h"

extern "C" {
#include "z64.h"
}

namespace Fast {
class Fast3dGui;
}

// Pieces shared by the pages of the Modern pause menu (ModernPause.cpp, ModernPauseMap.cpp).
namespace Modern::Pause::detail {

constexpr Theme::Rgb kCButtonColor = { 255, 200, 0 };
constexpr Theme::Rgb kAButtonColor = { 90, 90, 255 };
constexpr Theme::Rgb kBButtonColor = { 0, 160, 70 };

struct PauseLayout {
    Layout::Rect image;
    Layout::Rect frame;
    float u = 1.0f;
    float m = 0.0f;
    float alpha = 1.0f;
    double now = 0.0;
    bool reducedMotion = false;
    float contentTop = 0.0f;
    float contentBottom = 0.0f;
};

std::shared_ptr<Fast::Fast3dGui> Gui();

float TextWidth(float size, const char* text);
// Text with a soft drop shadow.
void Text(ImDrawList* dl, float size, ImVec2 pos, Theme::Rgb color, float alpha, const char* text);
// Rounded slot; `focused` adds the pulsing accent outline (steady with reduced motion).
void Tile(ImDrawList* dl, ImVec2 min, ImVec2 max, float u, float alpha, bool focused, double now, bool reducedMotion);
// Original icon of an item, rebuilt at 4x, or the one of a texture pack while the game uses it; null when there is
// none. Also used by the item buttons of the HUD.
ImTextureID ItemIconTexture(int32_t itemId);
// The carrot of the horse, rebuilt at 4x (HUD).
ImTextureID CarrotTexture();
// Item icon, optionally greyed out.
void Icon(ImDrawList* dl, int32_t itemId, ImVec2 center, float size, bool greyed, float alpha);
// Button disc with a letter, e.g. "A".
void Glyph(ImDrawList* dl, ImVec2 center, float diameter, const char* label, Theme::Rgb color, float alpha);
// Rounded panel used for detail areas.
void Panel(ImDrawList* dl, const PauseLayout& L, ImVec2 min, ImVec2 max);

// Map page: world map outside dungeons, dungeon map inside them (z_kaleido_map_PAL.c).
void DrawMapPage(ImDrawList* dl, const PauseLayout& L, const PauseContext* pauseCtx);

} // namespace Modern::Pause::detail

#endif // __cplusplus
