# Architecture map — verified on Shipwright 9.3.0 (branch `oot-modern`), 2026-10-10

Paths are relative to `Shipwright/` unless stated. Every symbol below was read in the
checkout; nothing is assumed. OOT Modern code lives in the port layer and talks to the
decompiled game only through existing hooks plus three new vanilla-behavior hooks.

## Build and packaging
| Concern | Where | Notes |
| --- | --- | --- |
| Root project, vcpkg bootstrap | `CMakeLists.txt`, `CMake/automate-vcpkg.cmake` | vcpkg cloned into `build/x64/vcpkg`, triplet `x64-windows-static` (zlib, bzip2, libzip, libpng, sdl2, sdl2-net, glew, glfw3, nlohmann-json, tinyxml2, spdlog, ogg/vorbis/opus). |
| CVar prefixes | `CMake/soh-cvars.cmake`, `libultraship/cmake/cvars.cmake` | Compile definitions (`CVAR_PREFIX_SETTING="gSettings"`, `CVAR_LOW_RES_MODE="gLowResMode"`, ...). Changing them rebuilds everything. |
| Game sources | `soh/CMakeLists.txt` | `file(GLOB_RECURSE ... CONFIGURE_DEPENDS "soh/*.cpp" ...)`: new files under `soh/soh/` are picked up automatically. Most files are **not** built with `/utf-8` (keep new sources ASCII or escape UTF-8). |
| Executable | `CMake/DefaultCXX.cmake` | Output is `x64/<Config>/soh.exe` inside the source tree, not `build/x64`. |
| `soh.o2r` | target `GenerateSohOtr` (part of ALL) | `build/x64/soh/soh.o2r`, also copied to `Shipwright/soh.o2r`. |
| `oot.o2r` | target `ExtractAssets` (`soh-torch`, `SOH_ROM_PATH`) | `build/x64/soh/oot.o2r`; depends on soh-torch + GenerateSohOtr only. `ExtractAssetHeaders` is intentionally unavailable. |
| Post-build | `soh/CMakeLists.txt` | Copies `soh/assets/yml` (~20k files) to `x64/<Config>/assets`. |

## Runtime data (Windows)
- `Ship::Context::GetAppDirectoryPath()` (`libultraship/src/ship/Context.cpp`) returns `"."`
  on Windows (portable build): config `shipofharkinian.json`, `Save/`, `logs/` are written in the
  working directory. `scripts/run.ps1` uses `OOT-Modern/runtime/` and backs up `Save/` first.
- Archives are found with `Context::LocateFileAcrossAppDirs` (working dir, then exe dir).
- Saves: `SaveManager` (`soh/soh/SaveManager.cpp`): `Save/file<N>.sav` (JSON), `Save/global.sav`,
  `WriteFileSafely`, hooks `OnSaveFile` / `OnLoadFile`. OOT Modern does not touch the save format.

## GUI layer
| Concern | Where / symbols |
| --- | --- |
| Frame order | `Ship::Gui::StartDraw` → `DrawMenu()` (menu bar, `GetMenu()`, every `GuiWindow::Draw`) → `CalculateGameViewport()`; game renders; `EndDraw` → `Fast3dGui::DrawGame()` ("Main Game" window docked in `main_dock`, `GameOverlay`) → `Render`. (`libultraship/src/ship/window/gui/Gui.cpp`) |
| Game image placement | `Fast3dGui::CalculateGameViewport`, `Fast3dGui::DrawGame` (`libultraship/src/fast/Fast3dGui.cpp`): N64 mode (`gLowResMode`=1) pillarboxes 4:3; Advanced Resolution may letter/pillarbox or integer-scale (`GetIntegerScaleFactor` is private). |
| Game textures in ImGui | `Fast3dGui::LoadGuiTexture(name, path, palette, tint)` / `GetTextureByName`; item icons registered in `RegisterImGuiItemIcons()` (`soh/soh/SohGui/ImGuiUtils.cpp`). |
| GuiWindow registration | `SohGui::SetupGuiElements()` (`soh/soh/SohGui/SohGui.cpp`); `Ship::GuiWindow` (`libultraship/include/ship/window/gui/GuiWindow.h`). |
| Overlay analogue | `Notification::Window` (`soh/soh/Notification/Notification.cpp`): `Draw()` override, own `ImGui::Begin` with `NoInputs`. |
| Port menu | `SohGui::SohMenu` (`SohMenu.cpp`, `SohMenuSettings.cpp`, `SohMenuEnhancements.cpp`, ...): `AddMenuEntry`, `AddSidebarEntry(section, sidebar, columns)`, `AddWidget(path, name, type)` returning a `WidgetInfo` builder (`MenuTypes.h`: `.CVar`, `.Options`, `.PreFunc` (runs every frame before drawing), `.Callback`, `.RaceDisable`). Drawn by `Menu::MenuDrawItem` (`Menu.cpp`). |
| Widgets | `UIWidgets::CVarCheckbox/CVarCombobox/CVarSliderFloat` (`UIWidgets.cpp`) save via `SaveConsoleVariablesNextFrame()` and call `ShipInit::Init(cvar)`. |
| Modal | `SohModalWindow::RegisterPopup` (`SohModals.h`). |
| Fonts | `OTRGlobals::fontStandard/Larger/Largest` (Montserrat 16/20/24 px, Latin-1), `fontMono*` (`soh/soh/OTRGlobals.cpp`). |

