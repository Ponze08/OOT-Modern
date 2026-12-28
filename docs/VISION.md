# Vision
Working title: OOT Modern (unofficial local development project).
Windows x64 is the first target.

## Direction (updated 2026-10-11)
Playing Ocarina of Time should feel like playing a **new game**: every screen from launch to
gameplay gets a contemporary, coherent interface (start flow, title, file select, HUD, pause and
inventory, dialogue, game over, loading/place names) and the rendering is pushed to modern
quality, while world, story, physics, dungeon logic and challenge stay original.

What code can deliver inside the existing engine (Ship of Harkinian / libultraship):
- all-new UI screens drawn as overlays that mirror the original state machines, keeping original
  input, save and game logic;
- modern rendering defaults from existing features (high frame rate interpolation, MSAA, internal
  resolution, max LOD, widescreen culling, 3D drops) and later post-processing (bloom, color
  grading, vignette) in the renderer;
- support for HD texture/model packs through `mods/` with a license manifest.

What code alone cannot deliver: brand-new 3D models, environments and HD textures. Those need an
art pipeline and assets the user is allowed to use. The Unreal Engine fan remake provided in
`reference/` is used only as **design reference** (which screens and UI patterns make it feel
new); its assets are not extracted or reused (different engine, Marketplace/Megascans licenses,
no permission). Out of scope: engine rewrite, multiplayer, new dungeons, story changes.

Reuse existing SoH improvements. Improvements remain reversible (Classic mode, Original graphics
profile). Existing saves must keep working. No external service, subscription or analytics.
Italian is the reporting language; new UI supports Italian/English.
