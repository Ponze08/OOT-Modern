# Vision
Working title: OOT Modern (unofficial local development project).
Windows x64 is the first target.

## Direction (updated 2026-12-28)
Ocarina of Time as it was, **drawn again**: the menus, the status display, the dialogues and the way the player moves
through them stay those of the Nintendo 64, with the same magic; what goes away is the pixelated look. Everything the
player sees (letters, icons, menus, characters, places, cutscenes) should look like a new game made in the style of the
original. World, story, physics, dungeon logic, challenge and saves do not change.

How the existing engine (Ship of Harkinian / libultraship) gets there:
- **redrawn pictures**: every picture of the player's own copy of the game is redrawn at four times its size (the
  most stretched walls and grounds at 8 and 16) on the
  player's computer (`scripts/build-hd.ps1`) and recognised in game by its content, so palettes, menus and the pictures
  the game changes while it runs all work. The file stays on that computer: it is never published;
- **modern rendering** of the same world: light, shadows, sky, water, grass, foliage, depth of field;
- existing options of the engine: frame interpolation, antialiasing, internal resolution, maximum detail, widescreen.

The interface drawn for the earlier direction (dark panels, new fonts, key prompts) is still there as an option:
Settings > OOT Modern > Interface > OOT Modern. The default is Nintendo 64.

What this does not deliver: new 3D models with more polygons. The shapes of characters and places are the original ones;
new ones need an artist and assets that may be used. The Unreal Engine fan remake that served as a design reference is
not used: its assets are neither extracted nor copied. Out of scope: engine rewrite, multiplayer, new dungeons, story
changes.

Improvements remain reversible (interface mode, HD Pictures option, Original graphics profile). Existing saves must keep
working. No external service, subscription or analytics. Italian is the reporting language; new texts are in Italian and
English.
