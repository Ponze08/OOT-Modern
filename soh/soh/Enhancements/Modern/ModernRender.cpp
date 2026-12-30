// Modern renderer, game side: every frame the 3D world is drawn, the scene's own lighting (the key directional
// light of the environment, its ambient and fog colours, the camera) is handed to libultraship at the start of
// the world display lists, and the world pass is closed at the end of them, before the HUD, menus and text.
// The walkable ground of the scene (from its collision, with the grass surfaces marked) is sent once per scene for
// the procedural grass. Nothing here changes game state.

#include "ModernRender.h"

#include <algorithm>
#include <cmath>
#include <vector>
#include <fast/modern_render.h>
#include <fast/modern_upscale.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <spdlog/spdlog.h>

#include "ModernSettings.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
extern PlayState* gPlayState;
extern Mtx* sSkyboxDrawMatrix; // z_vr_box_draw.c
void* Graph_Alloc(GraphicsContext* gfxCtx, size_t size);
u16 SurfaceType_GetSfx(CollisionContext* colCtx, CollisionPoly* poly, s32 bgId);
}

// Light around flames and fairies. Half of the original disc is at full strength and looks like a coin: this one fades
// from its centre. Same layout as the original texture, the left half of the disc (the tile mirrors it).
extern "C" Gfx* ModernRender_SoftGlow(Gfx* gfx) {
    if (!Modern::Render::IsActive()) {
        return nullptr;
    }
    constexpr int kWidth = 32;
    constexpr int kHeight = 64;
    alignas(8) static u8 sGlow[kWidth * kHeight];
    static bool sReady = false;
    if (!sReady) {
        sReady = true;
        constexpr float kFall = 3.2f;
        const float edge = std::exp(-kFall);
        for (int y = 0; y < kHeight; y++) {
            for (int x = 0; x < kWidth; x++) {
                const float dx = (kWidth - (x + 0.5f)) / kWidth;
                const float dy = (y + 0.5f - kHeight / 2) / (kHeight / 2);
                const float light = (std::exp(-kFall * std::sqrt(dx * dx + dy * dy)) - edge) / (1.0f - edge);
                sGlow[y * kWidth + x] = static_cast<u8>(std::clamp(light, 0.0f, 1.0f) * 255.0f + 0.5f);
            }
        }
    }
    gDPPipeSync(gfx++);
    // The colour of the light all over, only its strength fades
    gDPSetCombineLERP(gfx++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0);
    gDPSetAlphaCompare(gfx++, G_AC_NONE);
    gDPLoadTextureBlock(gfx++, sGlow, G_IM_FMT_I, G_IM_SIZ_8b, kWidth, kHeight, 0, G_TX_MIRROR | G_TX_WRAP,
                        G_TX_MIRROR | G_TX_WRAP, 5, 6, G_TX_NOLOD, G_TX_NOLOD);
    return gfx;
}

// Torches have a pure yellow light, as much green as red: on the blue stone of the night it turns green. Flames give an
// orange one
extern "C" void ModernRender_LightColor(const u8* color, u8* out) {
    const bool flame = color[0] == color[1] && color[2] == 0;
    out[0] = color[0];
    out[1] = flame ? static_cast<u8>(color[1] * 0.7f) : color[1];
    out[2] = flame ? static_cast<u8>(color[0] * 0.22f) : color[2];
}

