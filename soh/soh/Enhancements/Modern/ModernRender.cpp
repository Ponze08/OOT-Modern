// Modern renderer, game side: every frame the 3D world is drawn, the scene's own lighting (the key directional
// light of the environment, its ambient and fog colours, the camera) is handed to libultraship at the start of
// the world display lists, and the world pass is closed at the end of them, before the HUD, menus and text.

#include "ModernRender.h"

#include <algorithm>
#include <cmath>
#include <fast/modern_render.h>
#include <libultraship/bridge/consolevariablebridge.h>

#include "ModernSettings.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
extern PlayState* gPlayState;
void* Graph_Alloc(GraphicsContext* gfxCtx, size_t size);
}

namespace Modern::Render {

namespace {

bool sOn = false;
bool sWorldOpen = false;
bool sRealShadows = false; // this frame casts real sun shadows: the original round shadows are hidden

float Channel(u8 value, float scale) {
    return std::min(value / 255.0f * scale, 1.5f);
}

void FillParams(PlayState* play, ModernSceneParams* p) {
    const EnvironmentContext& env = play->envCtx;
    const LightContext& lights = play->lightCtx;
    const bool outdoors = !env.indoors && env.unk_BF == 0xFF;

    // Key light: of the two environment lights (sun and moon outdoors) the one higher in the sky
    const LightDirectional& l1 = env.dirLight1.params.dir;
    const LightDirectional& l2 = env.dirLight2.params.dir;
    const LightDirectional& key = (l2.y > l1.y) ? l2 : l1;
    float dir[3] = { (float)key.x, (float)key.y, (float)key.z };
    float len = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    if (len < 1.0f) {
        dir[0] = 0.0f;
        dir[1] = 1.0f;
        dir[2] = 0.0f;
        len = 1.0f;
    }
    p->sunDir[0] = dir[0] / len;
    p->sunDir[1] = dir[1] / len;
    p->sunDir[2] = dir[2] / len;
    p->sunDir[3] = outdoors ? 1.0f : 0.0f;

    for (int i = 0; i < 3; i++) {
        p->sunColor[i] = Channel(key.color[i], 1.0f);
        p->skyColor[i] = Channel(lights.ambientColor[i], 1.15f);
        p->groundColor[i] = Channel(lights.ambientColor[i], 0.7f);
        p->fogColor[i] = Channel(lights.fogColor[i], 1.0f);
    }
    // Shadow darkness: full sun outdoors, fainter under the moon, none indoors
    const bool sunUp = l1.y >= l2.y;
    p->sunColor[3] = outdoors ? (sunUp ? 0.85f : 0.55f) : 0.0f;

    p->eye[0] = play->view.eye.x;
    p->eye[1] = play->view.eye.y;
    p->eye[2] = play->view.eye.z;
    p->eye[3] = play->gameplayFrames / 20.0f;
    p->at[0] = play->view.lookAt.x;
    p->at[1] = play->view.lookAt.y;
    p->at[2] = play->view.lookAt.z;
    p->at[3] = 0.0f;

    const int fx = std::clamp(CVarGetInteger(CVAR_MODERN_FX_LEVEL, 0), 0, 2);
    const bool relief = CVarGetInteger(CVAR_MODERN_RENDER_RELIEF, 1) != 0;
    p->lighting[0] = outdoors ? 0.85f : 0.6f;
    p->lighting[1] = relief ? 4.0f : 0.0f;
    p->lighting[2] = 0.35f;
    p->lighting[3] = 0.3f;

    static constexpr float kBloom[3] = { 0.0f, 0.35f, 0.6f };
    static constexpr float kGrade[3] = { 0.0f, 0.6f, 1.0f };
    static constexpr float kSharpen[3] = { 0.0f, 0.35f, 0.5f };
    static constexpr float kVignette[3] = { 0.0f, 0.6f, 0.9f };
    p->post[0] = CVarGetInteger(CVAR_MODERN_RENDER_AO, 1) != 0 ? 0.85f : 0.0f;
    p->post[1] = kBloom[fx];
    p->post[2] = kGrade[fx];
    p->post[3] = kSharpen[fx];

    const int shadows = std::clamp(CVarGetInteger(CVAR_MODERN_RENDER_SHADOWS, 1), 0, 2);
    p->extra[0] = (float)shadows;
    p->extra[1] = kVignette[fx];
    p->extra[2] = 38.0f;
    p->extra[3] = 2600.0f;

    // Same conditions the renderer uses to draw the shadow map
    sRealShadows = shadows > 0 && outdoors && p->sunDir[1] > 0.08f && p->sunColor[3] > 0.0f;
}

void OnPlayDrawBegin() {
    sWorldOpen = false;
    sRealShadows = false;
    PlayState* play = gPlayState;
    // Paused (frozen background) or a transition drawn instead of the world: no world pass
    if (play == nullptr || R_PAUSE_MENU_MODE > 1 || gTrnsnUnkState == 3 || !IsSupported()) {
        return;
    }
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    auto* params = static_cast<ModernSceneParams*>(Graph_Alloc(gfxCtx, sizeof(ModernSceneParams)));
    FillParams(play, params);

    // Appended straight to the world display lists (what POLY_OPA_DISP/POLY_XLU_DISP expand to): the commands
    // carry no matrices, so frame interpolation has nothing to track.
    Gfx* gfx = gfxCtx->polyOpa.p;
    gSPModernWorldBegin(gfx++, params);
    gfxCtx->polyOpa.p = gfx;
    sWorldOpen = true;
}

void OnPlayDrawEnd() {
    if (!sWorldOpen || gPlayState == nullptr) {
        return;
    }
    sWorldOpen = false;
    GraphicsContext* gfxCtx = gPlayState->state.gfxCtx;
    Gfx* gfx = gfxCtx->polyXlu.p;
    gSPModernWorldEnd(gfx++);
    gfxCtx->polyXlu.p = gfx;
}

void RegisterModernRender() {
    sOn = CVarGetInteger(CVAR_MODERN_RENDER_LIGHTING, 0) != 0;
    COND_HOOK(OnPlayDrawBegin, sOn, OnPlayDrawBegin);
    COND_HOOK(OnPlayDrawEnd, sOn, OnPlayDrawEnd);
    COND_VB_SHOULD(VB_DRAW_ACTOR_SHADOW, sOn, {
        if (sRealShadows) {
            *should = false;
        }
    });
}

void RegisterTextureQuality() {
    gfx_modern_set_texture_quality(CVarGetInteger(CVAR_MODERN_RENDER_TEXTURES, 0) != 0 ? 1 : 0);
}

static RegisterShipInitFunc initRender(RegisterModernRender, { CVAR_MODERN_RENDER_LIGHTING });
static RegisterShipInitFunc initTextures(RegisterTextureQuality, { CVAR_MODERN_RENDER_TEXTURES });

} // namespace

bool IsSupported() {
    return gfx_modern_supported();
}

bool IsActive() {
    return CVarGetInteger(CVAR_MODERN_RENDER_LIGHTING, 0) != 0 && IsSupported();
}

} // namespace Modern::Render
