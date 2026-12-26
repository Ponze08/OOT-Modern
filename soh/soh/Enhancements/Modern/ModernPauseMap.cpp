#include "ModernPausePrivate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <fast/Fast3dGui.h>
#include <fast/modern_upscale.h>
#include <fast/resource/type/Texture.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>

#include "ModernOverlay.h"
#include "ModernStrings.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ResourceManagerHelpers.h"
#include "soh/util.h"

extern "C" {
#include "functions.h"
#include "macros.h"
#include "variables.h"
#include "src/overlays/misc/ovl_kaleido_scope/z_kaleido_scope.h"
#include "textures/icon_item_field_static/icon_item_field_static.h"
#include "textures/parameter_static/parameter_static.h"
#include "textures/icon_item_dungeon_static/icon_item_dungeon_static.h"
extern PlayState* gPlayState;
extern PauseMapMarksData gPauseMapMarkDataTable[];
extern PauseMapMarksData gPauseMapMarkDataTableMasterQuest[];
}

namespace Modern::Pause::detail {

namespace {

// --- Original textures converted for ImGui ----------------------------------------------------------------------

struct Rgba {
    uint8_t r, g, b, a;
};

Rgba FromRgba5551(uint8_t hi, uint8_t lo) {
    const uint16_t v = static_cast<uint16_t>((hi << 8) | lo);
    return { static_cast<uint8_t>(((v >> 11) & 0x1F) * 255 / 31), static_cast<uint8_t>(((v >> 6) & 0x1F) * 255 / 31),
             static_cast<uint8_t>(((v >> 1) & 0x1F) * 255 / 31), static_cast<uint8_t>((v & 1) ? 255 : 0) };
}

std::shared_ptr<Fast::Texture> LoadTexture(const char* path) {
    // Exact load: the map page needs the original indexed data, not a replacement pack.
    return std::dynamic_pointer_cast<Fast::Texture>(
        Ship::Context::GetRawInstance()->GetResourceManager()->LoadResource(path, true));
}

// Decodes the formats used by the map page. Palettes are 16/256 RGBA entries; I4 becomes white with alpha.
bool Decode(const Fast::Texture& tex, const Rgba* palette, std::vector<Rgba>* out) {
    const int count = tex.Width * tex.Height;
    const uint8_t* d = tex.ImageData;
    if (d == nullptr || count <= 0) {
        return false;
    }
    out->resize(count);
    auto nibble = [d](int i) { return (i % 2 == 0) ? (d[i / 2] >> 4) & 0xF : d[i / 2] & 0xF; };
    for (int i = 0; i < count; i++) {
        Rgba& px = (*out)[i];
        switch (tex.Type) {
            case Fast::TextureType::Palette8bpp:
                if (palette == nullptr) {
                    return false;
                }
                px = palette[d[i]];
                break;
            case Fast::TextureType::Palette4bpp:
                if (palette == nullptr) {
                    return false;
                }
                px = palette[nibble(i)];
                break;
            case Fast::TextureType::Grayscale4bpp: {
                const uint8_t v = static_cast<uint8_t>(nibble(i) * 17);
                px = { 255, 255, 255, v };
                break;
            }
            case Fast::TextureType::GrayscaleAlpha4bpp: {
                const int n = nibble(i);
                const uint8_t v = static_cast<uint8_t>((n >> 1) * 255 / 7);
                px = { v, v, v, static_cast<uint8_t>((n & 1) ? 255 : 0) };
                break;
            }
            case Fast::TextureType::GrayscaleAlpha8bpp: {
                const uint8_t v = static_cast<uint8_t>((d[i] >> 4) * 17);
                px = { v, v, v, static_cast<uint8_t>((d[i] & 0xF) * 17) };
                break;
            }
            case Fast::TextureType::RGBA16bpp:
                px = FromRgba5551(d[i * 2], d[i * 2 + 1]);
                break;
            case Fast::TextureType::RGBA32bpp:
                px = { d[i * 4], d[i * 4 + 1], d[i * 4 + 2], d[i * 4 + 3] };
                break;
            default:
                return false;
        }
    }
    return true;
}

// Some icons of 16 texels are cut out with all or nothing (Link's head on the floors of a dungeon): enlarged, every
// texel of the outline is a step. The outline of the 4x picture is drawn again from the share of covered texels
// around each point, which gives round corners and straight diagonals.
void SoftenOutline(const std::vector<Rgba>& pixels, int w, int h, uint8_t* rebuilt) {
    for (int y = 0; y < h * 4; y++) {
        for (int x = 0; x < w * 4; x++) {
            // In texels, the centre of the first one at 0
            const float cx = (x + 0.5f) / 4.0f - 0.5f;
            const float cy = (y + 0.5f) / 4.0f - 0.5f;
            const int nearX = static_cast<int>(std::lround(cx));
            const int nearY = static_cast<int>(std::lround(cy));
            float covered = 0.0f;
            float total = 0.0f;
            for (int ty = nearY - 2; ty <= nearY + 2; ty++) {
                for (int tx = nearX - 2; tx <= nearX + 2; tx++) {
                    const float dx = tx - cx;
                    const float dy = ty - cy;
                    const float weight = std::exp(-(dx * dx + dy * dy) * 1.4f);
                    total += weight;
                    if (tx >= 0 && ty >= 0 && tx < w && ty < h && pixels[ty * w + tx].a > 127) {
                        covered += weight;
                    }
                }
            }
            const float t = std::clamp((covered / total - 0.36f) / 0.28f, 0.0f, 1.0f);
            rebuilt[(static_cast<size_t>(y) * w * 4 + x) * 4 + 3] =
                static_cast<uint8_t>(t * t * (3.0f - 2.0f * t) * 255.0f + 0.5f);
        }
    }
}

// Uploads pixels as a GUI texture: rebuilt at 4x by the Modern renderer's picture reconstruction (smooth edges,
// no blocks), or enlarged by an integer factor (nearest) when that is not available.
bool Upload(const std::string& name, const std::vector<Rgba>& pixels, int w, int h, int scale) {
    auto gui = Gui();
    if (gui == nullptr || w <= 0 || h <= 0) {
        return false;
    }
    auto rebuilt = std::make_shared<std::vector<char>>(static_cast<size_t>(w) * 4 * h * 4 * 4);
    if (gfx_modern_upscale_picture(reinterpret_cast<const uint8_t*>(pixels.data()), static_cast<uint32_t>(w),
                                   static_cast<uint32_t>(h), reinterpret_cast<uint8_t*>(rebuilt->data()))) {
        const bool cutOut = std::all_of(pixels.begin(), pixels.end(), [](Rgba p) { return p.a == 0 || p.a == 255; });
        if (w <= 16 && h <= 16 && cutOut) {
            SoftenOutline(pixels, w, h, reinterpret_cast<uint8_t*>(rebuilt->data()));
        }
        scale = 1;
        w *= 4;
        h *= 4;
    } else {
        rebuilt = nullptr;
    }
    const int sw = w * scale;
    const int sh = h * scale;
    auto buffer = rebuilt != nullptr ? rebuilt : std::make_shared<std::vector<char>>(static_cast<size_t>(sw) * sh * 4);
    for (int y = 0; rebuilt == nullptr && y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            const Rgba& px = pixels[(y / scale) * w + (x / scale)];
            char* dst = buffer->data() + (static_cast<size_t>(y) * sw + x) * 4;
            dst[0] = static_cast<char>(px.r);
            dst[1] = static_cast<char>(px.g);
            dst[2] = static_cast<char>(px.b);
            dst[3] = static_cast<char>(px.a);
        }
    }
    Fast::Texture tex;
    tex.Type = Fast::TextureType::RGBA32bpp;
    tex.Width = static_cast<uint16_t>(sw);
    tex.Height = static_cast<uint16_t>(sh);
    tex.ImageDataSize = static_cast<uint32_t>(buffer->size());
    tex.mImageBuffer = buffer;
    tex.ImageData = reinterpret_cast<uint8_t*>(buffer->data());
    gui->UnloadTexture(name);
    gui->LoadGuiTexture(name, tex);
    return true;
}

// Loads an archive texture once under `name` (no palette formats).
ImTextureID CachedTexture(const std::string& name, const char* path, int scale) {
    auto gui = Gui();
    if (gui == nullptr) {
        return nullptr;
    }
    if (!gui->HasTextureByName(name)) {
        auto tex = LoadTexture(path);
        std::vector<Rgba> pixels;
        if (tex == nullptr || !Decode(*tex, nullptr, &pixels) ||
            !Upload(name, pixels, tex->Width, tex->Height, scale)) {
            return nullptr;
        }
    }
    return gui->GetTextureByName(name);
}

// --- Shared drawing -----------------------------------------------------------------------------------------------

struct MapRect {
    ImVec2 min;
    float scale = 1.0f; // screen pixels per original texel/page unit
    float left = 0.0f;  // page coordinates of the image's top-left corner (y up)
    float top = 0.0f;
    float width = 0.0f; // page units
    bool mirror = false;

