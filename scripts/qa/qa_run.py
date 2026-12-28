"""OOT Modern visual QA launcher (Windows).

Creates an isolated data folder under runtime/_qa/<name>, boots the game straight into Kokiri Forest
through SoH's own "Warp Point" boot sequence (debug save context, fileNum 0xFF: no save file is
written), captures the game window, optionally presses ONE key (only if the game window is in the
foreground) and captures again, then closes the game.

usage:
  python -I scripts/qa/qa_run.py <name> <width> <height> <mode 0=Classic|1=Modern>
         [wait_seconds=30] [extra_cvars_json='{}'] [scancode | "scan:wait[:hold_ms],scan:wait"]
env:
  QA_EXE      path to another soh.exe (default Shipwright/x64/Release/soh.exe)
  QA_MEASURE  if set, prints process CPU seconds over 10 s and working set before capturing
  QA_WARP_Y   override the spawn height (e.g. 1400 to take fall damage)
  QA_WARP_ENTRANCE / QA_WARP_POS ("x,y,z") / QA_WARP_ROT / QA_WARP_ROOM  boot somewhere else, e.g. inside
              the Deku Tree: QA_WARP_ENTRANCE=0 QA_WARP_POS=0,0,600 QA_WARP_ROT=32768
Useful scancodes (default keyboard map): 46 = B (C key), 57 = Start (Space), 333 = C-Right (Right arrow).
Mouse steps (posted to the game window only, positions are fractions of the client area):
  "mv:X:Y[:wait]" move, "lc:X:Y[:wait[:hold_ms]]" / "rc:..." / "mc:..." left/right/middle click,
  "wh:N[:wait]" N wheel notches (positive = up).

Example (16:9, Modern, Italian, press B = scancode 46 so the A button offers "Put Away"):
  python -I scripts/qa/qa_run.py hud-16x9 1280 720 1 30 "{\"gSettings.Modern.Language\": 2}" 46
Screenshots go to runtime/_qa/<name>/qa-<name>[-after].png
"""
import json
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SHIP = os.path.join(ROOT, "Shipwright")
EXE = os.environ.get("QA_EXE") or os.path.join(SHIP, "x64", "Release", "soh.exe")
CAPTURE = os.path.join(HERE, "capture-window.ps1")
PRESS = os.path.join(HERE, "press-key.ps1")
MOUSE = os.path.join(HERE, "post-mouse.ps1")
MOUSE_ACTIONS = {"mv": "move", "lc": "left", "rc": "right", "mc": "middle"}

# KF Storms Grotto return point (soh/soh/Enhancements/randomizer/randomizer_grotto.c),
# entrance ENTR_KOKIRI_FOREST_UPPER_EXIT = 0x286 (soh/include/tables/entrance_table.h).
WARP_POINT = {
    "entranceId": 0x286, "roomNum": 0,
    "pos": {"x": -507.065, "y": 380.0, "z": -1220.43},
    "rotY": 0x4000, "bootToPoint": True,
}


def set_path(tree, dotted, value):
    keys = dotted.split(".")
    for k in keys[:-1]:
        tree = tree.setdefault(k, {})
    tree[keys[-1]] = value


def powershell_file(script, *args):
    res = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, *args],
                         capture_output=True, text=True)
    return (res.stdout.strip() or res.stderr.strip())


