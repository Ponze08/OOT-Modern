"""OOT Modern visual tour (Windows): boots into several places through SoH's debug warp screen and captures
screenshots while Link walks, to review graphics in many scenes in one go.

Every stop runs scripts/qa/qa_run.py with:
  gSettings.BootSequence = 3 (debug warp screen) and the "better" warp list preselected through
  gGeneral.BetterDebugWarpScreen* (scene index in that list, entrance index, child/adult, day/night),
then presses A to enter and the stop's keys (scan:wait[:hold_ms]); a capture follows every key.
The debug save context is used: no save file is written.

usage:
  python -I scripts/qa/qa_tour.py <tag> [stop names...] [--off] [--set cvar=value ...]
  (no stop names = every stop; --off runs with the modern renderer off for comparison; --set adds CVars,
  e.g. --set gSettings.Modern.Render.Debug=1 tints the surfaces treated as leaves)
Screenshots: runtime/_qa/tour-<tag>-<stop>/
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

W, A, S, D, Z, A_BTN = 17, 30, 31, 32, 44, 45
WALK = f"{W}:1.2:1400,{D}:0.8:500,{W}:1.2:1400"

# name: (scene index in the better warp list, entrance index, adult, night, extra keys)
STOPS = {
    "field": (0, 0, 0, 0, WALK),
    "field-night": (0, 0, 0, 1, f"{W}:1.2:1200"),
    "kokiri": (1, 0, 0, 0, WALK),
    "links-house": (2, 0, 0, 0, f"{S}:1.2:800"),
    "kokiri-shop": (2, 1, 0, 0, ""),
    "lost-woods": (3, 0, 0, 0, f"{W}:1.2:1400"),
    "market": (6, 0, 0, 0, f"{W}:1.2:1200"),
    "temple-time": (9, 0, 0, 0, f"{W}:1.2:1400"),
    "temple-outside": (9, 3, 0, 0, ""),
    "kakariko": (14, 0, 0, 0, WALK),
    "potion-shop": (15, 3, 0, 0, ""),
    "zoras-domain": (22, 0, 0, 0, f"{W}:1.2:1200"),
    "lake": (24, 0, 0, 0, WALK),
    "deku-tree": (31, 0, 0, 0, f"{W}:1.2:1400"),
    "field-ranch": (0, 7, 0, 0, WALK),
    "kokiri-bridge": (1, 1, 0, 0, WALK),
    "market-tree": (6, 0, 0, 0, f"{W}:1.0:2600,{D}:0.8:400"),
    "field-run": (0, 0, 0, 0, ",".join([f"{W}:0.05:700"] * 5 + [f"{A}:0.05:600"] * 2)),
    "goron-city": (19, 0, 0, 0, f"{W}:1.2:1400"),
    "dodongo": (32, 0, 0, 0, f"{W}:1.2:1400"),
    "zora-river": (21, 0, 0, 0, f"{W}:1.2:1400,{D}:0.8:500"),
    "castle": (10, 0, 0, 0, f"{W}:1.2:1400"),
    "fire-temple": (35, 0, 1, 0, f"{W}:1.2:1400"),
    "sacred-meadow": (4, 0, 0, 0, f"{W}:1.2:1400"),
    "market-entrance": (5, 0, 0, 0, f"{W}:1.2:1400"),
    "courtyard": (11, 0, 0, 0, f"{W}:1.2:1400"),
    "lon-lon": (12, 0, 0, 0, WALK),
    "graveyard": (16, 0, 0, 0, f"{W}:1.2:1400"),
    "dm-trail": (18, 0, 0, 0, f"{W}:1.2:1400"),
    "crater": (20, 0, 1, 0, f"{W}:1.2:1400"),
    "zoras-fountain": (23, 0, 0, 0, f"{W}:1.2:1400"),
    "gerudo-valley": (26, 0, 0, 0, WALK),
    "gerudo-fortress": (27, 0, 1, 0, f"{W}:1.2:1400"),
    "wasteland": (29, 0, 1, 0, f"{W}:1.2:1400"),
    "colossus": (30, 0, 1, 0, WALK),
    "jabu": (33, 0, 0, 0, f"{W}:1.2:1400"),
    "forest-temple": (34, 0, 1, 0, f"{W}:1.2:1400"),
    "water-temple": (36, 0, 1, 0, f"{W}:1.2:1400"),
    "shadow-temple": (37, 0, 1, 0, f"{W}:1.2:1400"),
    "spirit-temple": (38, 0, 1, 0, f"{W}:1.2:1400"),
    # Interiors (Kokiri, Castle Town, Lon Lon Ranch and Kakariko buildings)
    "twins-house": (2, 2, 0, 0, f"{W}:1.2:900"),
    "know-it-all": (2, 3, 0, 0, f"{W}:1.2:900"),
    "mido-house": (2, 4, 0, 0, f"{W}:1.2:900"),
    "saria-house": (2, 5, 0, 0, f"{W}:1.2:900"),
    "pot-house": (8, 0, 0, 0, f"{W}:1.2:900"),
    "treasure-box": (8, 2, 0, 0, f"{W}:1.2:900"),
    "bombchu-bowling": (8, 4, 0, 0, f"{W}:1.2:900"),
    "market-bazaar": (8, 5, 0, 0, f"{W}:1.2:900"),
    "mask-shop": (8, 6, 0, 0, f"{W}:1.2:900"),
    "ranch-house": (13, 0, 0, 0, f"{W}:1.2:900"),
    "stables": (13, 1, 0, 0, f"{W}:1.2:900"),
    "ranch-tower": (13, 2, 0, 0, f"{W}:1.2:900"),
    "kak-gallery": (15, 0, 0, 0, f"{W}:1.2:900"),
    "granny-shop": (15, 1, 0, 0, f"{W}:1.2:900"),
    "kak-bazaar": (15, 2, 0, 0, f"{W}:1.2:900"),
    "impa-house": (15, 4, 0, 0, f"{W}:1.2:900"),
    "boss-house": (15, 6, 0, 0, f"{W}:1.2:900"),
    "windmill": (15, 7, 0, 0, f"{W}:1.2:900"),
    # Play scenarios (bug hunt): classic keyboard map, X = A, C = B, Space = Start, arrows = C buttons, Z = Z
    "play-shop": (2, 1, 0, 0, f"{W}:1.0:900,45:2.5,45:2.0,45:2.0,{D}:1.5:150,{D}:1.5:150,45:2.0,45:2.0,45:2.5,"
                              "45:2.0,46:2.0,46:2.0"),
    "play-items": (1, 0, 0, 0, "336:1.5,45:2.5,0:2.0,333:2.5,331:0.6,328:0.6,333:0.6,331:0.6,328:0.6,333:3.0,"
                               "45:2.0,45:2.0,46:2.0"),
    "play-pause": (1, 0, 0, 0, f"57:2.5,19:2.0,19:2.0,{S}:0.8:120,45:1.5,{S}:0.8:120,45:1.5,44:2.0,57:2.5,0:1.0"),
    "play-night": (0, 0, 0, 1, f"{W}:2.0:1500,44:0.3:2500,46:0.6,46:0.6,0:2.0,{A}:1.0:600,46:1.0,0:2.0"),
    "play-adult": (0, 0, 1, 0, f"{W}:1.5:1500,331:2.0,0:1.5,46:1.5,333:2.0,0:1.5,46:1.5,57:2.5,57:2.0"),
}

MODERN = {
    "gSettings.Modern.Render.Lighting": 1, "gSettings.Modern.Render.Shadows": 2, "gSettings.Modern.Render.AO": 1,
    "gSettings.Modern.Render.Relief": 1, "gSettings.Modern.Render.Textures": 1, "gSettings.Modern.Render.Grass": 1,
    "gSettings.Modern.Render.Sky": 1, "gSettings.Modern.Fx.Level": 1, "gMSAAValue": 4,
}
ORIGINAL = {"gSettings.Modern.Render.Lighting": 0, "gSettings.Modern.Render.Textures": 0, "gMSAAValue": 4}


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 1
    off = "--off" in args
    args = [a for a in args if a != "--off"]
    extra = {}
    while "--set" in args:
        i = args.index("--set")
        key, value = args[i + 1].split("=", 1)
        extra[key] = int(value) if value.lstrip("-").isdigit() else value
        del args[i:i + 2]
    tag, names = args[0], args[1:] or list(STOPS)
    for name in names:
        scene, entrance, adult, night, keys = STOPS[name]
        cvars = dict(ORIGINAL if off else MODERN)
        cvars.update(extra)
        cvars.update({
            "gSettings.BootSequence": 3,
            "gGeneral.BetterDebugWarpScreenCurrentScene": scene,
            "gGeneral.BetterDebugWarpScreenTopDisplayedScene": scene,
            "gGeneral.BetterDebugWarpScreenPageDownIndex": entrance,
            "gGeneral.BetterDebugWarpScreenLinkAge": 0 if adult else 1,
            "gGeneral.BetterDebugWarpScreenNightFlag": night,
        })
        sequence = f"{A_BTN}:3,{A_BTN}:14" + (f",{keys}" if keys else "")
        print(f"== {name}")
        res = subprocess.run([sys.executable, "-I", os.path.join(HERE, "qa_run.py"), f"tour-{tag}-{name}", "1280",
                              "720", "1", "22", json.dumps(cvars), sequence], capture_output=True, text=True)
        print("\n".join(line for line in res.stdout.splitlines() if "exit code" in line or "log error" in line))
    return 0


if __name__ == "__main__":
    sys.exit(main())