namespace Modern::Render {

namespace {

// Floor sound types of grass surfaces (SurfaceType sfx: 6 tall grass, 8 grass)
constexpr u16 kSfxTallGrass = 6;
constexpr u16 kSfxGrass = 8;

constexpr const char* kHdPicturesFile = "oot-modern-hd.bin";

bool sOn = false;
size_t sHdPictures = 0; // redrawn pictures available
bool sWorldOpen = false;
bool sRealShadows = false; // this frame casts real sun shadows: the original round shadows are hidden
bool sProceduralSky = false; // this frame draws the procedural sky: the original skybox, sun and moon are hidden
const CollisionHeader* sGroundHeader = nullptr; // ground last sent (scenes can reuse the same address)
s16 sGroundScene = -1;
u16 sGroundPolys = 0;

float Channel(u8 value, float scale) {
    return std::min(value / 255.0f * scale, 1.5f);
}

void Normalize(float v[3]) {
    const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-5f) {
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    }
}

// Ground of the scene for the procedural grass: floor triangles of the static collision, grass ones marked
void UploadGround(PlayState* play) {
    const CollisionHeader* header = play->colCtx.colHeader;
    const u16 polys = header != nullptr ? header->numPolygons : 0;
    if (header == sGroundHeader && play->sceneNum == sGroundScene && polys == sGroundPolys) {
        return;
    }
    sGroundHeader = header;
    sGroundScene = play->sceneNum;
    sGroundPolys = polys;
    std::vector<float> data;
    if (header != nullptr && header->polyList != nullptr && header->vtxList != nullptr) {
        size_t grass = 0;
        uint32_t sfxCount[16] = {};
        data.reserve(header->numPolygons * 12);
        for (u16 i = 0; i < header->numPolygons; i++) {
            CollisionPoly* poly = &header->polyList[i];
            if (poly->normal.y < (s16)(0.45f * 0x7FFF)) {
                continue; // walls and ceilings
            }
            const u16 sfx = SurfaceType_GetSfx(&play->colCtx, poly, BGCHECK_SCENE);
            sfxCount[sfx & 15]++;
            const bool isGrass = sfx == kSfxGrass || sfx == kSfxTallGrass;
            grass += isGrass ? 1 : 0;
            for (int k = 0; k < 3; k++) {
                const Vec3s& v = header->vtxList[COLPOLY_VTX_INDEX(poly->vtxData[k])];
                data.push_back(v.x);
                data.push_back(v.y);
                data.push_back(v.z);
                data.push_back(isGrass ? 1.0f : 0.0f);
            }
        }
        SPDLOG_INFO("OOT Modern renderer: scene {} ground {} triangles, {} grass (sfx counts {} {} {} {} {} {} {} {} {} "
                    "{} {} {}); skybox {} disabled {} indoors {} light index {:#x}",
                    play->sceneNum, data.size() / 12, grass, sfxCount[0], sfxCount[1], sfxCount[2], sfxCount[3],
                    sfxCount[4], sfxCount[5], sfxCount[6], sfxCount[7], sfxCount[8], sfxCount[9], sfxCount[10],
                    sfxCount[11], play->skyboxId, play->envCtx.skyboxDisabled, play->envCtx.indoors,
                    play->envCtx.unk_BF);
    }
    gfx_modern_set_ground(data.data(), data.size() / 12);
}

// How much polished floors reflect in each scene (marble, ice, crystal); other interiors get a faint sheen
float FloorShine(s16 scene, bool outdoors) {
    switch (scene) {
        case SCENE_TEMPLE_OF_TIME:
            return 0.5f;
        case SCENE_ICE_CAVERN:
            return 0.45f;
        case SCENE_CHAMBER_OF_THE_SAGES:
            return 0.4f;
        case SCENE_GANONS_TOWER:
        case SCENE_INSIDE_GANONS_CASTLE:
        case SCENE_GREAT_FAIRYS_FOUNTAIN_MAGIC:
        case SCENE_GREAT_FAIRYS_FOUNTAIN_SPELLS:
        case SCENE_FAIRYS_FOUNTAIN:
            return 0.35f;
        case SCENE_WATER_TEMPLE:
            return 0.3f;
        case SCENE_CASTLE_COURTYARD_ZELDA:
        case SCENE_ZORAS_DOMAIN:
        case SCENE_ZORAS_FOUNTAIN:
            return 0.25f;
        case SCENE_FOREST_TEMPLE:
            return 0.15f;
        default:
            return outdoors ? 0.0f : 0.08f;
    }
}

void FillParams(PlayState* play, ModernSceneParams* p) {
    const EnvironmentContext& env = play->envCtx;
    const LightContext& lights = play->lightCtx;
    // Outdoors: no fixed room light, or under the normal sky (cutscenes such as the title fix the light setting of
    // an outdoor scene and must not get the room treatment: stronger occlusion, dust, light from openings)
    const bool outdoors = (!env.indoors && env.unk_BF == 0xFF) ||
                          (play->skyboxId == SKYBOX_NORMAL_SKY && !env.skyboxDisabled);

    // Key light: of the two environment lights (sun and moon outdoors) the one higher in the sky
    const LightDirectional& l1 = env.dirLight1.params.dir;
    const LightDirectional& l2 = env.dirLight2.params.dir;
    const LightDirectional& key = (l2.y > l1.y) ? l2 : l1;
    float dir[3] = { (float)key.x, (float)key.y, (float)key.z };
    if (dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2] < 1.0f) {
        dir[0] = 0.0f;
        dir[1] = 1.0f;
        dir[2] = 0.0f;
    }
    Normalize(dir);
    // The lights the characters are shaded with, as the game uses them
    const LightDirectional& other = &key == &l1 ? l2 : l1;
    int slot = 1;
    for (const LightDirectional* light : { &key, &other }) {
        float d[3] = { (float)light->x, (float)light->y, (float)light->z };
        Normalize(d);
        for (int i = 0; i < 3; i++) {
            p->gameLight[slot][i] = d[i];
            p->gameLight[slot + 1][i] = Channel(light->color[i], 1.0f);
        }
        slot += 2;
    }
    for (int i = 0; i < 3; i++) {
        p->gameLight[0][i] = Channel(lights.ambientColor[i], 1.0f);
    }
    if (outdoors && dir[1] > 0.82f) {
        // Never straight overhead: around noon the sun keeps its direction but stays about 55 degrees high, so
        // characters, trees and buildings cast readable shadows
        float horiz[2] = { dir[0], dir[2] };
        float len = std::sqrt(horiz[0] * horiz[0] + horiz[1] * horiz[1]);
        if (len < 1e-3f) {
            horiz[0] = 0.0f;
            horiz[1] = 1.0f;
            len = 1.0f;
        }
        const float y = 0.82f;
        const float h = std::sqrt(1.0f - y * y);
        dir[0] = horiz[0] / len * h;
        dir[1] = y;
        dir[2] = horiz[1] / len * h;
    }
    if (!outdoors && dir[1] < 0.6f) {
        // Rooms: the key light keeps its direction across the floor but comes from at least ~37 degrees above the
        // horizon, so characters always cast a readable shadow on the floor around them
        float horiz[2] = { dir[0], dir[2] };
        float len = std::sqrt(horiz[0] * horiz[0] + horiz[1] * horiz[1]);
        if (len < 1e-3f) {
            horiz[0] = 0.0f;
            horiz[1] = 1.0f;
            len = 1.0f;
        }
        dir[0] = horiz[0] / len * 0.8f;
        dir[1] = 0.6f;
        dir[2] = horiz[1] / len * 0.8f;
    }
    p->sunDir[0] = dir[0];
    p->sunDir[1] = dir[1];
    p->sunDir[2] = dir[2];
    p->sunDir[3] = outdoors ? 1.0f : 0.0f;

