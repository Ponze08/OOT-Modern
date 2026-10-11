#include "ModernOverlay.h"

#include <algorithm>
#include <cstdint>
#include <imgui.h>
#include <imgui_internal.h>
#include <libultraship/bridge/consolevariablebridge.h>

extern "C" {
// Declared for C only in OTRGlobals.h.
uint32_t OTRGetGameRenderWidth();
uint32_t OTRGetGameRenderHeight();
}

namespace Modern::Overlay {

namespace {

using Layout::Rect;

int32_t ComputeIntegerScaleFactor(const Rect& window, uint32_t renderW, uint32_t renderH) {
    // Mirrors Fast3dGui::GetIntegerScaleFactor (private in libultraship).
    if (renderW == 0 || renderH == 0 || window.w <= 0.0f) {
        return 1;
    }
    const bool windowWiderThanRender = (window.h / window.w) < (static_cast<float>(renderH) / renderW);
    int32_t factor;
    if (!CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".IntegerScale.FitAutomatically", 0)) {
        factor = CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".IntegerScale.Factor", 1);
        if (CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".IntegerScale.NeverExceedBounds", 1)) {
            const int32_t limit = windowWiderThanRender
                                      ? static_cast<int32_t>(window.h) / static_cast<int32_t>(renderH)
                                      : static_cast<int32_t>(window.w) / static_cast<int32_t>(renderW);
            factor = std::min(factor, limit);
        }
    } else {
        factor = windowWiderThanRender ? static_cast<int32_t>(window.h) / static_cast<int32_t>(renderH)
                                       : static_cast<int32_t>(window.w) / static_cast<int32_t>(renderW);
        factor += CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".IntegerScale.ExceedBoundsBy", 0);
    }
    return std::max(factor, 1);
}

// Overlays belong to the game image: keep them directly above the dock host that contains "Main Game"
// and below every other ImGui window (port menu, trackers, popups), whatever their creation order.
void KeepBehindOtherWindows(ImGuiWindow* self) {
    ImGuiWindow* deck = ImGui::FindWindowByName("Main - Deck");
    if (deck == nullptr) {
        return;
    }
    ImVector<ImGuiWindow*>& windows = ImGui::GetCurrentContext()->Windows;
    const int deckIndex = windows.index_from_ptr(windows.find(deck));
    // Child and docked windows render with their root (docked "Main Game" belongs to the deck), so only
    // the first root window above the deck matters.
    for (int i = deckIndex + 1; i < windows.Size; i++) {
        ImGuiWindow* candidate = windows[i];
        if (candidate->RootWindow != candidate) {
            continue;
        }
        if (candidate != self) {
            ImGui::BringWindowToDisplayBehind(self, candidate);
        }
        return;
    }
}

} // namespace

bool ComputeGameImage(Rect* outImage) {
    ImGuiWindow* gameWindow = ImGui::FindWindowByName("Main Game");
    if (gameWindow == nullptr || !gameWindow->WasActive) {
        return false;
    }
    const Rect window = { gameWindow->Pos.x, gameWindow->Pos.y, gameWindow->Size.x, gameWindow->Size.y };
    Layout::GameImageParams params;
    params.lowResMode = CVarGetInteger(CVAR_LOW_RES_MODE, 0);
    params.advancedResolution = CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".Enabled", 0) != 0;
    params.pixelPerfect = CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".PixelPerfectMode", 0) != 0;
    params.ignoreAspectCorrection = CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".IgnoreAspectCorrection", 0) != 0;
    if (params.advancedResolution) {
        params.renderWidth = OTRGetGameRenderWidth();
        params.renderHeight = OTRGetGameRenderHeight();
        if (params.pixelPerfect) {
            params.integerScaleFactor = ComputeIntegerScaleFactor(window, params.renderWidth, params.renderHeight);
        }
    }
    *outImage = Layout::ComputeGameImageRect(window, params);
    return !outImage->IsEmpty();
}

ImDrawList* Begin(const char* name, const Rect& image) {
    ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
    ImGui::SetNextWindowPos(ImVec2(image.x, image.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(image.w, image.h), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin(name, nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar(2);
    KeepBehindOtherWindows(ImGui::GetCurrentWindow());
    return ImGui::GetWindowDrawList();
}

void End() {
    ImGui::End();
}

void DrawHeart(ImDrawList* dl, float x, float y, float size, unsigned int fillColor, unsigned int outlineColor,
               float outlineThickness) {
    int32_t count = 0;
    const Layout::Point* outline = Layout::HeartOutline(&count);
    ImVector<ImVec2> path;
    path.resize(count);
    for (int32_t i = 0; i < count; i++) {
        path[i] = ImVec2(x + outline[i].x * size, y + outline[i].y * size);
    }
    dl->AddConcavePolyFilled(path.Data, path.Size, fillColor);
    dl->AddPolyline(path.Data, path.Size, outlineColor, ImDrawFlags_Closed, outlineThickness);
}

} // namespace Modern::Overlay