## Configuration and init
- CVar API: `libultraship/bridge/consolevariablebridge.h` (`CVarGetInteger/Float/Color24`,
  `CVarSet*`, `CVarClear`, `CVarSave`). Macros in `soh/soh/cvar_prefixes.h` (`CVAR_SETTING(...)`).
- `ShipInit` (`soh/soh/ShipInit.hpp`): `static RegisterShipInitFunc f(fn, { cvars })` runs `fn`
  at boot and whenever a listed CVar is changed through UIWidgets.

## Hooks into the game
- `GameInteractor` (`soh/soh/Enhancements/game-interactor/GameInteractor.h`,
  `GameInteractor_HookTable.h`): `OnPlayDrawBegin/End`, `OnPlayDestroy`, `OnGameFrameUpdate`,
  `OnSetDoAction`, `OnInterfaceUpdate`, `OnKaleidoscopeUpdate`, ... Macros `COND_HOOK`,
  `COND_VB_SHOULD`.
- Vanilla behavior: decomp calls `GameInteractor_Should(VB_x, default)`; enum and argument docs
  in `vanilla-behavior/GIVanillaBehavior.h`. Existing HUD ones: `VB_RENDER_RUPEE_COUNTER`,
  `VB_RENDER_KEY_COUNTER`. Added by OOT Modern (default `true`, Classic unchanged):
  `VB_RENDER_LIFE_METER`, `VB_RENDER_MAGIC_METER`, `VB_RENDER_DO_ACTION_LABEL` (Interface_Draw),
  `VB_RENDER_ITEM_BUTTONS` (B/A/C/D-pad cluster + pause equip animation, clipped by scissor),
  `VB_RENDER_TITLE_PRESS_START` (EnMag), `VB_DRAW_FILE_SELECT_MENU` (file select windows),
  `VB_DRAW_KALEIDO_PAGES` (pause pages clipped, info panel and "GAME OVER" text skipped),
  `VB_RENDER_MESSAGE_BOX` (Message_DrawTextBox; the handler may append its own background via `Gfx**`).

## Original HUD
| Element | Symbols / data owners |
| --- | --- |
| Entry | `Interface_Draw` (`soh/src/code/z_parameter.c`), called by `Play_DrawOverlayElements` (`soh/src/code/z_play.c`) after `KaleidoScopeCall_Draw` and before `Message_Draw`; scene transitions/fades are drawn earlier, so the HUD sits above fades. Skipped entirely by `GameInteractor_NoUIActive()`. |
| Visibility | `InterfaceContext` alphas (`soh/include/z64.h`): `healthAlpha`, `magicAlpha` (also rupees/keys), `aAlpha`, `bAlpha`, `cLeft/cDown/cRightAlpha`, `startAlpha`; driven by `Interface_ChangeHudVisibilityMode` / `Interface_Update`. Enhancement `MinimalUI` gates via `fullUi`. |
| Hearts | `HealthMeter_Draw` / `HealthMeter_Update` / `HealthMeter_IsCritical` (`soh/src/code/z_lifemeter.c`); `gSaveContext.health`, `healthCapacity` (0x10 per heart), `isDoubleDefenseAcquired`; cosmetics `gCosmetics.Consumable.Hearts*`. |
| Magic | `Interface_DrawMagicBar` (draws only if `gSaveContext.magicLevel != 0`), `magic`, `magicCapacity`, `magicState` (`MAGIC_STATE_*`, `z64save.h`), `magicTarget`; infinite magic `RAND_INF_HAS_INFINITE_MAGIC_METER`. |
| Rupees / keys | Inline in `Interface_Draw`; `gSaveContext.rupees`, `CUR_CAPACITY(UPG_WALLET)`, `inventory.dungeonKeys[mapIndex]`, dungeon scene list. |
| Buttons / A label | `Interface_DrawItemButtons`, `Interface_DrawActionButton`, `Interface_DrawActionLabel`; do-action from `Interface_SetDoAction` → `interfaceCtx.unk_1F0` (`DoAction` enum in `z64.h`); positions `R_A_BTN_X/Y`, `R_ITEM_BTN_X/Y/WIDTH(i)` (`soh/include/regs.h`). |
| Minimap | `Minimap_Draw` (kept Classic). In Modern mode with "Hud.UltrawideFull" off it moves into the central 16:9 area with the rest of the HUD (`ModernHud_MinimapMargin`, called by `z_map_exp.c` for the map and its arrows and by `z_map_mark.c` for the chests and the boss). |
| Coordinates | `OTRGetDimensionFromLeftEdge/RightEdge` (`soh/soh/OTRGlobals.cpp`) extend the 320x240 space to the window aspect; declared for C only in `OTRGlobals.h`. Cosmetic positions `gCosmetics.HUD.<Elem>.PosType` (`cosmeticsTypes.h`). |