    for (int i = 0; i < 3; i++) {
        p->sunColor[i] = Channel(key.color[i], 1.0f);
        p->skyColor[i] = Channel(lights.ambientColor[i], 1.15f);
        p->groundColor[i] = Channel(lights.ambientColor[i], 0.7f);
        p->fogColor[i] = Channel(lights.fogColor[i], 1.0f);
    }
    // Shadow darkness: full sun outdoors, fainter under the moon; indoors the room's main light casts soft shadows
    // of the characters and objects (the room itself does not cast, see the renderer)
    const bool sunUp = l1.y >= l2.y;
    p->sunColor[3] = outdoors ? (sunUp ? 0.85f : 0.55f) : 0.55f;
    // Pre-rendered places (fixed or pivoting picture, the side-scrolling castle courtyard): the floor is part of the
    // picture and cannot receive real shadows, so the original round shadows stay
    const Camera* camera = play->cameraPtrs[play->activeCamera];
    if (camera != nullptr && (camera->setting == CAM_SET_PREREND_FIXED || camera->setting == CAM_SET_PREREND_PIVOT ||
                              camera->setting == CAM_SET_PREREND_SIDE_SCROLL)) {
        p->sunColor[3] = 0.0f;
    }

    const float time = play->gameplayFrames / 20.0f;
    p->eye[0] = play->view.eye.x;
    p->eye[1] = play->view.eye.y;
    p->eye[2] = play->view.eye.z;
    p->eye[3] = time;
    p->at[0] = play->view.lookAt.x;
    p->at[1] = play->view.lookAt.y;
    p->at[2] = play->view.lookAt.z;
    p->at[3] = 0.0f;
    p->up[0] = play->view.up.x;
    p->up[1] = play->view.up.y;
    p->up[2] = play->view.up.z;
    p->up[3] = 0.0f;

