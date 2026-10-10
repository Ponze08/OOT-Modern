#pragma once

#ifdef __cplusplus

#include <ship/window/gui/GuiWindow.h>

namespace Modern {

// Draws the Modern HUD on top of the game image. It only draws elements the original HUD would have drawn in the
// latest game frame: Interface_Draw reports them through VB_RENDER_* vanilla-behavior hooks, which also suppress the
// matching original element, so pause/cutscene/death/shop/ocarina visibility rules are inherited unchanged.
// The window never takes input (ImGuiWindowFlags_NoInputs).
class HudWindow final : public Ship::GuiWindow {
  public:
    using GuiWindow::GuiWindow;

    void InitElement() override{};
    void DrawElement() override{};
    void Draw() override;
    void UpdateElement() override{};
};

// True while the Modern HUD replaces at least one original element.
bool IsHudActive();

} // namespace Modern

#endif // __cplusplus