    ImVec2 ToScreen(float px, float py) const {
        const float dx = mirror ? (left + width - px) : (px - left);
        return ImVec2(min.x + dx * scale, min.y + (top - py) * scale);
    }
};

void Pill(ImDrawList* dl, ImVec2 min, ImVec2 max, Theme::Rgb fill, float fillAlpha, float alpha, float u) {
    const float r = (max.y - min.y) * 0.5f;
    dl->AddRectFilled(min, max, Theme::Color(fill, alpha * fillAlpha), r);
    dl->AddRect(min, max, Theme::Color(Theme::kTextSecondary, alpha * 0.25f), r, 0, std::max(1.0f, u));
}

void FitText(ImDrawList* dl, float size, float minSize, float maxWidth, ImVec2 pos, Theme::Rgb color, float alpha,
             const char* text, bool centered) {
    while (size > minSize && TextWidth(size, text) > maxWidth) {
        size -= 1.0f;
    }
    if (centered) {
        pos.x -= TextWidth(size, text) * 0.5f;
    }
    Text(dl, size, pos, color, alpha, text);
}

float Pulse(const PauseLayout& L, float speed) {
    return L.reducedMotion ? 1.0f : 0.5f + 0.5f * std::sin(static_cast<float>(L.now) * speed);
}

// --- World map ----------------------------------------------------------------------------------------------------

// Page-space quads from z_kaleido_scope_PAL.c (func_80823A0C, map page): x (D_8082AEC0) and top y (D_8082AF78) of
// the 16 clouds and 12 points; sizes are D_8082AAEC / D_8082AB2C (shared with that file).
const int16_t kWorldQuadX[32] = { 47,  -49, -17, -15, -9,  24,  43,  14, 9,   38,  82, 71,  -76, -87, -108, -54,
                                  -93, -67, -56, -33, -10, 1,   14,  24, 35,  58,  74, 89,  0,   -58, 19,   28 };
const int16_t kWorldQuadY[32] = { 15, 40, 11, 45, 52, 37, 36, 57, 54, 33, 31, 45, 32, 42, 49, -10,
                                  31, 27, 15, -49, 8, 38, 7, 47, 30, 1, -9, 25, 0,  1,  -32, -26 };
// KaleidoScope_DrawWorldMap: cloud textures (16 down to 1) and the area flag that clears each cloud.
const char* const kCloudTextures[16] = {
    gWorldMapCloud16Tex, gWorldMapCloud15Tex, gWorldMapCloud14Tex, gWorldMapCloud13Tex,
    gWorldMapCloud12Tex, gWorldMapCloud11Tex, gWorldMapCloud10Tex, gWorldMapCloud9Tex,
    gWorldMapCloud8Tex,  gWorldMapCloud7Tex,  gWorldMapCloud6Tex,  gWorldMapCloud5Tex,
    gWorldMapCloud4Tex,  gWorldMapCloud3Tex,  gWorldMapCloud2Tex,  gWorldMapCloud1Tex,
};
const uint16_t kCloudFlags[16] = { 0x05, 0x00, 0x13, 0x0E, 0x0F, 0x01, 0x02, 0x10,
                                   0x12, 0x03, 0x07, 0x08, 0x09, 0x0C, 0x0B, 0x06 };
// Current-area highlight boxes (same file).
const int16_t kAreaBoxX[22] = { -41, 19, 44, 40, 49, 51, -49, 83, 80, -67, 50,
                                -109, -76, -86, -10, -6, 19, 24, 11, -17, 37, -6 };
const int16_t kAreaBoxW[22] = { 96, 32, 32, 48, 48, 32, 48, 32, 32, 32, 16,
                                32, 32, 16, 32, 32, 32, 32, 32, 32, 16, 32 };
const int16_t kAreaBoxY[22] = { 30, 36, 35, 26, 7, 11, -31, 30, 38, 23, 2, 42, 40, 32, 38, 50, 57, 58, 56, 12, 36, 50 };
const int16_t kAreaBoxH[22] = { 59, 19, 13, 19, 38, 17, 38, 17, 13, 26, 16,
                                26, 26, 16, 19, 17, 26, 13, 17, 17, 16, 17 };
const uint8_t kAreaBoxTexIndex[22] = { 7, 1, 4, 6, 2, 3, 2, 3, 4, 5, 8, 5, 5, 8, 1, 3, 5, 4, 3, 3, 8, 3 };
const char* const kAreaBoxTextures[9] = { nullptr,
                                          gWorldMapAreaBox1Tex,
                                          gWorldMapAreaBox2Tex,
                                          gWorldMapAreaBox3Tex,
                                          gWorldMapAreaBox4Tex,
                                          gWorldMapAreaBox5Tex,
                                          gWorldMapAreaBox6Tex,
                                          gWorldMapAreaBox7Tex,
                                          gWorldMapAreaBox8Tex };
// Original English names of the map points (mapNameTextures) and of the areas (gSaveContext.worldMapArea).
const char* const kPointNames[12] = { "Haunted Wasteland", "Gerudo's Fortress", "Gerudo Valley", "Hylia Lakeside",
                                      "Lon Lon Ranch",     "Market",            "Hyrule Field",  "Death Mountain",
                                      "Kakariko Village",  "Lost Woods",        "Kokiri Forest", "Zora's Domain" };
const char* const kAreaNames[22] = { "Hyrule Field",      "Kakariko Village",     "Graveyard",
                                     "Zora's River",      "Kokiri Forest",        "Sacred Forest Meadow",
                                     "Lake Hylia",        "Zora's Domain",        "Zora's Fountain",
                                     "Gerudo Valley",     "Lost Woods",           "Desert Colossus",
                                     "Gerudo's Fortress", "Haunted Wasteland",    "Market",
                                     "Hyrule Castle",     "Death Mountain Trail", "Death Mountain Crater",
                                     "Goron City",        "Lon Lon Ranch",        "?",
                                     "Ganon's Castle" };
// Gold Skulltula area of each map point (D_8082AE30 in KaleidoScope_DrawInfoPanel).
const int16_t kPointGsArea[12] = { 21, 20, 19, 18, 11, 14, 10, 15, 16, 13, 12, 17 };

ImTextureID WorldMapTexture() {
    static const std::string kName = "OOTModern_WorldMap";
    auto gui = Gui();
    if (gui == nullptr) {
        return nullptr;
    }
    if (!gui->HasTextureByName(kName)) {
        auto image = LoadTexture(gWorldMapImageTex);
        auto tlut = LoadTexture(gWorldMapImageTLUT);
        if (image == nullptr || tlut == nullptr || tlut->ImageData == nullptr) {
            return nullptr;
        }
        Rgba palette[256] = {};
        const int entries = std::min<int>(256, static_cast<int>(tlut->ImageDataSize / 2));
        for (int i = 0; i < entries; i++) {
            palette[i] = FromRgba5551(tlut->ImageData[i * 2], tlut->ImageData[i * 2 + 1]);
        }
        std::vector<Rgba> pixels;
        if (!Decode(*image, palette, &pixels) || !Upload(kName, pixels, image->Width, image->Height, 4)) {
            return nullptr;
        }
    }
    return gui->GetTextureByName(kName);
}

void DrawImage(ImDrawList* dl, ImTextureID tex, ImVec2 min, ImVec2 max, bool mirror, ImU32 tint) {
    if (tex == nullptr) {
        return;
    }
    dl->AddImage(tex, min, max, ImVec2(mirror ? 1.0f : 0.0f, 0.0f), ImVec2(mirror ? 0.0f : 1.0f, 1.0f), tint);
}

// Quad of the original page (top-left x/y, size) as a screen rectangle.
void QuadRect(const MapRect& R, float x, float y, float w, float h, ImVec2* min, ImVec2* max) {
    const ImVec2 a = R.ToScreen(x, y);
    const ImVec2 b = R.ToScreen(x + w, y - h);
    *min = ImVec2(std::min(a.x, b.x), a.y);
    *max = ImVec2(std::max(a.x, b.x), b.y);
}

void DrawWorldDetail(ImDrawList* dl, const PauseLayout& L, ImVec2 min, ImVec2 max, const PauseContext* pauseCtx) {
    const float u = L.u;
    Panel(dl, L, min, max);
    const float pad = 26.0f * u;
    const float width = max.x - min.x - pad * 2.0f;
    float y = min.y + pad;

    Text(dl, 22.0f * u, ImVec2(min.x + pad, y), Theme::kAccent, L.alpha, Tr(Str::PauseMapCurrentPosition));
    y += 32.0f * u;
    const int area = gSaveContext.worldMapArea;
    if (area >= 0 && area < 22) {
        FitText(dl, 38.0f * u, 18.0f * u, width, ImVec2(min.x + pad, y), Theme::kTextPrimary, L.alpha,
                kAreaNames[area], false);
    }
    y += 60.0f * u;
    dl->AddLine(ImVec2(min.x + pad, y), ImVec2(max.x - pad, y), Theme::Color(Theme::kTextSecondary, L.alpha * 0.25f),
                std::max(1.0f, u));
    y += 24.0f * u;

    const int point = pauseCtx->cursorPoint[PAUSE_WORLD_MAP];
    if (pauseCtx->cursorSpecialPos != 0 || point < 0 || point >= 12 || pauseCtx->worldMapPoints[point] == 0) {
        return;
    }
    FitText(dl, 32.0f * u, 16.0f * u, width, ImVec2(min.x + pad, y), Theme::kTextPrimary, L.alpha,
            kPointNames[point], false);
    y += 48.0f * u;
    const int gsArea = kPointGsArea[point];
    if (GET_GS_FLAGS(gsArea) == gAreaGsFlags[gsArea]) {
        const float icon = 34.0f * u;
        Icon(dl, ITEM_SKULL_TOKEN, ImVec2(min.x + pad + icon * 0.5f, y + icon * 0.5f), icon, false, L.alpha);
        FitText(dl, 24.0f * u, 14.0f * u, width - icon - 10.0f * u,
                ImVec2(min.x + pad + icon + 10.0f * u, y + (icon - 24.0f * u) * 0.5f), Theme::kWalletFull, L.alpha,
                Tr(Str::PauseMapAllSkulltulas), false);
    }
}

void DrawWorldMap(ImDrawList* dl, const PauseLayout& L, const PauseContext* pauseCtx) {
    const float u = L.u;
    const float pad = 14.0f * u;
    const float availW = (L.frame.w - 2.0f * L.m) * 0.68f - pad * 2.0f;
    const float availH = L.contentBottom - L.contentTop - pad * 2.0f;
    MapRect R;
    R.left = -108.0f;
    R.top = 58.0f;
    R.width = 216.0f;
    R.scale = std::min(availW / 216.0f, availH / 128.0f);
    R.min = ImVec2(L.frame.x + L.m + pad, L.contentTop + pad);
    R.mirror = CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0) != 0;
    const ImVec2 mapMax(R.min.x + 216.0f * R.scale, R.min.y + 128.0f * R.scale);