    const int fx = std::clamp(CVarGetInteger(CVAR_MODERN_FX_LEVEL, 0), 0, 2);
    const bool relief = CVarGetInteger(CVAR_MODERN_RENDER_RELIEF, 1) != 0;
    p->lighting[0] = outdoors ? 0.9f : 0.75f;
    // Gentler relief indoors: wall and floor textures of rooms are repeated close to the camera
    p->lighting[1] = relief ? (outdoors ? 4.0f : 3.0f) : 0.0f;
    p->lighting[2] = 0.35f;
    p->lighting[3] = 0.3f;

    static constexpr float kBloom[3] = { 0.0f, 0.18f, 0.3f };
    static constexpr float kGrade[3] = { 0.0f, 0.6f, 1.0f };
    static constexpr float kSharpen[3] = { 0.0f, 0.35f, 0.5f };
    // Subtle vignette: a strong one made dark scenes murky
    static constexpr float kVignette[3] = { 0.0f, 0.4f, 0.6f };
    // Ambient occlusion: a little stronger and wider indoors, where corners and furniture give rooms their depth
    p->post[0] = CVarGetInteger(CVAR_MODERN_RENDER_AO, 1) != 0 ? (outdoors ? 0.85f : 1.0f) : 0.0f;
    p->post[1] = kBloom[fx];
    p->post[2] = kGrade[fx];
    p->post[3] = kSharpen[fx];

    const int shadows = std::clamp(CVarGetInteger(CVAR_MODERN_RENDER_SHADOWS, 1), 0, 2);
    p->extra[0] = (float)shadows;
    p->extra[1] = kVignette[fx];
    p->extra[2] = outdoors ? 38.0f : 65.0f;
    // The occlusion fades with the fog, whose colour has no shade
    const float fogStart = lights.fogNear < 1000 ? play->view.zNear / (1.0f - lights.fogNear / 1000.0f) : 2600.0f;
    p->extra[3] = std::clamp(fogStart * 3.0f, 1.0f, 2600.0f);

    Player* player = GET_PLAYER(play);
    if (player != nullptr) {
        p->player[0] = player->actor.world.pos.x;
        p->player[1] = player->actor.world.pos.y;
        p->player[2] = player->actor.world.pos.z;
    }
    p->player[3] = 26.0f;

    float wind[2] = { (float)env.windDirection.x, (float)env.windDirection.z };
    const float windLen = std::sqrt(wind[0] * wind[0] + wind[1] * wind[1]);
    p->wind[0] = windLen > 0.5f ? wind[0] / windLen : 0.7f;
    p->wind[1] = windLen > 0.5f ? wind[1] / windLen : 0.7f;
    p->wind[2] = std::clamp(env.windSpeed / 40.0f, 0.15f, 0.6f);

