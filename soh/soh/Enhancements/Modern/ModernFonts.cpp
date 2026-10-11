#include "ModernFonts.h"

#include <imgui.h>

#include "soh/OTRGlobals.h"

namespace Modern {

namespace {
ImFont* sDisplayFont = nullptr;
}

void SetDisplayFont(ImFont* font) {
    sDisplayFont = font;
}

ImFont* FontForSize(float pixelSize) {
    ImFont* small = (OTRGlobals::Instance != nullptr && OTRGlobals::Instance->fontStandardLargest != nullptr)
                        ? OTRGlobals::Instance->fontStandardLargest
                        : ImGui::GetFont();
    // Downscaling a big face looks better than upscaling a small one; switch once text exceeds the 24 px face.
    if (sDisplayFont != nullptr && pixelSize > 26.0f) {
        return sDisplayFont;
    }
    return small;
}

} // namespace Modern