    Panel(dl, L, ImVec2(R.min.x - pad, R.min.y - pad), ImVec2(mapMax.x + pad, mapMax.y + pad));
    DrawImage(dl, WorldMapTexture(), R.min, mapMax, R.mirror, IM_COL32(255, 255, 255, static_cast<int>(L.alpha * 255)));

    // Unexplored areas stay under clouds, exactly as on the original page.
    for (int i = 0; i < 16; i++) {
        if (gSaveContext.worldMapAreaData & gBitFlags[kCloudFlags[i]]) {
            continue;
        }
        char name[32];
        snprintf(name, sizeof(name), "OOTModern_Cloud%d", i);
        ImVec2 min, max;
        QuadRect(R, kWorldQuadX[i], kWorldQuadY[i], D_8082AAEC[i], D_8082AB2C[i], &min, &max);
        DrawImage(dl, CachedTexture(name, kCloudTextures[i], 2), min, max, R.mirror,
                  Theme::Color(Theme::Rgb{ 0xEE, 0xF1, 0xF4 }, L.alpha * 0.96f));
    }

    // Current area outline (pulsing like the original).
    const int area = gSaveContext.worldMapArea;
    if (area >= 0 && area < 22) {
        const int texIndex = kAreaBoxTexIndex[area];
        char name[32];
        snprintf(name, sizeof(name), "OOTModern_AreaBox%d", texIndex);
        ImVec2 min, max;
        QuadRect(R, kAreaBoxX[area], kAreaBoxY[area], kAreaBoxW[area], kAreaBoxH[area], &min, &max);
        DrawImage(dl, CachedTexture(name, kAreaBoxTextures[texIndex], 2), min, max, R.mirror,
                  Theme::Color(Theme::Rgb{ 100, 255, 255 }, L.alpha * (0.45f + 0.45f * Pulse(L, 4.0f))));
    }