    const int grass = std::clamp(CVarGetInteger(CVAR_MODERN_RENDER_GRASS, 1), 0, 2);
    p->grass[0] = (float)grass;
    p->grass[1] = 11.0f;
    p->grass[2] = grass >= 2 ? 1000.0f : 800.0f;

    // Leaves: 3D leaves on tree crowns and wind sway of the foliage (gentler indoors)
    p->foliage[0] = CVarGetInteger(CVAR_MODERN_RENDER_FOLIAGE, 1) != 0 ? 1.0f : 0.0f;
    p->foliage[1] = p->foliage[0] > 0.0f ? (outdoors ? 1.2f + p->wind[2] * 4.0f : 0.5f) : 0.0f;
    // Rounded models: almost the full curve
    p->shape[0] = CVarGetInteger(CVAR_MODERN_RENDER_ROUNDING, 1) != 0 ? 0.9f : 0.0f;
    p->debug[0] = (float)CVarGetInteger(CVAR_MODERN_RENDER_DEBUG, 0);

    // Reflections: polished floors, and the ground outdoors while it rains
    if (CVarGetInteger(CVAR_MODERN_RENDER_REFLECTIONS, 1) != 0) {
        p->reflect[0] = FloorShine(play->sceneNum, outdoors);
        p->reflect[1] = (outdoors && env.unk_EE[1] != 0) ? 0.7f : 0.0f;
    }

    // Atmosphere: light shafts from the sky and, indoors, from windows and doors; floating dust in rooms; eye
    // adaptation (dark rooms and nights open up a little, as the eye would)
    if (CVarGetInteger(CVAR_MODERN_RENDER_ATMOSPHERE, 1) != 0) {
        p->atmosphere[0] = outdoors ? (sunUp ? 0.3f : 0.16f) : 0.42f;
        p->atmosphere[1] = outdoors ? 0.0f : 1.0f;
        p->atmosphere[2] = 1.0f;
        p->atmosphere[3] = outdoors ? 2.0f : 0.62f; // indoors also relative to the room (renderer)
    }

    // Cutscenes: cinematic depth of field (stronger with Vivid effects) and a slightly deeper vignette
    if (play->csCtx.state != CS_STATE_IDLE && fx > 0) {
        p->cinema[0] = fx >= 2 ? 0.85f : 0.6f;
        p->cinema[1] = 0.0f; // autofocus on the centre of the shot
        p->extra[1] *= 1.25f;
    }

    // Flashes and fades of the story cover the world with a colour before the effects of the screen are applied. Those
    // that follow the shapes of the world go away with it, or they would draw them on the colour
    if (env.fillScreen) {
        const float seen = 1.0f - env.screenFillColor[3] / 255.0f;
        for (float* strength : { &p->post[0], &p->extra[1], &p->reflect[0], &p->reflect[1], &p->atmosphere[0],
                                 &p->cinema[0] }) {
            *strength *= seen * seen; // the colour is drawn twice, over the opaque and the translucent list
        }
    }

    // Only where the sky follows the time of day: scenes with a fixed light setting (title, cutscenes) keep their
    // original painted sky
    sProceduralSky = CVarGetInteger(CVAR_MODERN_RENDER_SKY, 1) != 0 && outdoors && env.unk_BF == 0xFF &&
                     play->skyboxId == SKYBOX_NORMAL_SKY && !env.skyboxDisabled;
    p->sky[0] = sProceduralSky ? 1.0f : 0.0f;
    p->sky[1] = play->view.fovy;
    p->sky[2] = (env.gloomySkyMode != 0 || env.unk_EE[1] != 0 || env.lightningMode != 0) ? 0.85f : 0.0f;

    float sun[3] = { env.sunPos.x, env.sunPos.y, env.sunPos.z };
    Normalize(sun);
    p->sunPos[0] = sun[0];
    p->sunPos[1] = sun[1];
    p->sunPos[2] = sun[2];