## Pause / inventory / game over (kaleido)
`soh/src/overlays/misc/ovl_kaleido_scope/` (`z_kaleido_scope_PAL.c`, `z_kaleido_item.c`,
`z_kaleido_equipment.c`, `z_kaleido_collect.c`, `z_kaleido_map_PAL.c`, `z_lmap_mark*.c`),
`KaleidoScopeCall_Draw`, `play->pauseCtx` (`PauseContext`, `z64.h`).
- States (`KaleidoScope_Update`): 4/5 opening (alpha ramps), 6 open, 7 save prompt (`unk_1EC`:
  0 rotate in, 1 choose, 4 saved, 2/5 close, 3/6 rotate back; `unk_204` -314 to -628), 0xB-0xD
  "GAME OVER", 0xE save?, 0xF saved, 0x10 continue?, 0x11 fade (`interfaceCtx.unk_244`), 0x12 closing.
- Page switch: `unk_1E4 == 1`, `unk_1EA` 0..64 over 16 frames, destination
  `D_8082ABEC[mode]` (even mode = R/next page), `pageIndex` changes at the end.
- Cursor/selection lives in the draw functions: `cursorPoint/cursorX/cursorY/cursorSpecialPos`,
  `cursorItem/cursorSlot`, `promptChoice` (0 yes, 4 no). Quest page song demo: `unk_1E4` 8 notes
  shown, 9/2 playback, 4/5 player's turn, 6 result; `ocarinaStaff->pos/state`,
  `gOcarinaSongItemMap`, `gOcarinaSongButtons`. Layout tables (`D_8082B138/198` quest points,
  `D_8082AEC0/AF78` + `D_8082AAEC/AB2C` world map quads) are reused by the Modern pages so stick
  navigation matches the screen.
- Maps: world map `gWorldMapImageTex` (CI8) + `gWorldMapImageTLUT`, clouds by
  `gSaveContext.worldMapAreaData`, points `pauseCtx->worldMapPoints[12]`, current area
  `gSaveContext.worldMapArea`; dungeon floor maps `interfaceCtx->mapSegmentName[2]` (CI4 48x85)
  with `interfaceCtx->mapPalette` (visited rooms 0x02BF, outlines 0x0001 with the map), floors
  `gMapData->floorID`, Link's floor `VREG(30)`, chest/boss marks `gPauseMapMarkDataTable[R_MAP_TEX_INDEX >> 1]`.
- Clipping: `KaleidoScope_SetView` applies a view, which resets the scissor, so the zero-size scissor
  is set after it. `Player_DrawPause` renders through `WORK_DISP` and does not affect it.

## Messages and title cards
- Text boxes: `Message_DrawTextBox` (`soh/src/code/z_message_PAL.c`) draws the background from
  `msgCtx->textboxSegment` (I4/IA4 128x64, mirrored) at `R_TEXTBOX_X/Y/WIDTH/HEIGHT` with
  `textboxColorAlphaCurrent/Target`; types `TEXTBOX_TYPE_*` (`message_data_textbox_types.h`). The
  text, choices and icons are drawn afterwards by `Message_DrawMain`.
- Off-screen framebuffers (`gfx_create_framebuffer(w, h, nativeW, nativeH, resize)`): `w`/`h` are also the
  coordinate space while drawing into them (`HALF_SCREEN_WIDTH` uses them), so a reduced buffer is created as
  320x240 with a larger native size. Fast3D blends only with source alpha (no additive mode).
- Raw RGBA textures in memory can be used directly by Fast3D (any non-`__OTR__` address), but one
  LoadBlock carries at most 4096 texels (64x64 RGBA32).
- Place names: `TitleCard_InitPlaceName` / `TitleCard_Draw` (`soh/src/code/z_actor.c`),
  `play->actorCtx.titleCtx` (IA8 texture centred on `x,y`, `alpha`); triggered from `Player_Init`
  only for entrances with `ENTRANCE_INFO_DISPLAY_TITLE_CARD_FLAG` and `respawnFlag == 0` (so the
  QA warp boot never shows one; the debug warp screen does).

