#include "ModernPlaceName.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <fast/resource/type/Texture.h>
#include <imgui.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>

#include "ModernSettings.h"
#include "ModernTheme.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
extern PlayState* gPlayState;
}

namespace Modern::PlaceName {

namespace {

bool sOn = false;

void RegisterModernPlaceName() {
    sOn = IsModernMode() && CVarGetInteger(CVAR_MODERN_FRONTEND_PLACE_NAMES, 1) != 0;
}

static RegisterShipInitFunc initFunc(RegisterModernPlaceName,
                                     { CVAR_MODERN_MODE, CVAR_MODERN_FRONTEND_PLACE_NAMES });

const TitleCardContext* Card() {
    if (!sOn || gPlayState == nullptr) {
        return nullptr;
    }
    const TitleCardContext* card = &gPlayState->actorCtx.titleCtx;
    // Place names only: boss cards have their own two-part layout. Moved/hidden cards (cosmetics) are left alone.
    if (card->alpha <= 0 || card->isBossCard || card->texture == nullptr ||
        CVarGetInteger(CVAR_COSMETIC("HUD.TitleCard.Map.PosType"), 0) != 0) {
        return nullptr;
    }
    return card;
}

// Horizontal span of the visible letters in the card texture, as fractions of its width (the IA8 textures have
// transparent margins). Cached per texture.
struct Extent {
    float left = 0.0f;
    float right = 1.0f;
};

Extent MeasureText(const void* texture) {
    static const void* sTexture = nullptr;
    static Extent sExtent;
    if (texture == sTexture) {
        return sExtent;
    }
    sTexture = texture;
    sExtent = Extent();
    auto tex = std::dynamic_pointer_cast<Fast::Texture>(
        Ship::Context::GetRawInstance()->GetResourceManager()->LoadResource(static_cast<const char*>(texture)));
    if (tex == nullptr || tex->ImageData == nullptr || tex->Width == 0) {
        return sExtent;
    }
    const bool raw = (tex->Flags & TEX_FLAG_LOAD_AS_RAW) != 0 || tex->Type == Fast::TextureType::RGBA32bpp;
    if (!raw && tex->Type != Fast::TextureType::GrayscaleAlpha8bpp) {
        return sExtent;
    }
    int first = -1;
    int last = -1;
    for (int x = 0; x < tex->Width; x++) {
        for (int y = 0; y < tex->Height; y++) {
            const size_t i = static_cast<size_t>(y) * tex->Width + x;
            const int alpha = raw ? tex->ImageData[i * 4 + 3] : (tex->ImageData[i] & 0xF) * 17;
            if (alpha > 96) {
                if (first < 0) {
                    first = x;
                }
                last = x;
                break;
            }
        }
    }
    if (first >= 0) {
        sExtent.left = static_cast<float>(first) / tex->Width;
        sExtent.right = static_cast<float>(last + 1) / tex->Width;
    }
    return sExtent;
}

// Line from `inner` towards `outer` (x), fading out at the outer end.
void FadingLine(ImDrawList* dl, float inner, float outer, float y, float thickness, Theme::Rgb color, float alpha) {
    const ImU32 solid = Theme::Color(color, alpha);
    const ImU32 clear = Theme::Color(color, 0.0f);
    if (outer < inner) {
        dl->AddRectFilledMultiColor(ImVec2(outer, y - thickness * 0.5f), ImVec2(inner, y + thickness * 0.5f), clear,
                                    solid, solid, clear);
    } else {
        dl->AddRectFilledMultiColor(ImVec2(inner, y - thickness * 0.5f), ImVec2(outer, y + thickness * 0.5f), solid,
                                    clear, clear, solid);
    }
}

void Diamond(ImDrawList* dl, ImVec2 c, float r, Theme::Rgb color, float alpha) {
    dl->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y),
                      Theme::Color(Theme::kOutline, alpha * 0.6f));
    const float i = r * 0.62f;
    dl->AddQuadFilled(ImVec2(c.x, c.y - i), ImVec2(c.x + i, c.y), ImVec2(c.x, c.y + i), ImVec2(c.x - i, c.y),
                      Theme::Color(color, alpha));
}

} // namespace

bool IsVisible() {
    return Card() != nullptr;
}

void Draw(ImDrawList* dl, const Layout::Rect& image) {
    const TitleCardContext* card = Card();
    if (card == nullptr) {
        return;
    }
    const float alpha = std::clamp(card->alpha / 255.0f, 0.0f, 1.0f);
    // Same placement as TitleCard_Draw: texture centred on (x, y) in 320x240 space.
    const Layout::Point left = Layout::N64ToScreen(image, card->x - card->width * 0.5f, card->y);
    const Layout::Point right = Layout::N64ToScreen(image, card->x + card->width * 0.5f, card->y);
    const Extent text = MeasureText(card->texture);
    const float textLeft = left.x + (right.x - left.x) * text.left;
    const float textRight = left.x + (right.x - left.x) * text.right;
    const float unit = image.h / 240.0f;
    const float y = left.y;

    // Side lines grow outwards as the card fades in (full length with reduced motion).
    const float grow = IsReducedMotion() ? 1.0f : 0.4f + 0.6f * alpha;
    const float gap = 7.0f * unit;
    const float length = 34.0f * unit * grow;
    const float thickness = std::max(1.5f, 1.2f * unit);
    // Dark under-stroke first, like the outline of the original letters, so the line reads on any background.
    for (int pass = 0; pass < 2; pass++) {
        const Theme::Rgb color = pass == 0 ? Theme::kOutline : Theme::kAccent;
        const float t = pass == 0 ? thickness * 2.4f : thickness;
        const float a = pass == 0 ? alpha * 0.5f : alpha;
        FadingLine(dl, textLeft - gap, textLeft - gap - length, y, t, color, a);
        FadingLine(dl, textRight + gap, textRight + gap + length, y, t, color, a);
    }
    Diamond(dl, ImVec2(textLeft - gap, y), 2.6f * unit, Theme::kAccent, alpha);
    Diamond(dl, ImVec2(textRight + gap, y), 2.6f * unit, Theme::kAccent, alpha);
}

} // namespace Modern::PlaceName
