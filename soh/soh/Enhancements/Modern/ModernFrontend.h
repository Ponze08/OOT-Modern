#pragma once

#ifdef __cplusplus

#include <ship/window/gui/GuiWindow.h>

namespace Modern {

// Modern start flow: skips the boot logos (only with the Default/Authentic boot sequence), shows the
// OOT Modern splash over the fade-in of the real title scene and replaces the "PRESS START" text with a
// modern prompt. Title scene, logo, copyright and the title screen's own input handling stay original.
// The window never takes input.
class FrontendWindow final : public Ship::GuiWindow {
  public:
    using GuiWindow::GuiWindow;

    void InitElement() override{};
    void DrawElement() override{};
    void Draw() override;
    void UpdateElement() override{};
};

} // namespace Modern

#endif // __cplusplus