## Modern renderer (libultraship, Direct3D 11) — 2026-10-13
libultraship is a submodule: its changes live on its own local branch `oot-modern`.
| Concern | Where / how |
| --- | --- |
| World pass | New opcode `G_MODERN` (0x4b, `include/fast/lus_gbi.h`, macros `gSPModernWorldBegin/OpaqueEnd/End` in `include/libultraship/libultra/gbi.h`), data `ModernSceneParams` (`include/fast/modern_render.h`). The game emits Begin at the start of `POLY_OPA` (`OnPlayDrawBegin`), OpaqueEnd at the end of `POLY_OPA` and End at the end of `POLY_XLU` (`OnPlayDrawEnd`), so overlay/HUD/menus run after it. `Interpreter::Run` closes a pass the list left open. |
| World space | OoT multiplies the camera into the projection (`View_Apply`: `G_MTX_MUL \| G_MTX_PROJECTION`), so the RSP modelview stack is model→world. `Interpreter::GfxSpVertex` stores world position and (lit vertices) world normal in `LoadedVertex`; `GfxSpTri1` flags perspective, depth-tested, non-rect triangles with `SHADER_OPT_MODERN` (bit 40) and appends 6 floats per vertex. The shader id field is now `0xFFFF << 17` (it was `-1 << 17`, which filled the high bits). |
| Shader | `src/fast/shaders/directx/default.shader.hlsl` (`o_modern`): face normal from `ddx/ddy` of the world position, vertex normal for lit geometry, relief from texture-0 luminance (surface-gradient bump), sun/sky lighting relative to an average (pre-lit) or to the vertex lighting (lit), two-cascade shadow lookup, specular, rim; water on translucent surfaces lying on a water box. Packaged in `soh.o2r` (target `GenerateSohOtr`): shader-only changes need just that target. The DX11 shader cache key is now 64-bit (it dropped the option bits above 32). |
| Backend | `src/fast/backends/gfx_direct3d11_modern.cpp`: shadow atlas (2 cascades, 1024/2048 each) drawn from the previous pass's opaque triangles (captured before clip rejection, one frame of latency), then the see-through ones (crowns, fences, gates: `ModernCutouts`, one draw per texture) with the outline of their texture (`VSCutout`/`PSCutout`); sky (full-screen); grass (top-down height/grass map from `gfx_modern_set_ground`, instanced blades coloured from a copy of the frame); post (AO half-res with depth-aware blur, bloom chain R16F, contrast-adaptive sharpening, grading, vignette). Mipmaps (alpha-weighted) and 16x anisotropic sampling in `UploadTexture`/`SetSamplerParameters` when texture quality is on (3-point filtering is then replaced by trilinear). Other backends keep the `GfxRenderingAPI` defaults (`ModernSupported() == false`). |
| Game side | `soh/soh/Enhancements/Modern/ModernRender.cpp`: key light from `envCtx.dirLight1/2` (sun elevation capped at ~55°), ambient/fog from `lightCtx`, camera from `play->view`, wind from `envCtx`, ground from `colCtx.colHeader` floor polygons (grass = floor sfx 6/8), nearest 16 water boxes. Hooks: `VB_DRAW_ACTOR_SHADOW` (round shadows hidden while real shadows are drawn), `VB_DRAW_SKYBOX` and `VB_DRAW_SUN_AND_MOON` (skipped while the dynamic sky replaces `SKYBOX_NORMAL_SKY` outdoors). Kokiri Forest-like scenes (`skyboxId` 29) draw their sky as room geometry and keep it. |
| GPU | `soh/soh/OTRGlobals.cpp` exports `NvOptimusEnablement` / `AmdPowerXpressRequestHighPerformance`: on this laptop the game moved from the Intel UHD (94% busy) to the RTX 4070 (27% with every option at 1080p, MSAA 4x). |
| Materials (2026-10-15, 2026-12-26) | `UploadTexture` classifies textures with see-through parts (green / grey / olive, `TextureData::modern_class`); grey and olive count only for textures shaped like a crown (less than 62% solid, few half tones): rock walls are often drawn in cut-out mode too. `GfxSpTri1` writes a per-vertex material in `MODERNNRM.w`: 1 leaves, 3 probable leaves (confirmed in the shader by the drawn colour; they do not sway), 5 falling water (scrolling textures), 7 has its own light, +16 for characters and objects (model matrix scale below 0.5: actors are drawn at ~0.01). Own light = blended actor geometry the game does not light (flames, fairies, sparkles, magic, smoke), blended pictures of any size turned towards the camera (puffs of dust and smoke, splashes, explosions: the local Z axis of the model matrix runs along the view) and the painted sky of the castle courtyard (texture class 16, two textures of the whole game): the shader leaves its colour alone. Reflection-mapped surfaces (`G_TEXTURE_GEN`) and blended parts of objects (gems, bottles) are never leaves: the wind would tear them apart. Many rooms are drawn with `G_LIGHTING` (vertex normals), so "lit" is not "character". |
| Normals | The face normal comes from `ddx`/`ddy` of the position. `MODERNPOS` leaves the vertex shader relative to the camera (`worldPos - m_eye`, `ModernCB` is bound to both stages), so that the differences stay exact close to the camera. On scenery a vertex normal that points to the hidden side (inside-out models, surfaces seen from behind) is mirrored by the face little by little: a sudden turn draws an edge in the middle of a triangle. Characters and objects keep the game's normal: their colours already carry the light the game gave them with it, and shadows only take that light away; the rim light uses the absolute angle with the view. |
| Foliage | Leaves sway in the vertex shader (view rows in `cbuffer ModernViewCB : register(b4)`, set by `ModernSetView` when the first world triangle captures the view), get wrap/through light, cast shadows (added to the casters), and green crowns of the previous pass get instanced leaf cards at `OpaqueEnd` (`kLeafShader`, colour sampled from the frame). QA: `gSettings.Modern.Render.Debug` 1 tints leaves (pink/orange) and rejected candidates (cyan); 2 shows texture magnification/roughness/detail. |
| Lights, reflections, textures | 8 nearest point lights (`lightCtx` list) light pre-lit scenery per pixel; indoor key-light shadows; screen-space reflections at half resolution on floors of polished scenes (per-scene shine table in `ModernRender.cpp`) and on wet ground in rain; magnified textures use Catmull-Rom sampling plus procedural fine detail (relief and shade) on rough scenery. |
| Light around flames and fairies (2026-12-26) | `Lights_DrawGlow` (`z_lights.c`) loads the texture of `ModernRender_SoftGlow` (`ModernRender.cpp`): same half disc as the original, but fading from its centre; the original texture and strength stay when Modern lighting is off. The game gives its torches a pure yellow light, which looks green on stone: `ModernRender_LightColor` warms it, for the halo and for what the torch lights. |
| Fog and screen effects (2026-12-26) | The flashes and fades of the story are a colour laid over the world (`envCtx.fillScreen`, `Environment_FillScreen`), before the screen effects: `FillParams` lowers occlusion, bloom, shafts, reflections and depth of field by how much of the scene the colour hides, or they would draw the shapes behind it. Occlusion also ends where the fog begins to cover the scene (`extra[3]` from `lightCtx.fogNear`). Light shafts outdoors skip what is closer than ~3 m (items held up to the camera) and take the rest of the way as its average. |
| Item buttons of the HUD (2026-12-26) | `ModernHud.cpp`: `VB_RENDER_ITEM_BUTTONS` returns false and `ReadItems` copies what the original buttons would show (items, counters with the rules of `Interface_DrawAmmoCount`, label on B, Navi calling), `DrawItemButtons` draws it. B moves next to C-Left; the A disc is gone, the prompt below replaces it. The original drawing stays in the pages of the pause and of the defeat (states 4-7 and 0xB-0x12, not in the frames before and after them), with N64 prompts, with items on the D-pad and when the cosmetics editor moves a button (`ModernItemsWanted`). Icons: `Pause::detail::ItemIconTexture`, the original ones rebuilt at 4x, or those of a texture pack. |
| Clock, archery score, carrots (2026-12-26) | `Interface_Draw` asks `ModernHud_Timer` and `ModernHud_ArcheryScore` (`ModernHud.h`) before drawing its own, the carrots use `VB_DRAW_EPONA_BOOST_CARROTS`. The clock follows the way of the original one (`timerX`) but stops below the Modern hearts and magic. The original drawing stays when the cosmetics editor moves one of them. |
| Sign of the text boxes (2026-12-26) | `Message_DrawTextboxIcon` (`z_message_PAL.c`) asks `ModernDialogue_Marker` first: the overlay draws the real button with a triangle (more text) or a diamond (last box), or the arrow beside the chosen answer. |
| Shadow of a surface on itself (2026-12-26) | The map cannot tell the lit side of a thin or steep surface from the other: `ModernShadow` multiplies by the angle between the flat face and the light, compares the samples around a point with the plane of the surface (`ModernShadowSlope`), and lets light through leaves and falling water (`thin`). Characters use `ModernActorShadow`: smooth normals and a point moved out towards the light, or the shadow would draw the triangles of the model. |
| QA (fast tours, 2026-12-26) | `scripts/qa/qa_remote.py` keeps one game open and drives it through SoH's own remote interface ("Sail"): `tour`, `variants` (same view with different options), `boot`/`cmd`/`stop`. `scripts/qa/try_shaders.py` puts the shaders of the working copy into a test copy of the game (`QA_EXE`) without linking; `scripts/qa/check_shaders.py` compiles them in seconds. |
| QA | `scripts/qa/qa_tour.py` boots any place of the "better" debug warp list (`gGeneral.BetterDebugWarpScreen*` CVars + A) and walks Link around; `scripts/qa/qa_sheet.py` builds contact sheets. |
| Atmosphere (2026-10-17) | CVar `gSettings.Modern.Render.Atmosphere` → `ModernSceneParams.atmosphere` (x light shafts, y dust, z eye adaptation, w shaft threshold). Post pass: 2x1 exposure target (`PSExposure`: average brightness, centre and share of bright openings), radial-blur light shafts (`PSShafts`; indoors from the bright-opening centre, outdoors from the projected sun; `PSComposite` averages four samples of them, which hides the grain, and adds only about a third of them to what is near the camera), instanced dust specks lit through the shadow map (`kDustShader`, drawn at `OpaqueEnd`, rooms only), exposure curve before grading. |
| 2D pictures rebuilt at 4x (2026-10-17) | With texture quality on, `UploadTextureUi` (interpreter.cpp) rebuilds some 2D pictures before upload: edge-directed 2x twice (DCCI) + edge steepening, or Catmull-Rom for lettering under 32 texels. Title pictures: between `gSPModernUiUpscale(on/off)` (`soh/.../Modern/ModernGbi.h`, G_MODERN sub-command 4) in `z_en_mag.c`; the logo body is made opaque with its over-black colour (the N64 drew it over a dark screen). GUI pictures (item icons, carrots, maps: `gfx_modern_upscale_picture`, called by `Upload` in `ModernPauseMap.cpp`) have their own mode that keeps the transparency; the few icons with all-or-nothing transparency get a round outline from `SoftenOutline`. Pre-rendered rooms: `Gfxs2dexBgCopy/Bg1cyc` (JPEG pictures, edge-preserving denoise, directions only on strong edges). Cached like any texture (~30 ms logo, ~90 ms per 320x240 room picture, multi-threaded). Note: shops and many village rooms are such a picture with a fixed camera (`CAM_SET_PREREND_FIXED`); in 16:9 SoH shows the room's low-poly shell (drawn without depth) beside it. |
| Pictures redrawn at 4x (2026-12-28) | `scripts/hd/build_hd.py` reads the textures of `oot.o2r` as the game decodes them (`hd_assets.py`: formats, palettes and wrapping taken from the display lists), redraws them with two Real-ESRGAN networks run in numpy (`hd_net.py`, `hd_redraw.py`: one share of each network per kind of picture, edges wrapped, mirrored or clamped like in the game) and writes `runtime/oot-modern-hd.bin`: header `OMHD0001`, sorted table of 32 bytes per picture, zlib streams. The game never looks for a name: `UploadTextureUi` hashes the decoded picture (`Fast::HdHash`, the same as `picture_hash` in Python) and asks `HdLoad` (`hd_textures.cpp`); without an answer the original goes on as before. `UploadTextureHd` keeps the original size for texture coordinates and for the recognition of leaves and sky. Redrawn pictures are always smoothed, also where the game asks for hard texels (`TextureCacheValue::redrawn`). CVars: `gSettings.Modern.Render.HdPictures` (on), `...CollectPictures` (writes what was shown and is not in the file to `hd-missing.bin`, for `build_hd.py --collected`). Dungeon maps change palette while they are shown: `gSPModernUiUpscale(3)` around them rebuilds them live. Pictures whose palette is chosen by code are listed in `scripts/hd/palettes.txt` (picture and palette names, found by playing); painted rooms use the palette with their own name; the plain border hidden around skies and rooms is left out before drawing (`without_frame`), or it would bleed into the seams. Reading them happens once, on entering a place; the log says how many and how long when it takes more than 25 ms. |
| Places redrawn at 8x and 16x (2026-12-30) | `Archive.density` follows the display lists of the places (points, texture scale, tile shifts, second texture only where the combiner uses it) and gives each picture its texels per unit of the world, over half of the surface it covers; `hd_redraw.times`: 16x under 0.13, 8x under 0.3, at most 64x64 pictures at 16x. `Redrawer.again` enlarges the 4x result once more. On a clean picture the network adds nothing, so `grain` first gives it a light noise, which comes out as the fine detail of earth, stone and moss; along wood, bark and dunes the noise is drawn out in the direction of the picture. `scripts/hd/surfaces.txt` lists by name what gets no grain (water, skies, ice, painted windows, symbols) and what has fibres: both were chosen by eye. The pack keeps the two recipes in its header (`RECIPE`, `DEEP_RECIPE`): raising the second redraws only these pictures. In `default.shader.hlsl` the relief follows the new size (down to an eighth of an original texel) and the procedural grain, made to hide stretched pictures, drops to 30% on them. |
| Rounded models (2026-12-28) | CVar `gSettings.Modern.Render.Rounding` → `ModernSceneParams.shape[0]`. `GfxSpTri1` (interpreter.cpp) splits the lit, solid triangles of characters and objects into 2 to 4 parts per side (by size on screen; none when far) and bends them along the vertex normals (`RoundTriangle`, Phong tessellation). Only the parts seen from the side move, where the outline is; the curve is pushed behind the flat model, and the flat triangle is drawn behind the curve, so belts, buckles and faces painted on nearby triangles are never covered and no gap opens. How far apart the normals of an edge may be before it stays straight depends on who is drawn: `Actor_Draw` sends `gSPModernLiving` (G_MODERN sub-command 5) with 1 for player, characters, enemies and bosses, 0 for objects, whose box corners (doors, crates, chests) look like a thin arm to the normals. The rule must depend only on the two ends of an edge, never on the triangle, or holes open between neighbours. Left flat: billboards, the world. Needs Modern Lighting. |
| Pre-rendered panoramas (2026-10-20) | Rooms with a turning camera (`CAM_SET_PREREND_PIVOT`: Link's house, Impa's house, Know-it-all Bros...) are a 360° panorama drawn by `z_vr_box_draw.c` (skybox `unk_140` 1/2): 256x256 CI8 faces (253x249 picture + white padding) loaded as 64x32 tiles. Between `gSPModernUiUpscale(2)` and `(0)` the interpreter's `ImportTextureCi8` rebuilds the whole face once (`RebuiltPanorama`, cache of 8, palette from the two TLUT halves) and uploads each tile cut from it; the padding is left out of the rebuild and the picture fades to bilinear near its edges so faces meet seamlessly. Tiles use CLAMP with texture quality on (`z_vr_box.c`). The rooms' 3D geometry is only invisible collision or flat placeholders: a real 3D room would need new models. |
| Cutscene depth of field (2026-10-20) | `ModernSceneParams.cinema` (x strength, y focus distance, 0 = autofocus), set by `ModernRender.cpp` while `csCtx.state != CS_STATE_IDLE` with effects on. Composite pass (`gfx_direct3d11_modern.cpp`): focus = harmonic mean of 9 depth samples around the centre of the 3D view; circle of confusion from world distance (behind the focus and very close to the lens), blended with the quarter/eighth blur copies (`mModernBlur[1..2]`, t8/t9); weaker when the focus is far (wide shots). Off over pre-rendered pictures. |
| Shadows indoors (2026-10-17) | Indoors only lit geometry (characters, objects) casts into the shadow map (the room shell would shade the whole room); the room's key light is raised to at least ~37°. With a pre-rendered camera (`CAM_SET_PREREND_*`) real shadows are off and the original round/feet shadows stay (the floor is part of the picture). |
| Letters and real input in texts and on the ocarina staff (2026-10-19, letters 2026-12-26) | `z_message_PAL.c` calls `ModernDialogue_Character` (Message_DrawText: every letter, and the button characters 0x9F..0xA8 and the stick 0xAA) and `ModernDialogue_OcarinaNote` (staff notes, played and taught) from `soh/.../Modern/ModernDialogue.h`; in Modern mode the original icon is skipped, the position (320x240 units) recorded and `Dialogue::DrawOverlay` (first thing in `FrontendWindow::Draw`) draws `Glyphs::Draw` there. The text advance becomes the measured glyph width of the previous frame (at least the original, at most 2.6x). Letters are drawn in Montserrat with their own widths: `LayoutLine` places a whole line at once (so nothing moves while the text is being written) and the spaces between the words take up the difference from the original width; lines the game pushes sideways with the SHIFT code are centred. The game still advances with its own widths. Japanese texts keep the original letters. The ocarina box is the Modern box with five overlay lines. Records are cleared on `OnPlayDrawBegin`. |
| QA debug modes | `gSettings.Modern.Render.Debug`: 1 leaves, 2 texture detail, 3 point lights / water, 4 shadow factor, 5 log once a second why world triangles miss the modern path (no depth, prim depth, framebuffer, ortho, rect, invisible), 6 tint everything drawn through the modern path (magenta characters, green scenery), 7 angle with the key light (green towards it, red away). Each room logs its key light, ambient and real-shadow state once. |

