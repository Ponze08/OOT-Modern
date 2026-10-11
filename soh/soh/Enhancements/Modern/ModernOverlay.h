#pragma once

#ifdef __cplusplus

#include "ModernLayout.h"

struct ImDrawList;

// Shared plumbing for OOT Modern ImGui overlays drawn on top of the game image.
namespace Modern::Overlay {

// Screen rectangle of the game framebuffer inside the "Main Game" window (mirrors Fast3dGui::DrawGame).
bool ComputeGameImage(Layout::Rect* outImage);

// Begins an input-less, undecorated window covering `image`, kept directly above the game and below
// every other ImGui window. Returns its draw list; always pair with End().
ImDrawList* Begin(const char* name, const Layout::Rect& image);
void End();

// Procedural heart (same outline as the Modern HUD) with its top-left corner at (x, y).
void DrawHeart(ImDrawList* dl, float x, float y, float size, unsigned int fillColor, unsigned int outlineColor,
               float outlineThickness);

} // namespace Modern::Overlay

#endif // __cplusplus