    // Water surfaces: the scene's water boxes nearest to the camera
    const CollisionHeader* header = play->colCtx.colHeader;
    struct NearBox {
        float distance;
        const WaterBox* box;
    };
    NearBox nearest[16];
    int count = 0;
    if (header != nullptr && header->waterBoxes != nullptr) {
        for (u16 i = 0; i < header->numWaterBoxes; i++) {
            const WaterBox& w = header->waterBoxes[i];
            const float cx = std::clamp(p->eye[0], (float)w.xMin, (float)(w.xMin + w.xLength));
            const float cz = std::clamp(p->eye[2], (float)w.zMin, (float)(w.zMin + w.zLength));
            const float dx = p->eye[0] - cx, dy = p->eye[1] - (float)w.ySurface, dz = p->eye[2] - cz;
            const NearBox entry = { dx * dx + dy * dy + dz * dz, &w };
            if (count < 16) {
                nearest[count++] = entry;
            } else {
                NearBox* farthest = std::max_element(nearest, nearest + count, [](const NearBox& a, const NearBox& b) {
                    return a.distance < b.distance;
                });
                if (entry.distance < farthest->distance) {
                    *farthest = entry;
                }
            }
        }
    }
    for (int i = 0; i < count; i++) {
        const WaterBox& w = *nearest[i].box;
        p->water[i][0] = (float)w.xMin;
        p->water[i][1] = (float)w.zMin;
        p->water[i][2] = (float)(w.xMin + w.xLength);
        p->water[i][3] = (float)(w.zMin + w.zLength);
        p->waterY[i / 4][i % 4] = (float)w.ySurface;
    }
    p->waterInfo[0] = (float)count;

    // Point lights of the scene near the camera (torches, fires, lamps): the renderer lights the pre-lit world
    // with them; characters already receive them from the game
    struct NearLight {
        float distance;
        const LightPoint* light;
    };
    NearLight nearLights[8];
    int lightCount = 0;
    for (const LightNode* node = lights.listHead; node != nullptr; node = node->next) {
        const LightInfo* info = node->info;
        if (info == nullptr || info->type == LIGHT_DIRECTIONAL) {
            continue;
        }
        const LightPoint& lp = info->params.point;
        if (lp.radius <= 0 || (lp.color[0] | lp.color[1] | lp.color[2]) == 0) {
            continue;
        }
        const float dx = lp.x - p->eye[0], dy = lp.y - p->eye[1], dz = lp.z - p->eye[2];
        const NearLight entry = { dx * dx + dy * dy + dz * dz, &lp };
        if (lightCount < 8) {
            nearLights[lightCount++] = entry;
        } else {
            NearLight* farthest = std::max_element(
                nearLights, nearLights + lightCount, [](const NearLight& a, const NearLight& b) { return a.distance < b.distance; });
            if (entry.distance < farthest->distance) {
                *farthest = entry;
            }
        }
    }
    for (int i = 0; i < lightCount; i++) {
        const LightPoint& lp = *nearLights[i].light;
        p->pointPos[i][0] = (float)lp.x;
        p->pointPos[i][1] = (float)lp.y;
        p->pointPos[i][2] = (float)lp.z;
        p->pointPos[i][3] = (float)lp.radius;
        u8 color[3];
        ModernRender_LightColor(lp.color, color);
        for (int c = 0; c < 3; c++) {
            p->pointColor[i][c] = color[c] / 255.0f;
        }
    }
    p->pointInfo[0] = (float)lightCount;

    // Same conditions the renderer uses to draw the shadow map
    sRealShadows = shadows > 0 && p->sunDir[1] > 0.08f && p->sunColor[3] > 0.0f;

