#pragma once

#ifdef __cplusplus

#include <algorithm>
#include <cstdint>
#include <imgui.h>

// Design tokens from docs/DESIGN_SYSTEM.md. Sizes are in layout units (see ModernLayout::ComputeUnit).
namespace Modern::Theme {

struct Rgb {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

constexpr Rgb kBackground = { 0x10, 0x18, 0x20 };
constexpr Rgb kPanel = { 0x18, 0x23, 0x2B };
constexpr Rgb kTextPrimary = { 0xF1, 0xEB, 0xDD };
constexpr Rgb kTextSecondary = { 0xB8, 0xC2, 0xC5 };
constexpr Rgb kAccent = { 0xD4, 0xB4, 0x6A };
constexpr Rgb kHealth = { 0xDE, 0x63, 0x63 };
constexpr Rgb kMagic = { 0x58, 0xAE, 0x86 };
// Not in the token table: states the original HUD also distinguishes.
constexpr Rgb kMagicPreview = { 0xF0, 0xD8, 0x50 }; // magic about to be consumed (original: yellow)
constexpr Rgb kMagicInfinite = { 0x5A, 0x8C, 0xE6 }; // randomizer infinite magic (original: blue)
constexpr Rgb kWalletFull = { 0x9C, 0xE0, 0x6A };    // full wallet (original: green digits)
constexpr Rgb kTimeLow = { 0xFF, 0x6E, 0x50 };       // last seconds of a clock (original: red digits)
constexpr Rgb kOutline = { 0x05, 0x08, 0x0B };

constexpr float kSpaceXs = 4.0f;
constexpr float kSpaceSm = 8.0f;
constexpr float kSpaceMd = 12.0f;
constexpr float kSpaceLg = 16.0f;
constexpr float kSpaceXl = 24.0f;

// At 100% scale hearts and the magic meter roughly match the original HUD footprint (16 px hearts
// at 0.7 scale and a 48/96 px meter in 240-line space).
constexpr float kHeartSize = 44.0f;
constexpr float kHeartGap = 5.0f;
constexpr float kMagicHeight = 16.0f;
constexpr float kMagicWidthPerUnit = 5.0f; // per point of magic capacity (48 -> 240 units)
constexpr float kTextSize = 34.0f;
constexpr float kSmallTextSize = 26.0f;
constexpr float kPanelRounding = 12.0f;
constexpr float kPanelPadding = 12.0f;
constexpr float kButtonGlyph = 38.0f;

inline ImU32 Color(Rgb c, float alpha) {
    const int a = static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    return IM_COL32(c.r, c.g, c.b, a);
}

inline Rgb Mix(Rgb a, Rgb b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return { static_cast<uint8_t>(a.r + (b.r - a.r) * t), static_cast<uint8_t>(a.g + (b.g - a.g) * t),
             static_cast<uint8_t>(a.b + (b.b - a.b) * t) };
}

} // namespace Modern::Theme

#endif // __cplusplus
