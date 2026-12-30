"""OOT Modern interactive play session (Windows): keeps one game running between commands so the game can be
played step by step (keys to the game window only, a capture of the game window after each command).

The session lives in runtime/_qa/play-<name>/ with its own saves; the player's saves are never used. The config starts
as a copy of runtime/shipofharkinian.json (the player's real settings) with only the window size/position changed.

usage:
  python -I scripts/qa/qa_play.py start <name> [--size 1600x934] [--fresh] [--set cvar=value ...]
  python -I scripts/qa/qa_play.py do <name> <step> [<step> ...]
  python -I scripts/qa/qa_play.py shot <name>
  python -I scripts/qa/qa_play.py log <name> [lines]
  python -I scripts/qa/qa_play.py warp <name> <scene> <entrance> [adult 0|1] [night 0|1] [cvar=value ...]
  python -I scripts/qa/qa_play.py sheet <name> <first> <last>
  python -I scripts/qa/qa_play.py stop <name>
steps:
  KEY[+KEY...][:hold_ms]  press keys together (default 120 ms); KEY is a name below or a scancode
  w:SECONDS               wait
  s                       capture now (a capture is also taken at the end of every "do")
  m:lc|rc|mc|mv:X:Y       mouse at a fraction of the client area (post-mouse.ps1: moves the real cursor)
  t:TEXT                  type a text, one character after the other (as the Windows keyboard messages carry it)
  size:WxH                resize the window of the running game (size of the picture inside)
Key names follow the Mouse and keyboard scheme in the player's config: A (E), A2 (Space), B (F), Z, R (Shift), L (M),
START (Tab), CL (1), CD (2), CR (3), CU (Q), DU/DD/DL/DR (arrows, D-pad), UP/DOWN/LEFT/RIGHT (W/S/A/D), WALK (Ctrl),
ESC, ENTER, BACK (Backspace).
Captures: runtime/_qa/play-<name>/shots/NNNN.png (full) and NNNN-s.jpg (1024 wide preview, printed).
"""
import ctypes
import ctypes.wintypes as wt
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
MOUSE = os.path.join(HERE, "post-mouse.ps1")
MOUSE_ACTIONS = {"mv": "move", "lc": "left", "rc": "right", "mc": "middle"}

KEYS = {
    "A": 18, "A2": 57, "B": 33, "Z": 44, "R": 42, "L": 50, "START": 15, "CL": 2, "CD": 3, "CR": 4, "CU": 16,
    "DU": 328, "DD": 336, "DL": 331, "DR": 333, "UP": 17, "DOWN": 31, "LEFT": 30, "RIGHT": 32, "WALK": 29,
    "ESC": 1, "ENTER": 28, "BACK": 14, "TAB": 15, "SPACE": 57,
}

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)
user32.SetProcessDPIAware()
user32.PostMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
user32.GetWindowThreadProcessId.argtypes = [wt.HWND, ctypes.POINTER(wt.DWORD)]
user32.GetClientRect.argtypes = [wt.HWND, ctypes.POINTER(wt.RECT)]
user32.GetWindowRect.argtypes = [wt.HWND, ctypes.POINTER(wt.RECT)]
user32.SetWindowPos.argtypes = [wt.HWND, wt.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wt.UINT]
user32.PrintWindow.argtypes = [wt.HWND, wt.HDC, wt.UINT]
user32.GetDC.argtypes = [wt.HWND]
user32.GetDC.restype = wt.HDC
user32.ReleaseDC.argtypes = [wt.HWND, wt.HDC]
gdi32.CreateCompatibleDC.argtypes = [wt.HDC]
gdi32.CreateCompatibleDC.restype = wt.HDC
gdi32.CreateCompatibleBitmap.argtypes = [wt.HDC, ctypes.c_int, ctypes.c_int]
gdi32.CreateCompatibleBitmap.restype = wt.HBITMAP
gdi32.SelectObject.argtypes = [wt.HDC, wt.HGDIOBJ]
gdi32.SelectObject.restype = wt.HGDIOBJ
gdi32.DeleteObject.argtypes = [wt.HGDIOBJ]
gdi32.DeleteDC.argtypes = [wt.HDC]
gdi32.GetDIBits.argtypes = [wt.HDC, wt.HBITMAP, wt.UINT, wt.UINT, ctypes.c_void_p, ctypes.c_void_p, wt.UINT]
EnumWindowsProc = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
user32.EnumWindows.argtypes = [EnumWindowsProc, wt.LPARAM]
user32.IsWindowVisible.argtypes = [wt.HWND]
user32.GetWindow.argtypes = [wt.HWND, wt.UINT]
user32.GetWindow.restype = wt.HWND
user32.MapVirtualKeyW.argtypes = [wt.UINT, wt.UINT]