    // Points: visited areas (1) and areas with something to do (2, pulsing in the original).
    const bool cursorOnMap = pauseCtx->cursorSpecialPos == 0;
    const int cursorPoint = pauseCtx->cursorPoint[PAUSE_WORLD_MAP];
    const float dot = std::max(10.0f * u, 6.0f * R.scale);
    for (int i = 0; i < 12; i++) {
        if (pauseCtx->worldMapPoints[i] == 0) {
            continue;
        }
        const ImVec2 c = R.ToScreen(kWorldQuadX[16 + i] + 4.0f, kWorldQuadY[16 + i] - 4.0f);
        const bool pending = pauseCtx->worldMapPoints[i] == 2;
        const Theme::Rgb core = pending ? Theme::Mix(Theme::Rgb{ 70, 120, 255 }, Theme::Rgb{ 255, 230, 60 },
                                                     Pulse(L, 6.0f))
                                        : Theme::Rgb{ 70, 120, 255 };
        dl->AddCircleFilled(c, dot * 0.5f + 2.5f * u, Theme::Color(Theme::kOutline, L.alpha * 0.8f), 24);
        dl->AddCircleFilled(c, dot * 0.5f, Theme::Color(Theme::Rgb{ 255, 225, 90 }, L.alpha), 24);
        dl->AddCircleFilled(c, dot * 0.32f, Theme::Color(core, L.alpha), 24);
        if (cursorOnMap && i == cursorPoint) {
            const float ring = dot * (L.reducedMotion ? 1.3f : 1.15f + 0.2f * Pulse(L, 5.0f));
            dl->AddCircle(c, ring, Theme::Color(Theme::kAccent, L.alpha), 32, std::max(2.0f, 3.0f * u));
            // Name tag above the point.
            const char* label = kPointNames[i];
            const float ts = 22.0f * u;
            const float tw = TextWidth(ts, label);
            const ImVec2 tagMin(c.x - tw * 0.5f - 12.0f * u, c.y - ring - 14.0f * u - ts - 10.0f * u);
            const ImVec2 tagMax(c.x + tw * 0.5f + 12.0f * u, c.y - ring - 14.0f * u);
            Pill(dl, tagMin, tagMax, Theme::kBackground, 0.85f, L.alpha, u);
            Text(dl, ts, ImVec2(tagMin.x + 12.0f * u, tagMin.y + 5.0f * u), Theme::kTextPrimary, L.alpha, label);
        }
    }

