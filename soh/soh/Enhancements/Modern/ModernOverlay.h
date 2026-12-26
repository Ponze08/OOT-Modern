#pragma once

#ifdef __cplusplus

#include <cstddef>

#include "ModernLayout.h"

struct ImDrawList;
struct ImVec2;

// Shared plumbing for OOT Modern ImGui overlays drawn on top of the game image.
namespace Modern::Overlay {

// Screen rectangle of the game framebuffer inside the "Main Game" window (mirrors Fast3dGui::DrawGame).
bool ComputeGameImage(Layout::Rect* outImage);

// Begins an input-less, undecorated window covering `image`, kept directly above the game and below
// every other ImGui window. Returns its draw list; always pair with End().
ImDrawList* Begin(const char* name, const Layout::Rect& image);
void End();

// Closed outline with rounded joins at its sharp corners (the cleft and the tip of a heart), which ImGui would
// stretch into spikes.
void StrokeOutline(ImDrawList* dl, const ImVec2* points, int count, unsigned int color, float thickness);

// Procedural heart (same outline as the Modern HUD) with its top-left corner at (x, y).
void DrawHeart(ImDrawList* dl, float x, float y, float size, unsigned int fillColor, unsigned int outlineColor,
               float outlineThickness);

// Faceted rupee centred on `center`, `height` tall (same shape as the Modern HUD counter).
void DrawRupee(ImDrawList* dl, ImVec2 center, float height, unsigned int fillColor, unsigned int facetColor,
               unsigned int outlineColor, float outlineThickness);

// Current/maximum health in hearts, e.g. "10/14" or 10 and three quarters as "10" + quarter glyph + "/14"
// (decimal fallback when the font at `textSize` lacks the glyph).
void FormatHealth(char* buf, size_t len, float textSize);

} // namespace Modern::Overlay

#endif // __cplusplus