def session_dir(name):
    return os.path.join(ROOT, "runtime", "_qa", f"play-{name}")


def read_pid(name):
    path = os.path.join(session_dir(name), "play.pid")
    if not os.path.exists(path):
        raise SystemExit("no session: run start first")
    return int(open(path).read().strip())


def game_window(pid):
    found = []

    def cb(hwnd, _):
        owner = wt.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd) and not user32.GetWindow(hwnd, 4):  # GW_OWNER
            rect = wt.RECT()
            user32.GetClientRect(hwnd, ctypes.byref(rect))
            found.append((rect.right * rect.bottom, hwnd))
        return True

    user32.EnumWindows(EnumWindowsProc(cb), 0)
    if not found:
        raise SystemExit("game window not found (closed or crashed?)")
    return max(found)[1]


def post_key(hwnd, scan, up):
    vk = user32.MapVirtualKeyW((scan & 0xFF) | (0xE000 if scan > 0xFF else 0), 3)
    lparam = 1 | ((scan & 0xFF) << 16) | ((1 << 24) if scan > 0xFF else 0) | ((3 << 30) if up else 0)
    user32.PostMessageW(hwnd, 0x0101 if up else 0x0100, vk, lparam)


def resize(hwnd, width, height):
    outer, inner = wt.RECT(), wt.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(outer))
    user32.GetClientRect(hwnd, ctypes.byref(inner))
    width += outer.right - outer.left - inner.right
    height += outer.bottom - outer.top - inner.bottom
    user32.SetWindowPos(hwnd, None, 0, 0, width, height, 0x0016)  # SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE


