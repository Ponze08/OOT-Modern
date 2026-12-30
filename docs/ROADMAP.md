# Roadmap and completion gates

## Phase 1 (done, see STATUS.md)
| Milestone | Deliverable | Gate |
| --- | --- | --- |
| M0 Baseline | Dependencies, ROM validation, Release build, extracted archives, launch | Done; save and reload verified on a test profile (session 11) |
| M1 Modern UI foundation | Settings page, Classic/Modern, UI scale, reduced motion, language, persistence | Done; toggling from the menu while playing verified (session 11) |
| M2 HUD | Hearts, magic, rupees/keys, A-button prompt, layout, visibility | Done at 16:9/21:9/4:3/1080p; pause, cutscene, damage and death verified; item buttons, clock, archery score and carrots redrawn (session 11) |

## Phase 2 — "new game" experience (order follows the player's journey)
| Milestone | Deliverable | Gate |
| --- | --- | --- |
| N1 Graphics profile | Original/Modern/Maximum presets of existing visual options, backup/restore | Done (code+UI); visual comparison pending |
| N2 Start flow | Boot logos skipped, OOT Modern splash, modern title prompt | Done, verified in game |
| N3 File select | Modern save cards, detail panel, confirmation, hints; original logic | Done, verified in game with mouse and keyboard: copy, erase, adventure, name entry and options too (session 11); the option lists of Randomizer, Boss Rush and Speedrun stay original |
| N4 Pause and inventory (M3) | Modern tabs, items, equipment, quest (song demo), world and dungeon maps, transitions, save prompt; real equip/save logic | Done, verified in game with keyboard and mouse (16:9, 4:3, 21:9), saves included; physical controller pending |
| N5 Dialogue, place names, game over, loading | Modern text box frame (original text), place-name cards, game over screen | Done, verified in game, with sharp letters (session 11); loading screens and boss cards not started |
| N6 Rendering effects | Soft glow, tone, vignette with existing libultraship framebuffer commands; Off/Subtle/Vivid, tied to the graphics profile | Done, verified in game; now the fallback when the modern renderer (Phase 3) is off |
| N7 Input and accessibility (M4) | Controller-aware button glyphs, rebinding entry points, contrast options | Hot-plug, no stuck focus or input bleed |
| N8 Asset workflow (M6) | Local mod pack path, license manifest, fallback when packs are missing | Verified archive format; missing pack fallback |
| N9 Saves and polish (M7) | Backup UI if needed, regressions, smoke matrix | No silent data loss |

## Phase 3 — world graphics "like a 2026 game" (requested 2026-10-13)
Same game logic and assets; new rendering in libultraship (Direct3D 11) and procedural content generated from
the game's own data (lights, collision, water boxes). Every feature is an option; "Original" profile = untouched.
| Milestone | Deliverable | Gate |
| --- | --- | --- |
| R1 Lighting | Per-pixel sun/sky light, surface relief, specular/rim, sun shadows (2 cascades), AO, bloom, sharpening, grading, mipmaps + anisotropic | Done, verified in Kokiri Forest, Hyrule Field, Deku Tree, Lake Hylia, Zora's River; pause and Classic unchanged |
| R2 Grass | Instanced blades on grass collision, colour/height from the visible ground, wind, bends around Link | Done, verified (Hyrule Field, Kokiri Forest, Zora's River, Lake Hylia) |
| R3 Sky | Procedural sky (sun, clouds, sunsets, moon, stars, weather) replacing the normal skybox outdoors | Done for `SKYBOX_NORMAL_SKY` scenes (Hyrule Field, Lake Hylia, Zora's River), at dawn, noon, dusk and night; geometry skies (Kokiri Forest) keep theirs |
| R4 Water | Waves, Fresnel sky reflection, sun glints on water-box surfaces | Done, verified at Lake Hylia at five hours of the day |
| R5 Foliage | Wind sway and light through leaves for cutout foliage, 3D leaves on green crowns, crown shadows | Done (2026-10-15), recognition checked with the QA tint in Hyrule Field, Market, Kakariko, Lake Hylia, Lost Woods; flowers/pebbles not started |
| R6 Textures | Sharper textures up close: Catmull-Rom reconstruction and procedural fine detail on rough scenery | Done (2026-10-15), verified on Kakariko cliffs and Link's house walls; no upscaled texture files |
| R6b Interiors | Point lights (torches, fires), soft indoor shadows, reflections on polished floors (and wet ground in rain) | Done (2026-10-15), reflections verified in the Temple of Time |
| R7 Atmosphere | Light shafts, aerial perspective, depth of field in cutscenes | Light shafts, dust, eye adaptation (sessions 8, 11) and depth of field in cutscenes (session 10) done and verified; aerial perspective not started |
| R8 Performance/quality | GPU timing per feature, low/high presets, OpenGL fallback message | Discrete GPU now requested (RTX at 27% with everything on, 1080p) |

## Phase 4 — the Nintendo 64 game, drawn again (requested 2026-12-28)
Menus and interaction go back to the original ones; what changes is the pixelated art, redrawn in the same style from
the player's own copy of the game, on the player's computer. The Modern interface of phase 2 stays as an option.
| Milestone | Deliverable | Gate |
| --- | --- | --- |
| H1 Original interface by default | `Modern.Mode` 0 = Nintendo 64, mouse and keyboard usable in the original pause | Done (2026-12-28) |
| H2 Picture generator | `scripts/build-hd.ps1`: every picture of the archive redrawn at 4x, resumable | Done (2026-12-28) |
| H3 Pictures in the game | `hd_textures.cpp`: found by content, fallback to the original, on/off option | Done (2026-12-28) |
| H4 Pictures made by the code | Collected while playing (rooms, scenes, special palettes) and redrawn; dungeon maps rebuilt live | Done for the 102 places visited (2026-12-28) |
| H6 Stretched surfaces | Walls, grounds and rocks redrawn at 8x and 16x with fine detail, chosen by measuring the places | Done (2026-12-30) |
| H7 Characters | Skin, hair, cloth, leather and metal lit for what they are, on the original models | Done (2026-12-31): main characters, villagers, some enemies and cutscenes seen; new models with fingers would need a sculptor |
| H5 Review by eye | Menus, letters, characters, places, cutscenes: before and after, with corrections | In progress: menus, letters, main characters, places and some cutscenes seen; bosses and later story not yet |

Implement in order, in small working increments; every Modern screen keeps a Classic fallback.
Do not tick a gate on code inspection alone.