## Input
LUS `ControlDeck` (`libultraship/src/ship/controller/controldeck/`), SoH binding UI
`soh/soh/Enhancements/controls/SohInputEditorWindow.cpp`, mouse `controls/Mouse.cpp`,
ImGui gamepad navigation `gControlNav` (`CVAR_IMGUI_CONTROLLER_NAV`, `Gui::DrawMenu`).

Mappings of port 1 live in `gSettings.Controllers.Port1.*` as lists of mapping ids; an id encodes the whole
mapping (`P0-B<bitmask>-KB<scancode>`, `-MOUSE<n>`, `-WHEEL<n>`, `-SDLB<button>`, `-SDLA<axis>-AD<P|N>`,
`P0-S<stick>-D<dir>-...` for sticks). SoH already has: free look (`FreeLook.*`, `Camera_Free` in `z_camera.c`),
mouse camera/first-person/shield (`EnableMouse`, `Mouse.cpp`, only while the window has captured the mouse),
right-stick and gyro aiming (`Controls.RightStickAim`, `gyro_x/y` in `z_player.c`), right-stick/D-pad ocarina
(`CustomOcarina.*`), LED from the tunic (`LEDColorSource`), rumble when a rumble mapping exists.

### OOT Modern control schemes (2026-10-15)
| Piece | Role |
| --- | --- |
| `Modern/ModernInput.h/.cpp` | `Input::ApplyScheme(Classic / MouseKeyboard / Controller)`: backs up the replaced mappings (ids) and the SoH options it sets (`gSettings.Modern.InputBackup.*`, unset options remembered as unset), installs the layout, and Classic restores everything exactly. `ModernInput_ProcessPads` (called by `PadMgr_HandleRetraceMsg` in `padmgr.c` after `Mouse_UpdateAll`) adds the context-sensitive mouse buttons to the pad, moves the menu cursors to the pointer (pause pages, save/continue prompts, message choices; file select through `OnFileChooseMain`), pulses Z/R for the wheel and tab clicks, scales the stick while Left Ctrl is held, captures the mouse in play and frees it in menus (only when the window is in front, F2 still works), and tracks the last device for the prompts. |
| `Modern/ModernGlyphs.h/.cpp` | Prompts for an N64 button drawn as what triggers it, read from the current mappings: N64 discs, keyboard keys (names from the player's layout), mouse buttons, Xbox/PlayStation/Nintendo pad glyphs (SDL controller type). |
| `Modern/ModernPlatform.h/.cpp` | Foreground-window check kept out of the game-header translation units. |
| Overlays | Pause, file select and title register clickable rectangles (`Input::AddHit`) while drawing and use `Glyphs::Draw` for hints; the HUD shows the A prompt and the keys next to the classic B/C buttons. libultraship clears `NoMouseInputs` on every ImGui window while the cursor is free, so the OOT Modern overlays count as the game image when deciding whether a click belongs to the game. |
| QA | `scripts/qa/post-mouse.ps1` (mouse messages to the game window; keeps it on top and puts the cursor over it because ImGui takes the hovered window from the real cursor), mouse steps in `qa_run.py`, `scripts/qa/qa_input_schemes.py` (apply/restore round trip), `gSettings.Modern.Input.Debug` logs the pointer state. |

## OOT Modern components (implemented)
| File | Role |
| --- | --- |
| `soh/soh/Enhancements/Modern/ModernSettings.h/.cpp` | CVars `gSettings.Modern.*` (`Mode`, `UIScale`, `ReducedMotion`, `Language`, `Hud.*`), getters, `RestoreDefaults()`. |
| `soh/soh/Enhancements/Modern/ModernStrings.h/.cpp` | Central EN/IT string table (`Tr`), do-action labels, Auto language from the Windows UI language. |
| `soh/soh/Enhancements/Modern/ModernLayout.h/.cpp` | Pure layout math: game image rect (mirrors `DrawGame`), 16:9 HUD frame on ultrawide, unit/safe margin, N64→screen mapping, heart outline and area-correct quarter fills. |
| `soh/soh/Enhancements/Modern/ModernTheme.h` | Design tokens from `docs/DESIGN_SYSTEM.md`. |
| `soh/soh/Enhancements/Modern/ModernHud.h/.cpp` | VB hook registration (ShipInit) and `Modern::HudWindow` ImGui overlay drawing hearts, magic, rupees/keys and the A-button action prompt. |
| `soh/soh/SohGui/SohMenuModern.cpp` | Settings → "OOT Modern" sidebar page. |
| `soh/soh/Enhancements/Modern/ModernGraphics.h/.cpp` | Graphics profiles over existing visual CVars, backup `gSettings.Modern.GfxBackup.*`, side effects via `Window::SetMsaaLevel/SetResolutionMultiplier` + `ShipInit::Init`. |
| `soh/soh/Enhancements/Modern/ModernFonts.h/.cpp` | 64 px Montserrat added in `OTRGlobals::Initialize`; `FontForSize`. |
| `soh/soh/Enhancements/Modern/ModernOverlay.h/.cpp` | Game image rect, input-less overlay window kept right above the "Main - Deck" dock host, procedural heart. |
| `soh/soh/Enhancements/Modern/ModernFrontend.h/.cpp` | `Modern::FrontendWindow`: boot skip (`OnZTitleUpdate` → `Opening_Init`), splash, title prompt (`VB_RENDER_TITLE_PRESS_START`), hosts file select and pause overlays. |
| `soh/soh/Enhancements/Modern/ModernFileSelect.h/.cpp` | File select presentation from `FileChooseContext` (`OnGameStateMainStart` + `OnFileChooseMain`, `VB_DRAW_FILE_SELECT_MENU`), save data via `Save_GetSaveMetaInfo`, names via `z2ASCII`/`decodeNTSCPlayerNameChar`. All its screens (2026-12-26): files, copy, erase, quest, name, options, "open this file?"; `ModernHandles` leaves the option lists of Randomizer, Boss Rush and Speedrun and the Japanese keyboard to the original. The name entry of the game reads its buttons inside its drawing function, so it always runs and only its display list is taken back (`z_file_choose.c`). `AdaptInput` turns left/right into up/down for answers shown side by side. During `OnFileChooseMain` the frame is not drawn yet: ask `IsNameEntry(fc)` with the running context, not `IsActive()`. Mouse and typing live in `ModernInput.cpp` (`ApplyFileSelectPointer`, `CollectTyping`/`ApplyTyping`: the typed letter is chosen on the original keyboard and confirmed with A). |
| `soh/soh/Enhancements/Modern/ModernPause.h/.cpp` | Pause presentation from `PauseContext` (`VB_DRAW_KALEIDO_PAGES`, `VB_RENDER_ITEM_BUTTONS`): Items, Equipment, Quest (song notes/demo states), opening/closing fade, page-switch slide, save prompt, game over; status (health/rupees). Icons via `GetTextureForItemId`, names via `SohUtils::GetItemName/GetQuestItemName`. |
| `soh/soh/Enhancements/Modern/ModernPausePrivate.h`, `ModernPauseMap.cpp` | Shared pause drawing helpers; Map page (world map and dungeon map) with original textures converted to RGBA for ImGui (`Fast3dGui::LoadGuiTexture(name, Fast::Texture)`). |
| `soh/soh/Enhancements/Modern/ModernDialogue.cpp` | `VB_RENDER_MESSAGE_BOX` handler: generated 64x64 RGBA panel drawn as 9 texture-rectangle slices in the game display list; letters, button prompts and the ocarina staff are drawn over it by `DrawOverlay` (see "Letters and real input"). |
| `soh/soh/Enhancements/Modern/ModernPlaceName.h/.cpp` | ImGui frame next to the original title card (letter extent measured from the IA8 texture). |
| `soh/soh/Enhancements/Modern/ModernPostFx.cpp` | Fallback visual effects (only when the modern renderer is off) from `OnPlayDrawEnd` on the overlay list (after the world, before HUD/text): scene copy (`FB_CopyToFramebuffer` to `gReusableFrameBuffer`), 1/4 and 1/8 blur buffers (`gfx_create_framebuffer`, `gsSPSetFB`, `gDPImageRectangle`), tone pass, alpha-mixed glow, generated vignette. Level `gSettings.Modern.Fx.Level`. |
| `soh/soh/Enhancements/Modern/ModernRender.h/.cpp` | Modern renderer game side (see "Modern renderer"): CVars `gSettings.Modern.Render.*` (`Lighting`, `Shadows`, `AO`, `Relief`, `Textures`, `Grass`, `Sky`, `Foliage`, `Reflections`, QA-only `Debug`). |

Menu overlays follow one rule: the original state machine (input, saves, equip logic) keeps running;
the Modern overlay mirrors its state and only the original visuals are suppressed. Kaleido draw
functions contain logic, so their output is clipped with a zero-size scissor instead of skipped;
draw-only functions (info panel, "GAME OVER" text) are skipped. ImGui overlays always sit above the
game image, so anything that must stay under original pictures (the message box, under the item icon and
the choice arrow) is drawn in the game's display list instead.

Visibility contract: `OnPlayDrawBegin` clears the frame mask; each VB hook fires exactly where
the original element would be drawn, records it and returns `false` (original skipped). The
overlay draws only recorded elements, with the original alpha, while `gPlayState != NULL`.
With Classic mode no hook is registered, so the original code path is unchanged.
