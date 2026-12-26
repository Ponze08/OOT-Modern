#pragma once

#include <stdbool.h>
#include <stdint.h>

// Called by Interface_Draw (z_parameter.c) where it is about to draw parts that have no VB_* hook. True when the
// Modern HUD draws them instead.
#ifdef __cplusplus
extern "C" {
#endif

// Clock of a timed event (TIMER_ID_MAIN or TIMER_ID_SUB).
bool ModernHud_Timer(int32_t timerId);
// Score of the horseback archery.
bool ModernHud_ArcheryScore(void);
// Margin of the minimap (Minimap_Draw in z_map_exp.c), in units of the original HUD: with the HUD kept in the central
// 16:9 area of a wider picture the minimap follows it.
int16_t ModernHud_MinimapMargin(void);

#ifdef __cplusplus
}
#endif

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