    // Trade sequence marker (bobbing arrow over its point).
    const uint8_t trade = pauseCtx->tradeQuestLocation;
    if (trade < 12) {
        const ImVec2 c = R.ToScreen(kWorldQuadX[16 + trade] + 4.0f, kWorldQuadY[16 + trade] - 4.0f);
        const float bob = L.reducedMotion ? 0.0f : std::sin(static_cast<float>(L.now) * 6.0f) * 3.0f * u;
        const float s = 9.0f * u;
        const float y = c.y - dot - 6.0f * u + bob;
        dl->AddTriangleFilled(ImVec2(c.x - s, y - s * 1.4f), ImVec2(c.x + s, y - s * 1.4f), ImVec2(c.x, y),
                              Theme::Color(Theme::Rgb{ 255, 120, 30 }, L.alpha));
    }

    const ImVec2 dmin(mapMax.x + pad + 28.0f * u, L.contentTop);
    const ImVec2 dmax(L.frame.Right() - L.m, mapMax.y + pad);
    if (dmax.x - dmin.x > 160.0f * u) {
        DrawWorldDetail(dl, L, dmin, dmax, pauseCtx);
    }
}

// --- Dungeon map --------------------------------------------------------------------------------------------------

bool IsDungeonScene(int16_t scene) {
    switch (scene) {
        case SCENE_DEKU_TREE:
        case SCENE_DODONGOS_CAVERN:
        case SCENE_JABU_JABU:
        case SCENE_FOREST_TEMPLE:
        case SCENE_FIRE_TEMPLE:
        case SCENE_WATER_TEMPLE:
        case SCENE_SPIRIT_TEMPLE:
        case SCENE_SHADOW_TEMPLE:
        case SCENE_BOTTOM_OF_THE_WELL:
        case SCENE_ICE_CAVERN:
        case SCENE_DEKU_TREE_BOSS:
        case SCENE_DODONGOS_CAVERN_BOSS:
        case SCENE_JABU_JABU_BOSS:
        case SCENE_FOREST_TEMPLE_BOSS:
        case SCENE_FIRE_TEMPLE_BOSS:
        case SCENE_WATER_TEMPLE_BOSS:
        case SCENE_SPIRIT_TEMPLE_BOSS:
        case SCENE_SHADOW_TEMPLE_BOSS:
            return true;
        default:
            return false;
    }
}

bool IsBossScene(int16_t scene) {
    return scene >= SCENE_DEKU_TREE_BOSS && scene <= SCENE_SHADOW_TEMPLE_BOSS;
}

// Floor label of gMapData->floorID (1 = 8F ... 8 = 1F, 9 = B1 ... 16 = B8).
void FloorLabel(uint8_t id, char* buf, size_t len) {
    if (id >= 1 && id <= 8) {
        snprintf(buf, len, "%dF", 9 - id);
    } else if (id >= 9 && id <= 16) {
        snprintf(buf, len, "B%d", id - 8);
    } else {
        buf[0] = '\0';
    }
}

bool FloorKnown(int floor) {
    const int mapIndex = gSaveContext.mapIndex;
    const uint8_t id = gMapData->floorID[gPlayState->interfaceCtx.unk_25A][floor];
    return id != 0 && ((gSaveContext.sceneFlags[mapIndex].floors & gBitFlags[floor]) ||
                       CHECK_DUNGEON_ITEM(DUNGEON_MAP, mapIndex));
}