    // The lighting each room gets, once per room and camera setting (QA)
    static s16 sLoggedScene = -1;
    static s8 sLoggedRoom = -1;
    static s16 sLoggedCamera = -1;
    const s16 cameraSetting = camera != nullptr ? camera->setting : -1;
    if (play->sceneNum != sLoggedScene || play->roomCtx.curRoom.num != sLoggedRoom || cameraSetting != sLoggedCamera) {
        sLoggedScene = play->sceneNum;
        sLoggedRoom = play->roomCtx.curRoom.num;
        sLoggedCamera = cameraSetting;
        const MeshHeader* shape = play->roomCtx.curRoom.meshHeader;
        SPDLOG_INFO("OOT Modern renderer: scene {} room {} {}, key light ({:.2f} {:.2f} {:.2f}) colour ({:.2f} {:.2f} "
                    "{:.2f}), ambient ({:.2f} {:.2f} {:.2f}), real shadows {}, camera setting {:#x}, room shape {}",
                    play->sceneNum, play->roomCtx.curRoom.num, outdoors ? "outdoors" : "indoors", p->sunDir[0],
                    p->sunDir[1], p->sunDir[2], p->sunColor[0], p->sunColor[1], p->sunColor[2], p->skyColor[0],
                    p->skyColor[1], p->skyColor[2], sRealShadows ? 1 : 0, cameraSetting,
                    shape != nullptr ? shape->base.type : -1);
    }
}

// QA: the view of this frame looks at a character from close up. Portrait.Who: 1 the player, 2 the nearest character or
// creature, 3 the next one...; .Turn: degrees around it from its front; .Close: distance in units (0: the whole body)
void PortraitView(PlayState* play) {
    const int wanted = CVarGetInteger(CVAR_MODERN("Render.Portrait.Who"), 0);
    Player* player = GET_PLAYER(play);
    if (wanted <= 0 || player == nullptr) {
        return;
    }
    const Actor* actor = &player->actor;
    if (wanted > 1) {
        std::vector<const Actor*> others;
        for (const int category : { ACTORCAT_NPC, ACTORCAT_ENEMY, ACTORCAT_BOSS }) {
            for (const Actor* a = play->actorCtx.actorLists[category].head; a != nullptr; a = a->next) {
                if (a->draw != nullptr) {
                    others.push_back(a);
                }
            }
        }
        if (others.empty()) {
            return;
        }
        std::sort(others.begin(), others.end(),
                  [](const Actor* a, const Actor* b) { return a->xyzDistToPlayerSq < b->xyzDistToPlayerSq; });
        actor = others[std::min<size_t>(wanted - 2, others.size() - 1)];
    }
    const float close = (float)CVarGetInteger(CVAR_MODERN("Render.Portrait.Close"), 0);
    const float turn = CVarGetInteger(CVAR_MODERN("Render.Portrait.Turn"), 20) * (float)M_PI / 180.0f;
    const float yaw = actor->shape.rot.y * (float)M_PI / 32768.0f + turn;
    const float height = std::max(actor->focus.pos.y - actor->world.pos.y, 20.0f);
    const float distance = close > 0.0f ? close : height * 1.6f;
    View& view = play->view;
    view.lookAt = actor->focus.pos;
    if (close <= 0.0f) {
        view.lookAt.y = actor->world.pos.y + height * 0.55f;
    }
    view.eye.x = view.lookAt.x + std::sin(yaw) * distance;
    view.eye.y = view.lookAt.y + distance * 0.08f;
    view.eye.z = view.lookAt.z + std::cos(yaw) * distance;
    view.up = { 0.0f, 1.0f, 0.0f };
    static const Actor* sLogged = nullptr;
    if (sLogged != actor) {
        sLogged = actor;
        SPDLOG_INFO("OOT Modern renderer: portrait of actor {:#x} params {:#x} at {:.0f} {:.0f} {:.0f}", actor->id,
                    (u16)actor->params, actor->world.pos.x, actor->world.pos.y, actor->world.pos.z);
    }
}