def capture(name, pid):
    from PIL import Image
    hwnd = game_window(pid)
    rect = wt.RECT()
    user32.GetClientRect(hwnd, ctypes.byref(rect))
    w, h = rect.right, rect.bottom
    hdc = user32.GetDC(hwnd)
    mem = gdi32.CreateCompatibleDC(hdc)
    bmp = gdi32.CreateCompatibleBitmap(hdc, w, h)
    old = gdi32.SelectObject(mem, bmp)
    user32.PrintWindow(hwnd, mem, 3)  # PW_CLIENTONLY | PW_RENDERFULLCONTENT

    class BITMAPINFOHEADER(ctypes.Structure):
        _fields_ = [("biSize", wt.DWORD), ("biWidth", wt.LONG), ("biHeight", wt.LONG), ("biPlanes", wt.WORD),
                    ("biBitCount", wt.WORD), ("biCompression", wt.DWORD), ("biSizeImage", wt.DWORD),
                    ("biXPelsPerMeter", wt.LONG), ("biYPelsPerMeter", wt.LONG), ("biClrUsed", wt.DWORD),
                    ("biClrImportant", wt.DWORD)]

    bih = BITMAPINFOHEADER(ctypes.sizeof(BITMAPINFOHEADER), w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(w * h * 4)
    gdi32.GetDIBits(mem, bmp, 0, h, buf, ctypes.byref(bih), 0)
    gdi32.SelectObject(mem, old)
    gdi32.DeleteObject(bmp)
    gdi32.DeleteDC(mem)
    user32.ReleaseDC(hwnd, hdc)
    img = Image.frombuffer("RGBA", (w, h), buf, "raw", "BGRA", 0, 1).convert("RGB")
    shots = os.path.join(session_dir(name), "shots")
    os.makedirs(shots, exist_ok=True)
    n = len([f for f in os.listdir(shots) if f.endswith(".png")]) + 1
    full = os.path.join(shots, f"{n:04d}.png")
    img.save(full)
    small = img.resize((1024, max(1, round(h * 1024 / w))))
    preview = os.path.join(shots, f"{n:04d}-s.jpg")
    small.save(preview, quality=88)
    print(f"shot {n}: {preview}")


def cmd_start(name, args):
    size = "1600x934"
    extra = {}
    fresh = "--fresh" in args
    args = [a for a in args if a != "--fresh"]
    while args:
        a = args.pop(0)
        if a == "--size":
            size = args.pop(0)
        elif a == "--set":
            key, value = args.pop(0).split("=", 1)
            extra[key] = int(value) if value.lstrip("-").isdigit() else (float(value) if value.replace(".", "", 1)
                                                                          .lstrip("-").isdigit() else value)
    data = session_dir(name)
    if fresh and os.path.isdir(data):
        shutil.rmtree(data)
    os.makedirs(data, exist_ok=True)
    for f in ("oot.o2r", "soh.o2r"):
        src, dst = os.path.join(SHIP, "build", "x64", "soh", f), os.path.join(data, f)
        if (not os.path.exists(dst) or os.path.getsize(dst) != os.path.getsize(src)
                or os.path.getmtime(dst) < os.path.getmtime(src)):
            shutil.copy2(src, dst)
    hd = os.environ.get("QA_HD") or os.path.join(ROOT, "runtime", "oot-modern-hd.bin")  # to compare two of them
    link = os.path.join(data, "oot-modern-hd.bin")
    if os.path.exists(link) and not (os.path.exists(hd) and os.path.samefile(hd, link)):
        os.remove(link)
    if os.path.exists(hd) and not os.path.exists(link):
        os.link(hd, link)  # the same file, not a copy
    known, own = (os.path.join(d, "oot-modern-shaders.bin") for d in (os.path.join(ROOT, "runtime"), data))
    if os.path.exists(known) and not os.path.exists(own):
        shutil.copy2(known, own)  # already compiled
    config_path = os.path.join(data, "shipofharkinian.json")
    if not os.path.exists(config_path):
        shutil.copy2(os.path.join(ROOT, "runtime", "shipofharkinian.json"), config_path)
    with open(config_path, "r", encoding="utf-8") as fh:
        cfg = json.load(fh)
    w, h = (int(v) for v in size.split("x"))
    cfg.setdefault("Window", {}).update({"Width": w, "Height": h, "PositionX": 40, "PositionY": 40,
                                         "Fullscreen": dict(cfg.get("Window", {}).get("Fullscreen", {}),
                                                            Enabled=False)})
    for key, value in extra.items():
        tree = cfg.setdefault("CVars", {})
        parts = key.split(".")
        for p in parts[:-1]:
            tree = tree.setdefault(p, {})
        tree[parts[-1]] = value
    with open(config_path, "w", encoding="utf-8") as fh:
        json.dump(cfg, fh, indent=4)
    flags = 0x00000008 | 0x00000200 | 0x01000000  # DETACHED_PROCESS | NEW_PROCESS_GROUP | BREAKAWAY_FROM_JOB
    try:
        proc = subprocess.Popen([EXE], cwd=data, creationflags=flags, close_fds=True)
    except OSError:
        proc = subprocess.Popen([EXE], cwd=data, creationflags=0x00000008 | 0x00000200, close_fds=True)
    with open(os.path.join(data, "play.pid"), "w") as fh:
        fh.write(str(proc.pid))
    print(f"started pid {proc.pid} in {data}")


def cmd_do(name, steps):
    pid = read_pid(name)
    hwnd = None
    captured = False
    for step in steps:
        captured = False
        parts = step.split(":")
        head = parts[0]
        if head == "w":
            time.sleep(float(parts[1]))
        elif head == "s":
            capture(name, pid)
            captured = True
        elif head == "size":
            hwnd = game_window(pid)
            resize(hwnd, *(int(v) for v in parts[1].split("x")))
        elif head == "t":
            if hwnd is None:
                hwnd = game_window(pid)
            for c in step[2:]:
                user32.PostMessageW(hwnd, 0x0102, ord(c), 1)  # WM_CHAR
                time.sleep(0.08)
        elif head == "m":
            action = MOUSE_ACTIONS[parts[1]]
            subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", MOUSE, "-ProcessId",
                            str(pid), "-Action", action, "-X", parts[2], "-Y", parts[3], "-HoldMs", "120"],
                           capture_output=True, text=True)
        else:
            hold = int(parts[1]) if len(parts) > 1 else 120
            scans = [KEYS[k.upper()] if not k.isdigit() else int(k) for k in head.split("+")]
            if hwnd is None:
                hwnd = game_window(pid)
            for s in scans:
                post_key(hwnd, s, False)
            time.sleep(hold / 1000.0)
            for s in reversed(scans):
                post_key(hwnd, s, True)
            time.sleep(0.05)
    if not captured:
        time.sleep(0.3)
        capture(name, pid)