// One half of the selected floor's map (CI4, interfaceCtx->mapSegmentName), re-converted when the floor or the
// visited-room palette changes. Palette entry 14 is the original's pulsing colour: it goes to a separate mask.
ImTextureID DungeonMapHalf(int half, bool mask) {
    static std::string sKeys[2][2];
    const InterfaceContext* ifc = &gPlayState->interfaceCtx;
    const char* path = ifc->mapSegmentName[half];
    if (path == nullptr || path[0] == '\0') {
        return nullptr;
    }
    std::string key(path);
    for (int i = 0; i < 32; i++) {
        if (i != 28 && i != 29) {
            char hex[3];
            snprintf(hex, sizeof(hex), "%02X", ifc->mapPalette[i]);
            key += hex;
        }
    }
    const std::string name = std::string("OOTModern_DungeonMap") + (half == 0 ? "L" : "R") + (mask ? "Mask" : "");
    auto gui = Gui();
    if (gui == nullptr) {
        return nullptr;
    }
    if (sKeys[half][mask ? 1 : 0] != key || !gui->HasTextureByName(name)) {
        auto tex = LoadTexture(path);
        Rgba palette[16];
        for (int i = 0; i < 16; i++) {
            const uint16_t raw = static_cast<uint16_t>((ifc->mapPalette[i * 2] << 8) | ifc->mapPalette[i * 2 + 1]);
            Rgba c = FromRgba5551(ifc->mapPalette[i * 2], ifc->mapPalette[i * 2 + 1]);
            // Recolour for the dark panel: visited rooms (Map_SetPaletteData: 0x02BF) and the room outlines
            // shown with the dungeon map (Map_SetFloorPalettesData: opaque black).
            if (raw == 0x02BF) {
                c = { 86, 156, 255, 255 };
            } else if (raw == 0x0001) {
                c = { 214, 224, 232, 255 };
            }
            if (mask) {
                palette[i] = i == 14 ? Rgba{ 255, 255, 255, 255 } : Rgba{ 0, 0, 0, 0 };
            } else {
                palette[i] = i == 14 ? Rgba{ 0, 0, 0, 0 } : c;
            }
        }
        std::vector<Rgba> pixels;
        if (tex == nullptr || !Decode(*tex, palette, &pixels) || !Upload(name, pixels, tex->Width, tex->Height, 4)) {
            return nullptr;
        }
        sKeys[half][mask ? 1 : 0] = key;
    }
    return gui->GetTextureByName(name);
}

void ChestMark(ImDrawList* dl, ImVec2 c, float s, float alpha) {
    const ImVec2 min(c.x - s * 0.5f, c.y - s * 0.38f);
    const ImVec2 max(c.x + s * 0.5f, c.y + s * 0.38f);
    dl->AddRectFilled(min, max, Theme::Color(Theme::Rgb{ 200, 140, 50 }, alpha), s * 0.12f);
    dl->AddLine(ImVec2(min.x, c.y - s * 0.08f), ImVec2(max.x, c.y - s * 0.08f), Theme::Color(Theme::kOutline, alpha),
                std::max(1.0f, s * 0.08f));
    dl->AddRect(min, max, Theme::Color(Theme::kOutline, alpha), s * 0.12f, 0, std::max(1.0f, s * 0.08f));
}

void BossMark(ImDrawList* dl, ImVec2 c, float s, float alpha) {
    dl->AddCircleFilled(c, s * 0.5f, Theme::Color(Theme::kHealth, alpha), 24);
    dl->AddCircle(c, s * 0.5f, Theme::Color(Theme::kOutline, alpha), 24, std::max(1.0f, s * 0.08f));
    dl->AddCircleFilled(ImVec2(c.x - s * 0.16f, c.y - s * 0.05f), s * 0.1f, Theme::Color(Theme::kOutline, alpha));
    dl->AddCircleFilled(ImVec2(c.x + s * 0.16f, c.y - s * 0.05f), s * 0.1f, Theme::Color(Theme::kOutline, alpha));
}

// Chest and boss marks of PauseMapMark_DrawForDungeon: centre at (-36 + x, 21 + y) in page units, i.e. texel
// (x, 7 - y) of the 96x85 floor map.
void DrawMapMarks(ImDrawList* dl, const PauseLayout& L, ImVec2 mapMin, float scale, bool mirror) {
    const int16_t scene = gPlayState->sceneNum;
    if (IsBossScene(scene) && !CVarGetInteger(CVAR_ENHANCEMENT("PulsateBossIcon"), 0)) {
        return;
    }
    PauseMapMarksData* table =
        ResourceMgr_IsGameMasterQuest() ? gPauseMapMarkDataTableMasterQuest : gPauseMapMarkDataTable;
    const PauseMapMarkData* data = &table[R_MAP_TEX_INDEX >> 1][0];
    for (int set = 0; set < 3 && data->markType != PAUSE_MAP_MARK_NONE; set++, data++) {
        for (int i = 0; i < data->count && i < 12; i++) {
            const PauseMapMarkPoint& p = data->points[i];
            if (data->markType == PAUSE_MAP_MARK_CHEST &&
                (IsBossScene(scene) || Flags_GetTreasure(gPlayState, p.chestFlag))) {
                continue;
            }
            const float tx = mirror ? 96.0f - p.x : p.x;
            const ImVec2 c(mapMin.x + tx * scale, mapMin.y + (7.0f - p.y) * scale);
            const float s = std::max(16.0f * L.u, 7.0f * scale);
            if (data->markType == PAUSE_MAP_MARK_BOSS) {
                BossMark(dl, c, s * (L.reducedMotion ? 1.0f : 0.9f + 0.2f * Pulse(L, 4.0f)), L.alpha);
            } else {
                ChestMark(dl, c, s, L.alpha);
            }
        }
    }
}