void OnPlayDrawBegin() {
    sWorldOpen = false;
    sRealShadows = false;
    sProceduralSky = false;
    PlayState* play = gPlayState;
    // Paused (frozen background) or a transition drawn instead of the world: no world pass
    if (play == nullptr || R_PAUSE_MENU_MODE > 1 || gTrnsnUnkState == 3 || !IsSupported()) {
        return;
    }
    UploadGround(play);
    PortraitView(play);
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    auto* params = static_cast<ModernSceneParams*>(Graph_Alloc(gfxCtx, sizeof(ModernSceneParams)));
    *params = {};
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
    // The opaque list runs before the translucent one: grass goes after opaque geometry, effects after everything
    Gfx* gfx = gfxCtx->polyOpa.p;
    gSPModernWorldOpaqueEnd(gfx++);
    gfxCtx->polyOpa.p = gfx;
    gfx = gfxCtx->polyXlu.p;
    gSPModernWorldEnd(gfx++);
    gfxCtx->polyXlu.p = gfx;
}

void RegisterModernRender() {
    sOn = CVarGetInteger(CVAR_MODERN_RENDER_LIGHTING, 0) != 0;
    if (!sOn) {
        sGroundHeader = nullptr;
        sGroundScene = -1;
    }
    COND_HOOK(OnPlayDrawBegin, sOn, OnPlayDrawBegin);
    COND_HOOK(OnPlayDrawEnd, sOn, OnPlayDrawEnd);
    COND_VB_SHOULD(VB_DRAW_ACTOR_SHADOW, sOn, {
        if (sRealShadows) {
            *should = false;
        }
    });
    COND_VB_SHOULD(VB_DRAW_SKYBOX, sOn, {
        PlayState* play = va_arg(args, PlayState*);
        if (sProceduralSky && play->skyboxId == SKYBOX_NORMAL_SKY) {
            *should = false;
            // Play_Draw still rotates the skybox matrix when a camera refreshes the view (ocarina, items shown,
            // some conversations, crawlspaces): SkyboxDraw_Draw allocates it every frame and is skipped here, so it
            // must point to this frame's memory or the game writes through a null/stale pointer and crashes
            sSkyboxDrawMatrix = static_cast<Mtx*>(Graph_Alloc(play->state.gfxCtx, sizeof(Mtx)));
        }
    });
    COND_VB_SHOULD(VB_DRAW_SUN_AND_MOON, sOn, {
        if (sProceduralSky) {
            *should = false;
        }
    });
}

void RegisterTextureQuality() {
    gfx_modern_set_texture_quality(CVarGetInteger(CVAR_MODERN_RENDER_TEXTURES, 0) != 0 ? 1 : 0);
}

static RegisterShipInitFunc initRender(RegisterModernRender, { CVAR_MODERN_RENDER_LIGHTING });
void RegisterHdPictures() {
    sHdPictures = 0;
    if (CVarGetInteger(CVAR_MODERN_RENDER_HD, 1) != 0) {
        sHdPictures = gfx_modern_open_hd_pictures(Ship::Context::LocateFileAcrossAppDirs(kHdPicturesFile).c_str());
    } else {
        gfx_modern_open_hd_pictures(nullptr);
    }
}

void RegisterPictureCollector() {
    if (CVarGetInteger(CVAR_MODERN_RENDER_COLLECT, 0) != 0) {
        gfx_modern_collect_pictures(Ship::Context::GetPathRelativeToAppDirectory("hd-missing.bin").c_str());
    } else {
        gfx_modern_collect_pictures(nullptr);
    }
}

static RegisterShipInitFunc initTextures(RegisterTextureQuality, { CVAR_MODERN_RENDER_TEXTURES });
static RegisterShipInitFunc initHdPictures(RegisterHdPictures, { CVAR_MODERN_RENDER_HD });
static RegisterShipInitFunc initCollector(RegisterPictureCollector, { CVAR_MODERN_RENDER_COLLECT });

} // namespace

size_t HdPictureCount() {
    return sHdPictures;
}

bool IsSupported() {
    return gfx_modern_supported();
}

bool IsActive() {
    return CVarGetInteger(CVAR_MODERN_RENDER_LIGHTING, 0) != 0 && IsSupported();
}

} // namespace Modern::Render