def main():
    if len(sys.argv) < 5:
        print(__doc__)
        return 1
    name, width, height, mode = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
    wait = float(sys.argv[5]) if len(sys.argv) > 5 else 30.0
    extra = json.loads(sys.argv[6]) if len(sys.argv) > 6 else {}
    # One scancode, or a sequence "scan:wait[:hold_ms],..." (a capture follows every key).
    keys = []
    if len(sys.argv) > 7 and sys.argv[7] not in ("", "0"):
        for item in sys.argv[7].split(","):
            parts = item.split(":")
            if parts[0] in MOUSE_ACTIONS:
                after = float(parts[3]) if len(parts) > 3 and parts[3] else 1.5
                hold = parts[4] if len(parts) > 4 and parts[4] else "120"
                keys.append((["-Action", MOUSE_ACTIONS[parts[0]], "-X", parts[1], "-Y", parts[2], "-HoldMs", hold],
                             after, 0))
                continue
            if parts[0] == "wh":
                after = float(parts[2]) if len(parts) > 2 and parts[2] else 1.5
                keys.append((["-Action", "wheel", "-Notches", parts[1]], after, 0))
                continue
            after = float(parts[1]) if len(parts) > 1 and parts[1] else 1.5
            hold = int(parts[2]) if len(parts) > 2 and parts[2] else 120
            keys.append((int(parts[0]), after, hold))

    data = os.path.join(ROOT, "runtime", "_qa", name)
    os.makedirs(data, exist_ok=True)
    for f in ("oot.o2r", "soh.o2r"):
        src, dst = os.path.join(SHIP, "build", "x64", "soh", f), os.path.join(data, f)
        stale = (not os.path.exists(dst) or os.path.getsize(dst) != os.path.getsize(src)
                 or os.path.getmtime(dst) < os.path.getmtime(src))
        if stale:
            shutil.copy2(src, dst)

    config_path = os.path.join(data, "shipofharkinian.json")
    cfg = {"ConfigVersion": 7, "CVars": {}, "Window": {}}
    if os.path.exists(config_path):
        with open(config_path, "r", encoding="utf-8") as fh:
            cfg = json.load(fh)
    cfg.setdefault("Window", {}).update({"Width": width, "Height": height, "PositionX": 60, "PositionY": 60,
                                         "Fullscreen": {"Enabled": False}})
    cvars = cfg.setdefault("CVars", {})
    set_path(cvars, "gSettings.BootSequence", 4)  # BOOTSEQUENCE_WARPPOINT
    set_path(cvars, "gSettings.Modern.Mode", mode)
    for k, v in extra.items():
        set_path(cvars, k, v)
    warp = dict(WARP_POINT, pos=dict(WARP_POINT["pos"]))
    if os.environ.get("QA_WARP_ENTRANCE"):
        warp["entranceId"] = int(os.environ["QA_WARP_ENTRANCE"], 0)
        warp["roomNum"] = int(os.environ.get("QA_WARP_ROOM", "0"), 0)
    if os.environ.get("QA_WARP_POS"):
        x, y, z = (float(v) for v in os.environ["QA_WARP_POS"].split(","))
        warp["pos"] = {"x": x, "y": y, "z": z}
    if os.environ.get("QA_WARP_ROT"):
        warp["rotY"] = int(os.environ["QA_WARP_ROT"], 0)
    if os.environ.get("QA_WARP_Y"):  # spawn higher to take fall damage (damage flash, quarter hearts)
        warp["pos"]["y"] = float(os.environ["QA_WARP_Y"])
    cfg["WarpPoints"] = {"QA Kokiri Forest": warp}
    with open(config_path, "w", encoding="utf-8") as fh:
        json.dump(cfg, fh, indent=4)

    proc = subprocess.Popen([EXE], cwd=data)
    try:
        time.sleep(wait)
        if os.environ.get("QA_MEASURE"):
            ps = ("$p=Get-Process -Id %d; $c0=$p.TotalProcessorTime.TotalSeconds; Start-Sleep -Seconds 10; "
                  "$p.Refresh(); 'cpu_seconds_per_10s=' + [math]::Round($p.TotalProcessorTime.TotalSeconds-$c0,2)"
                  " + ' working_set_mb=' + [int]($p.WorkingSet64/1MB)") % proc.pid
            print(subprocess.run(["powershell", "-NoProfile", "-Command", ps], capture_output=True,
                                 text=True).stdout.strip())
        print(powershell_file(CAPTURE, "-ProcessId", str(proc.pid), "-Out", os.path.join(data, f"qa-{name}.png")))
        for step, (scan, after, hold) in enumerate(keys):
            if isinstance(scan, list):
                print(powershell_file(MOUSE, "-ProcessId", str(proc.pid), *scan))
            else:
                print(powershell_file(PRESS, "-ProcessId", str(proc.pid), "-ScanCode", str(scan), "-HoldMs",
                                      str(hold)))
            time.sleep(after)
            suffix = "-after" if len(keys) == 1 else f"-step{step + 1}"
            print(powershell_file(CAPTURE, "-ProcessId", str(proc.pid), "-Out",
                                  os.path.join(data, f"qa-{name}{suffix}.png")))
    finally:
        subprocess.run(["powershell", "-NoProfile", "-Command",
                        f"(Get-Process -Id {proc.pid} -ErrorAction SilentlyContinue).CloseMainWindow() | Out-Null"])
        try:
            proc.wait(timeout=15)
        except subprocess.TimeoutExpired:
            proc.kill()
    print("exit code:", proc.returncode)
    log = os.path.join(data, "logs", "Ship of Harkinian.log")
    if os.path.exists(log):
        with open(log, "r", encoding="utf-8", errors="replace") as fh:
            errors = [line.rstrip() for line in fh if "error" in line.lower() or "critical" in line.lower()]
        print("log error/critical lines:", len(errors))
        for line in errors[:10]:
            print("  ", line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