void DrawDungeonMap(ImDrawList* dl, const PauseLayout& L, const PauseContext* pauseCtx) {
    const float u = L.u;
    const int mapIndex = gSaveContext.mapIndex;
    const bool cursorOnPage = pauseCtx->cursorSpecialPos == 0;
    const bool onItems = cursorOnPage && pauseCtx->cursorX[PAUSE_MAP] == 1;
    const int cursorPoint = pauseCtx->cursorPoint[PAUSE_MAP];
    const float top = L.contentTop;
    const float bottom = L.contentBottom;
    float x = L.frame.x + L.m;

    // Floors column (left, as in the original: navigation is up/down here, right to the items).
    const float floorW = 120.0f * u;
    const float floorH = 52.0f * u;
    const float floorGap = 10.0f * u;
    const int linkFloor = VREG(30);
    int bossFloor = -1;
    if (CHECK_DUNGEON_ITEM(DUNGEON_COMPASS, mapIndex) && gMapData->skullFloorIconY[mapIndex] != -99) {
        // Same rows as the Link head (y = 49 - 14 * floor).
        bossFloor = static_cast<int>(std::lround((49.0f - gMapData->skullFloorIconY[mapIndex]) / 14.0f));
    }
    float fy = top;
    for (int floor = 0; floor < 8; floor++) {
        if (!FloorKnown(floor)) {
            continue;
        }
        const ImVec2 min(x + 40.0f * u, fy);
        const ImVec2 max(min.x + floorW, fy + floorH);
        const bool selected = pauseCtx->dungeonMapSlot - 3 == floor;
        const bool focused = cursorOnPage && !onItems && cursorPoint - 3 == floor;
        Tile(dl, min, max, u, L.alpha, focused, L.now, L.reducedMotion);
        if (selected) {
            dl->AddRectFilled(ImVec2(max.x - 8.0f * u, min.y + 10.0f * u), ImVec2(max.x - 3.0f * u, max.y - 10.0f * u),
                              Theme::Color(Theme::kAccent, L.alpha), 2.0f * u);
        }
        char label[8];
        FloorLabel(gMapData->floorID[gPlayState->interfaceCtx.unk_25A][floor], label, sizeof(label));
        const float ts = 28.0f * u;
        Text(dl, ts, ImVec2((min.x + max.x - TextWidth(ts, label)) * 0.5f, min.y + (floorH - ts) * 0.5f - 2.0f * u),
             selected ? Theme::kTextPrimary : Theme::kTextSecondary, L.alpha, label);
        if (floor == linkFloor) {
            const float d = 26.0f * u;
            DrawImage(dl, CachedTexture("OOTModern_LinkHead", gDungeonMapLinkHeadTex, 4),
                      ImVec2(x + 4.0f * u, min.y + (floorH - d) * 0.5f),
                      ImVec2(x + 4.0f * u + d, min.y + (floorH + d) * 0.5f), false,
                      IM_COL32(255, 255, 255, static_cast<int>(L.alpha * 255)));
        }
        if (floor == bossFloor) {
            BossMark(dl, ImVec2(max.x + 18.0f * u, (min.y + max.y) * 0.5f), 22.0f * u, L.alpha);
        }
        fy += floorH + floorGap;
    }
    x += 40.0f * u + floorW + 44.0f * u;

    // Selected floor's map.
    const float pad = 14.0f * u;
    const float availW = (L.frame.Right() - L.m) - x - 470.0f * u;
    const float scale = std::max(1.0f, std::min(availW / 96.0f, (bottom - top - pad * 2.0f) / 85.0f));
    const ImVec2 mapMin(x + pad, top + pad);
    const ImVec2 mapMax(mapMin.x + 96.0f * scale, mapMin.y + 85.0f * scale);
    const bool mirror = CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0) != 0;
    const ImVec2 panelMin(x, top);
    const ImVec2 panelMax(mapMax.x + pad, mapMax.y + pad);
    dl->AddRectFilled(panelMin, panelMax, Theme::Color(Theme::Rgb{ 0x2B, 0x3A, 0x44 }, L.alpha * 0.9f), 14.0f * u);
    dl->AddRect(panelMin, panelMax, Theme::Color(Theme::kTextSecondary, L.alpha * 0.22f), 14.0f * u, 0,
                std::max(1.0f, u));
    const ImU32 white = IM_COL32(255, 255, 255, static_cast<int>(L.alpha * 255));
    const ImVec2 halfMid(mapMin.x + 48.0f * scale, mapMax.y);
    DrawImage(dl, DungeonMapHalf(mirror ? 1 : 0, false), mapMin, halfMid, mirror, white);
    DrawImage(dl, DungeonMapHalf(mirror ? 0 : 1, false), ImVec2(halfMid.x, mapMin.y), mapMax, mirror, white);
    // Entry 14 pulses between the original's two colours.
    const Theme::Rgb pulse = Theme::Mix(Theme::Rgb{ 0, 80, 255 }, Theme::Rgb{ 0, 200, 140 }, Pulse(L, 3.0f));
    DrawImage(dl, DungeonMapHalf(mirror ? 1 : 0, true), mapMin, halfMid, mirror, Theme::Color(pulse, L.alpha));
    DrawImage(dl, DungeonMapHalf(mirror ? 0 : 1, true), ImVec2(halfMid.x, mapMin.y), mapMax, mirror,
              Theme::Color(pulse, L.alpha));
    if (CHECK_DUNGEON_ITEM(DUNGEON_COMPASS, mapIndex)) {
        DrawMapMarks(dl, L, mapMin, scale, mirror);
    }
    x = panelMax.x + 32.0f * u;

    // Dungeon items column (boss key, compass, map), right of the map as in the original.
    const float tile = std::min(110.0f * u, (bottom - top - 2.0f * 12.0f * u) / 3.0f);
    const int32_t items[3] = { ITEM_KEY_BOSS, ITEM_COMPASS, ITEM_DUNGEON_MAP };
    for (int i = 0; i < 3; i++) {
        const ImVec2 min(x, top + i * (tile + 12.0f * u));
        const ImVec2 max(min.x + tile, min.y + tile);
        const bool owned = CHECK_DUNGEON_ITEM(i, mapIndex) != 0;
        const bool focused = onItems && cursorPoint == i;
        Tile(dl, min, max, u, L.alpha * (owned || focused ? 1.0f : 0.45f), focused, L.now, L.reducedMotion);
        if (owned) {
            Icon(dl, items[i], ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f), tile * (focused ? 0.8f : 0.7f),
                 false, L.alpha);
        }
    }
    x += tile + 28.0f * u;

    // Detail panel: dungeon name, keys, Gold Skulltulas, focused item.
    const ImVec2 dmin(x, top);
    const ImVec2 dmax(L.frame.Right() - L.m, std::max(panelMax.y, top + 3.0f * tile + 24.0f * u));
    if (dmax.x - dmin.x < 150.0f * u) {
        return;
    }
    Panel(dl, L, dmin, dmax);
    const float dpad = 22.0f * u;
    const float width = dmax.x - dmin.x - dpad * 2.0f;
    float y = dmin.y + dpad;
    const int16_t titleScene = static_cast<int16_t>(std::clamp(mapIndex, 0, 9));
    const std::string& dungeonName = SohUtils::GetSceneName(titleScene);
    FitText(dl, 30.0f * u, 16.0f * u, width, ImVec2(dmin.x + dpad, y), Theme::kTextPrimary, L.alpha,
            dungeonName.c_str(), false);
    y += 50.0f * u;

    char line[48];
    const int keys = std::max<int>(gSaveContext.inventory.dungeonKeys[mapIndex], 0);
    snprintf(line, sizeof(line), "%s: %d", Tr(Str::PauseMapKeys), keys);
    const float icon = 32.0f * u;
    Icon(dl, ITEM_KEY_SMALL, ImVec2(dmin.x + dpad + icon * 0.5f, y + icon * 0.5f), icon, keys == 0, L.alpha);
    Text(dl, 24.0f * u, ImVec2(dmin.x + dpad + icon + 10.0f * u, y + (icon - 24.0f * u) * 0.5f),
         keys > 0 ? Theme::kTextPrimary : Theme::kTextSecondary, L.alpha, line);
    y += icon + 16.0f * u;
    if (GET_GS_FLAGS(mapIndex) == gAreaGsFlags[mapIndex]) {
        Icon(dl, ITEM_SKULL_TOKEN, ImVec2(dmin.x + dpad + icon * 0.5f, y + icon * 0.5f), icon, false, L.alpha);
        FitText(dl, 24.0f * u, 14.0f * u, width - icon - 10.0f * u,
                ImVec2(dmin.x + dpad + icon + 10.0f * u, y + (icon - 24.0f * u) * 0.5f), Theme::kWalletFull, L.alpha,
                Tr(Str::PauseMapAllSkulltulas), false);
        y += icon + 16.0f * u;
    }
    if (onItems && cursorPoint >= 0 && cursorPoint < 3 && CHECK_DUNGEON_ITEM(cursorPoint, mapIndex)) {
        y += 8.0f * u;
        dl->AddLine(ImVec2(dmin.x + dpad, y), ImVec2(dmax.x - dpad, y),
                    Theme::Color(Theme::kTextSecondary, L.alpha * 0.25f), std::max(1.0f, u));
        y += 16.0f * u;
        const std::string& name = SohUtils::GetItemName(items[cursorPoint]);
        FitText(dl, 28.0f * u, 14.0f * u, width, ImVec2(dmin.x + dpad, y), Theme::kAccent, L.alpha, name.c_str(),
                false);
    }
}

} // namespace

