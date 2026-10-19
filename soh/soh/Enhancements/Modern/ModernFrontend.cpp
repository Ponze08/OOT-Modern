#include "ModernFrontend.h"

#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <libultraship/bridge/consolevariablebridge.h>

#include "ModernFileSelect.h"
#include "ModernDialogue.h"
#include "ModernFonts.h"
#include "ModernGlyphs.h"
#include "ModernInput.h"
#include "ModernPause.h"
#include "ModernPlaceName.h"
#include "ModernLayout.h"
#include "ModernOverlay.h"
#include "ModernSettings.h"
#include "ModernStrings.h"
#include "ModernTheme.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
#include "functions.h"
#include "macros.h"
#include "variables.h"
#include "soh/Enhancements/enhancementTypes.h"
#include "src/overlays/actors/ovl_En_Mag/z_en_mag.h"
extern PlayState* gPlayState;
}

namespace Modern {

namespace {

using Layout::Rect;

constexpr double kSplashHoldSeconds = 1.6;
constexpr double kSplashFadeSeconds = 0.7;
constexpr double kSplashFadeSecondsReduced = 0.25;

bool sFrontendOn = false;
// "PRESS START" would have been drawn by EnMag in the latest frame, with this alpha (0..1).
bool sPressStartVisible = false;
float sPressStartAlpha = 0.0f;
// The splash is shown once per launch, over the first title scene.
double sSplashStart = -1.0;
double sSplashFadeStart = -1.0;
bool sSplashDone = false;

// Same transition CustomLogoTitle_Main performs after the logos.
void SkipBootLogos(void* gameState) {
    TitleContext* titleContext = static_cast<TitleContext*>(gameState);
    gSaveContext.seqId = (u8)NA_BGM_DISABLED;
    gSaveContext.natureAmbienceId = 0xFF;
    gSaveContext.gameMode = GAMEMODE_TITLE_SCREEN;
    titleContext->state.running = false;
    SET_NEXT_GAMESTATE(&titleContext->state, Opening_Init, OpeningContext);
}

float TextWidth(float size, const char* text) {
    return FontForSize(size)->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
}

void DrawShadowedText(ImDrawList* dl, float size, ImVec2 pos, Theme::Rgb color, float alpha, const char* text) {
    ImFont* font = FontForSize(size);
    const float shadow = std::max(1.0f, size * 0.05f);
    dl->AddText(font, size, ImVec2(pos.x + shadow, pos.y + shadow), Theme::Color(Theme::kOutline, alpha * 0.8f), text);
    dl->AddText(font, size, pos, Theme::Color(color, alpha), text);
}

void DrawSplash(ImDrawList* dl, const Rect& image, double now, bool reducedMotion) {
    const double fade = reducedMotion ? kSplashFadeSecondsReduced : kSplashFadeSeconds;
    if (sSplashFadeStart < 0.0 && now - sSplashStart >= kSplashHoldSeconds) {
        sSplashFadeStart = now;
    }
    float alpha = 1.0f;
    if (sSplashFadeStart >= 0.0) {
        alpha = 1.0f - static_cast<float>((now - sSplashFadeStart) / fade);
        if (alpha <= 0.0f) {
            sSplashDone = true;
            return;
        }
    }

    dl->AddRectFilled(ImVec2(image.x, image.y), ImVec2(image.Right(), image.Bottom()),
                      Theme::Color(Theme::kBackground, alpha));

    const float lines = std::min(image.h, image.w * 0.75f);
    const float wordSize = lines * 0.12f;
    const float gap = wordSize * 0.35f;
    const char* first = "OOT";
    const char* second = "MODERN";
    const float firstW = TextWidth(wordSize, first);
    const float totalW = firstW + gap + TextWidth(wordSize, second);
    const float centerX = image.x + image.w * 0.5f;
    const float top = image.y + image.h * 0.40f - wordSize * 0.5f;
    DrawShadowedText(dl, wordSize, ImVec2(centerX - totalW * 0.5f, top), Theme::kAccent, alpha, first);
    DrawShadowedText(dl, wordSize, ImVec2(centerX - totalW * 0.5f + firstW + gap, top), Theme::kTextPrimary, alpha,
                     second);

    const float lineY = top + wordSize * 1.25f;
    const float lineHalf = totalW * 0.32f;
    dl->AddLine(ImVec2(centerX - lineHalf, lineY), ImVec2(centerX + lineHalf, lineY),
                Theme::Color(Theme::kAccent, alpha * 0.8f), std::max(1.0f, lines * 0.002f));

    const float subSize = lines * 0.032f;
    const char* subtitle = Tr(Str::TitleSplashSubtitle);
    DrawShadowedText(dl, subSize, ImVec2(centerX - TextWidth(subSize, subtitle) * 0.5f, lineY + subSize * 0.8f),
                     Theme::kTextSecondary, alpha, subtitle);
}

void DrawTitlePrompt(ImDrawList* dl, const Rect& image, double now, bool reducedMotion) {
    const float u = Layout::ComputeUnit(image, GetUiScale());
    float alpha = sPressStartAlpha;
    if (!reducedMotion) {
        alpha *= 0.82f + 0.18f * std::sin(static_cast<float>(now) * 3.0f);
    }

    const bool n64 = Glyphs::IsN64Style();
    // With the real button drawn next to it, the text no longer names the N64 buttons.
    const char* text = Tr(n64 ? Str::TitlePressStart : Str::TitlePressToStart);
    const float textSize = 38.0f * u;
    const float glyph = 44.0f * u;
    const float pad = 14.0f * u;
    const float textW = TextWidth(textSize, text);
    const float glyphW = n64 ? glyph : Glyphs::Width(Glyphs::Button::Start, glyph);
    const float width = pad + glyphW + pad * 0.8f + textW + pad * 1.4f;
    const float height = std::max(glyph, textSize) + pad;
    // Where the original "PRESS START" sits (y = 171 of 240).
    const float centerY = image.y + image.h * (171.0f + 8.0f) / 240.0f;
    const ImVec2 min(image.x + (image.w - width) * 0.5f, centerY - height * 0.5f);
    const ImVec2 max(min.x + width, min.y + height);

    dl->AddRectFilled(min, max, Theme::Color(Theme::kPanel, alpha * 0.8f), height * 0.5f);
    dl->AddRect(min, max, Theme::Color(Theme::kAccent, alpha * 0.8f), height * 0.5f, 0, std::max(1.0f, 1.5f * u));

    const ImVec2 glyphCenter(min.x + pad + glyph * 0.5f, min.y + height * 0.5f);
    if (n64) {
        dl->AddCircleFilled(glyphCenter, glyph * 0.5f, Theme::Color(Theme::Rgb{ 90, 90, 255 }, alpha), 32);
        const float letterSize = glyph * 0.7f;
        dl->AddText(FontForSize(letterSize), letterSize,
                    ImVec2(glyphCenter.x - TextWidth(letterSize, "A") * 0.5f, glyphCenter.y - letterSize * 0.55f),
                    Theme::Color(Theme::kTextPrimary, alpha), "A");
    } else {
        Glyphs::Draw(dl, min.x + pad, glyphCenter.y, glyph, Glyphs::Button::Start, alpha);
    }
    const ImVec2 textPos(min.x + pad + glyphW + pad * 0.8f, min.y + (height - textSize) * 0.5f);
    DrawShadowedText(dl, textSize, textPos, Theme::kTextPrimary, alpha, text);

    // Small credit line in the bottom-right corner, away from the original copyright.
    const char* footer = Tr(Str::TitleFooter);
    const float footerSize = 22.0f * u;
    const float margin = Layout::ComputeSafeMargin(image);
    const ImVec2 footerPos(image.Right() - margin - TextWidth(footerSize, footer),
                           image.Bottom() - margin - footerSize);
    DrawShadowedText(dl, footerSize, footerPos, Theme::kTextSecondary, sPressStartAlpha * 0.8f, footer);
}

void RegisterModernFrontend() {
    sFrontendOn = IsModernMode() && CVarGetInteger(CVAR_MODERN_FRONTEND_TITLE, 1) != 0;
    const int32_t boot = CVarGetInteger(CVAR_SETTING("BootSequence"), BOOTSEQUENCE_DEFAULT);
    sPressStartVisible = false;

    COND_HOOK(OnZTitleUpdate, sFrontendOn && (boot == BOOTSEQUENCE_DEFAULT || boot == BOOTSEQUENCE_AUTHENTIC),
              SkipBootLogos);
    COND_HOOK(OnPlayDrawBegin, sFrontendOn, []() { sPressStartVisible = false; });
    COND_VB_SHOULD(VB_RENDER_TITLE_PRESS_START, sFrontendOn, {
        EnMag* mag = va_arg(args, EnMag*);
        sPressStartVisible = true;
        sPressStartAlpha = std::clamp(mag->copyrightAlpha / 255.0f, 0.0f, 1.0f);
        *should = false;
    });
}

static RegisterShipInitFunc initFunc(RegisterModernFrontend,
                                     { CVAR_MODERN_MODE, CVAR_MODERN_FRONTEND_TITLE, CVAR_SETTING("BootSequence") });

} // namespace

void FrontendWindow::Draw() {
    // Clickable areas are registered again by whatever menu draws this frame.
    Input::BeginHits();
    Dialogue::DrawOverlay();
    if (Pause::IsActive()) {
        Rect image;
        if (Overlay::ComputeGameImage(&image)) {
            ImDrawList* dl = Overlay::Begin("OOT Modern Pause", image);
            Pause::Draw(dl, image);
            Overlay::End();
        }
        return;
    }
    if (FileSelect::IsActive()) {
        Rect image;
        if (Overlay::ComputeGameImage(&image)) {
            ImDrawList* dl = Overlay::Begin("OOT Modern File Select", image);
            FileSelect::Draw(dl, image);
            Overlay::End();
        }
        return;
    }
    if (PlaceName::IsVisible()) {
        Rect image;
        if (Overlay::ComputeGameImage(&image)) {
            ImDrawList* dl = Overlay::Begin("OOT Modern Place Name", image);
            PlaceName::Draw(dl, image);
            Overlay::End();
        }
    }
    if (!sFrontendOn || gPlayState == nullptr || gSaveContext.gameMode != GAMEMODE_TITLE_SCREEN) {
        return;
    }
    const bool showSplash = !sSplashDone;
    if (!showSplash && !sPressStartVisible) {
        return;
    }
    Rect image;
    if (!Overlay::ComputeGameImage(&image)) {
        return;
    }

    const double now = ImGui::GetTime();
    const bool reducedMotion = IsReducedMotion();
    if (showSplash && sSplashStart < 0.0) {
        sSplashStart = now;
    }
    // Any title-screen button press skips the rest of the splash.
    if (showSplash && sSplashFadeStart < 0.0 && gPlayState->state.input[0].press.button != 0) {
        sSplashFadeStart = now;
    }

    ImDrawList* dl = Overlay::Begin("OOT Modern Title", image);
    if (sPressStartVisible) {
        DrawTitlePrompt(dl, image, now, reducedMotion);
    }
    if (showSplash) {
        DrawSplash(dl, image, now, reducedMotion);
    }
    Overlay::End();
}

} // namespace Modern