def cmd_log(name, lines):
    log = os.path.join(session_dir(name), "logs", "Ship of Harkinian.log")
    if not os.path.exists(log):
        print("no log")
        return
    with open(log, "r", encoding="utf-8", errors="replace") as fh:
        content = fh.read().splitlines()
    errors = [l for l in content if "error" in l.lower() or "critical" in l.lower() or "warn" in l.lower()]
    print(f"{len(content)} lines, {len(errors)} error/critical/warn")
    for l in errors[-lines:]:
        print("  ", l[:220])


def cmd_sheet(name, first, last):
    """Several captures in one image (two per row, half size) to review a sequence."""
    from PIL import Image
    shots = os.path.join(session_dir(name), "shots")
    ims = [Image.open(os.path.join(shots, f"{i:04d}-s.jpg")) for i in range(first, last + 1)
           if os.path.exists(os.path.join(shots, f"{i:04d}-s.jpg"))]
    if not ims:
        print("no captures")
        return
    w, h = ims[0].size[0] // 2, ims[0].size[1] // 2
    sheet = Image.new("RGB", (w * 2 + 4, (h + 4) * ((len(ims) + 1) // 2)))
    for i, im in enumerate(ims):
        sheet.paste(im.resize((w, h)), ((i % 2) * (w + 4), (i // 2) * (h + 4)))
    out = os.path.join(shots, f"sheet-{first:04d}-{last:04d}.jpg")
    sheet.save(out, quality=85)
    print(out)


def cmd_warp(name, args):
    """Restart the session in a place of the "better" debug warp list (scene index, entrance index, adult, night)
    with the debug save context, Modern interface on."""
    scene, entrance = int(args[0]), int(args[1])
    adult = len(args) > 2 and args[2] == "1"
    night = len(args) > 3 and args[3] == "1"
    extra = []
    for kv in args[4:]:
        extra += ["--set", kv]
    if os.path.exists(os.path.join(session_dir(name), "play.pid")):
        cmd_stop(name)
    cmd_start(name, ["--set", "gSettings.Modern.Mode=1", "--set", "gSettings.BootSequence=3",
                     "--set", f"gGeneral.BetterDebugWarpScreenCurrentScene={scene}",
                     "--set", f"gGeneral.BetterDebugWarpScreenTopDisplayedScene={scene}",
                     "--set", f"gGeneral.BetterDebugWarpScreenPageDownIndex={entrance}",
                     "--set", f"gGeneral.BetterDebugWarpScreenLinkAge={0 if adult else 1}",
                     "--set", f"gGeneral.BetterDebugWarpScreenNightFlag={1 if night else 0}"] + extra)
    cmd_do(name, ["w:14", "A", "w:3", "A", "w:12"])


def cmd_stop(name):
    pid = read_pid(name)
    subprocess.run(["powershell", "-NoProfile", "-Command",
                    f"(Get-Process -Id {pid} -ErrorAction SilentlyContinue).CloseMainWindow() | Out-Null"])
    for _ in range(30):
        alive = subprocess.run(["tasklist", "/FI", f"PID eq {pid}"], capture_output=True, text=True).stdout
        if str(pid) not in alive:
            print("stopped")
            return
        time.sleep(0.5)
    subprocess.run(["taskkill", "/PID", str(pid), "/F"], capture_output=True)
    print("killed")


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    cmd, name, rest = sys.argv[1], sys.argv[2], sys.argv[3:]
    if cmd == "start":
        cmd_start(name, rest)
    elif cmd == "do":
        cmd_do(name, rest)
    elif cmd == "shot":
        capture(name, read_pid(name))
    elif cmd == "log":
        cmd_log(name, int(rest[0]) if rest else 20)
    elif cmd == "sheet":
        cmd_sheet(name, int(rest[0]), int(rest[1]))
    elif cmd == "warp":
        cmd_warp(name, rest)
    elif cmd == "stop":
        cmd_stop(name)
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