ImTextureID ItemIconTexture(int32_t itemId) {
    auto gui = Gui();
    if (gui == nullptr || itemId < 0 || itemId >= static_cast<int32_t>(ARRAY_COUNT(gItemIcons)) ||
        gItemIcons[itemId] == nullptr) {
        return nullptr;
    }
    // Icons of a texture pack are used when the game uses them; they are large already and need no rebuild.
    auto resources = Ship::Context::GetRawInstance()->GetResourceManager();
    const bool pack = resources->IsAltAssetsEnabled();
    char name[40];
    snprintf(name, sizeof(name), "OOTModern_Item_%d%s", static_cast<int>(itemId), pack ? "_alt" : "");
    if (!gui->HasTextureByName(name)) {
        auto tex = std::dynamic_pointer_cast<Fast::Texture>(
            resources->LoadResource(static_cast<const char*>(gItemIcons[itemId]), !pack));
        std::vector<Rgba> pixels;
        if (tex == nullptr) {
            return nullptr;
        }
        if (tex->Width > 64 || (tex->Flags & TEX_FLAG_LOAD_AS_RAW) != 0) {
            gui->LoadGuiTexture(name, *tex, "", ImVec4(1, 1, 1, 1));
        } else if (!Decode(*tex, nullptr, &pixels) || !Upload(name, pixels, tex->Width, tex->Height, 4)) {
            return nullptr;
        }
    }
    return gui->GetTextureByName(name);
}

ImTextureID CarrotTexture() {
    return CachedTexture("OOTModern_Carrot", gCarrotIconTex, 4);
}

void DrawMapPage(ImDrawList* dl, const PauseLayout& L, const PauseContext* pauseCtx) {
    if (gPlayState == nullptr) {
        return;
    }
    if (IsDungeonScene(gPlayState->sceneNum)) {
        DrawDungeonMap(dl, L, pauseCtx);
    } else {
        DrawWorldMap(dl, L, pauseCtx);
    }
}

} // namespace Modern::Pause::detail
