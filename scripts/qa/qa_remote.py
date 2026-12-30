"""OOT Modern fast tour (Windows): visits many places in ONE running game, without restarting it for each place.

The game is driven through Ship of Harkinian's own remote interface ("Sail": the game connects to 127.0.0.1 and runs
the console commands it receives), keys go to the game window only and every place is captured. Several sessions can
run at the same time, each with its own data folder and port; saves of the real game are never used.

usage:
  python -I scripts/qa/qa_remote.py tour <name> [options] <place> [<place> ...]
  python -I scripts/qa/qa_remote.py variants <name> [options] <place> <variant> [<variant> ...]
                                                                      same view with different options, side by side
  python -I scripts/qa/qa_remote.py boot <name> [options]             start a session and leave it open
  python -I scripts/qa/qa_remote.py cmd <name> <console command> ...  run console commands in an open session
  python -I scripts/qa/qa_remote.py fx <name> <effect> [int ...]      apply a game effect (SetTimeOfDay, ...)
  python -I scripts/qa/qa_remote.py scenes [filter]                   list the first entrance of every scene
  python -I scripts/qa/qa_remote.py stop <name> [<name> ...]          close open sessions
options:
  --adult / --child (default)    --night / --day (default)
  --size 1280x720                --set cvar=value (repeatable)
  --keep                         leave the game open: the next tour with the same options reuses it (saves ~15 s)
  --walk KEY:ms[,KEY:ms...]      keys pressed after the first capture (default UP:1200), "" for none
  --crop x0,y0,x1,y1             part of the picture to compare (variants; fractions of its size)
  --real                         keep the player's own resolution options (otherwise the picture fills the window)
  --intros                       keep the entrance cutscenes and place names (skipped by default to see the place)
  --time <0..65535>              hour of the day, stopped there (0x8000 = noon, 0 = midnight); in an open session
                                 started with it: cmd <name> "set gGeneral.PrevTime <hour>"
  --save FOLDER                  start from the first saved game of a copy of that folder (the "Save" folder of
                                 another test profile) instead of the debug save: with its story flags the cutscenes
                                 play as in a real game (together with --intros)
  --do "command;command"         console commands run in the place before the captures (e.g. "pos 0 0 0")
  --also cvar=value              tour: every view is captured a second time with this option (e.g. a debug view)
variant: label[:cvar=value,cvar=value...]; values stay set for the variants that follow
place: scene name (part of it, e.g. HYRULE_FIELD), entrance index in hex (0x0CD) or entrance name (ENTR_...).
Every start uses a fresh copy of the player's settings; a tour also reports pictures with large burnt (pure white)
or black areas. Captures: runtime/_qa/play-<name>/shots; sheets of nine captures: runtime/_qa/play-<name>/tour-<n>.jpg
"""
import json
import os
import re
import shutil
import socket
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qa_play  # noqa: E402  (same folder)

TABLE = os.path.join(qa_play.SHIP, "soh", "include", "tables", "entrance_table.h")


def entrances():
    """[(index, entrance name, scene name)] in table order."""
    out = []
    pattern = re.compile(r"/\*\s*0x([0-9A-Fa-f]+)\s*\*/\s*DEFINE_ENTRANCE\((\w+),\s*(\w+)")
    with open(TABLE, encoding="utf-8", errors="replace") as fh:
        for line in fh:
            m = pattern.search(line)
            if m:
                out.append((int(m.group(1), 16), m.group(2), m.group(3)))
    return out


def first_entrances():
    seen = {}
    for index, _, scene in entrances():
        seen.setdefault(scene, index)
    return seen


def resolve(place):
    if re.fullmatch(r"0x[0-9A-Fa-f]+", place):
        index = int(place, 16)
        name = next((n for i, n, _ in entrances() if i == index), place)
        return index, name.replace("ENTR_", "")
    if place.startswith("ENTR_"):
        for index, name, _ in entrances():
            if name == place:
                return index, name.replace("ENTR_", "")
        raise SystemExit(f"unknown entrance {place}")
    scenes = first_entrances()
    exact = "SCENE_" + place.upper().replace("SCENE_", "")
    if exact in scenes:
        return scenes[exact], exact.replace("SCENE_", "")
    found = [(i, s) for s, i in scenes.items() if place.upper() in s]
    if not found:
        raise SystemExit(f"unknown place {place}")
    return found[0][0], found[0][1].replace("SCENE_", "")


def port_file(name):
    return os.path.join(qa_play.session_dir(name), "remote.port")


class Remote:
    """Server side of the game's remote interface: the game keeps trying to connect to this port."""

    def __init__(self, name, timeout=20.0):
        port = int(open(port_file(name)).read())
        self.server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.server.bind(("127.0.0.1", port))
        self.server.listen(1)
        self.server.settimeout(timeout)
        try:
            self.conn, _ = self.server.accept()
        except socket.timeout:
            raise SystemExit("the game did not connect (closed, crashed or started without the remote option)")
        self.conn.settimeout(5.0)
        self.buffer = b""
        self.next_id = 0

    def send(self, payload):
        self.next_id += 1
        payload["id"] = self.next_id
        self.conn.sendall(json.dumps(payload).encode() + b"\0")
        end = time.time() + 5.0
        while time.time() < end:
            while b"\0" in self.buffer:
                packet, self.buffer = self.buffer.split(b"\0", 1)
                try:
                    answer = json.loads(packet)
                except ValueError:
                    continue
                if answer.get("id") == self.next_id:
                    return answer.get("status")
            try:
                data = self.conn.recv(4096)
            except socket.timeout:
                break
            if not data:
                raise SystemExit("the game closed the connection (crash?)")
            self.buffer += data
        return "no answer"

    def command(self, text):
        return self.send({"type": "command", "command": text})

    def effect(self, name, *parameters):
        body = {"type": "apply", "name": name}
        if parameters:
            body["parameters"] = [int(p) for p in parameters]
        return self.send({"type": "effect", "effect": body})

    def close(self):
        for s in (self.conn, self.server):
            try:
                s.close()
            except OSError:
                pass


def log_path(name):
    return os.path.join(qa_play.session_dir(name), "logs", "Ship of Harkinian.log")


def log_size(name):
    try:
        return os.path.getsize(log_path(name))
    except OSError:
        return 0


def wait_log(name, start, text, timeout):
    """Waits until the log holds `text` after byte `start`; True when it does."""
    end = time.time() + timeout
    while time.time() < end:
        try:
            with open(log_path(name), "rb") as fh:
                fh.seek(start)
                if text.encode() in fh.read():
                    return True
        except OSError:
            pass
        time.sleep(0.1)
    return False


def parse(args):
    opt = {"adult": False, "night": False, "size": "1280x720", "set": [], "keep": False, "walk": "UP:1200",
           "real": False, "intros": False, "time": None, "do": "", "crop": "", "also": "", "save": ""}
    rest = []
    args = list(args)
    while args:
        a = args.pop(0)
        if a in ("--adult", "--night", "--keep", "--real", "--intros"):
            opt[a[2:]] = True
        elif a == "--child":
            opt["adult"] = False
        elif a == "--day":
            opt["night"] = False
        elif a in ("--size", "--walk", "--do", "--crop", "--also", "--save"):
            opt[a[2:]] = args.pop(0)
        elif a == "--time":
            opt["time"] = int(args.pop(0), 0)
        elif a == "--set":
            opt["set"].append(args.pop(0))
        else:
            rest.append(a)
    return opt, rest


def state_path(name):
    return os.path.join(qa_play.session_dir(name), "session.json")


def wanted_state(opt):
    """What a running session must have been started with to be reused."""
    state = {k: opt[k] for k in ("adult", "night", "size", "set", "real", "intros", "time", "save")}
    state["files"] = [os.path.getmtime(f) for f in (qa_play.EXE,
                                                    os.path.join(qa_play.SHIP, "build", "x64", "soh", "soh.o2r"))]
    return state


def forget(name):
    """The session's options were changed while running: do not reuse it."""
    if os.path.exists(state_path(name)):
        os.remove(state_path(name))


def boot(name, opt):
    """Starts the game in Hyrule Field with the debug save context and waits until it is playable."""
    folder = qa_play.session_dir(name)
    if os.path.exists(os.path.join(folder, "play.pid")):
        pid = qa_play.read_pid(name)
        if alive(pid):
            if os.path.exists(state_path(name)) and json.load(open(state_path(name))) == wanted_state(opt):
                return pid
            qa_play.cmd_stop(name)
        os.remove(os.path.join(folder, "play.pid"))
    forget(name)
    config = os.path.join(folder, "shipofharkinian.json")
    if os.path.exists(config):
        os.remove(config)  # the test profile's own copy: made again from the player's settings
    probe = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    probe.bind(("127.0.0.1", 0))
    port = probe.getsockname()[1]
    probe.close()
    os.makedirs(qa_play.session_dir(name), exist_ok=True)
    with open(port_file(name), "w") as fh:
        fh.write(str(port))
    values = ["gSettings.BootSequence=3", "gGeneral.BetterDebugWarpScreenCurrentScene=0",
              "gGeneral.BetterDebugWarpScreenTopDisplayedScene=0", "gGeneral.BetterDebugWarpScreenPageDownIndex=0",
              f"gGeneral.BetterDebugWarpScreenLinkAge={0 if opt['adult'] else 1}",
              f"gGeneral.BetterDebugWarpScreenNightFlag={1 if opt['night'] else 0}", "gRemote.Sail.Enabled=1",
              "gRemote.Sail.Host=127.0.0.1", f"gRemote.Sail.Port={port}", "gSettings.EnableMultiViewports=0"]
    if not opt["real"]:
        values.append("gSettings.AdvancedResolution.Enabled=0")
    if opt["time"] is not None:
        # The remote interface refuses its own effect for the hour in the debug save, where these sessions start
        values += ["gCheats.FreezeTime=1", f"gGeneral.PrevTime={opt['time']}"]
    skip = 0 if opt["intros"] else 1
    values += [f"gEnhancements.TimeSavers.SkipCutscene.Entrances={skip}",
               f"gEnhancements.TimeSavers.SkipCutscene.Story={skip}",
               f"gEnhancements.TimeSavers.DisableTitleCard={skip}"]
    if opt["save"]:
        saves = os.path.join(folder, "Save")
        if os.path.isdir(os.path.join(opt["save"], "Save")):
            opt["save"] = os.path.join(opt["save"], "Save")  # the whole profile was given
        if os.path.abspath(opt["save"]) != os.path.abspath(saves):
            shutil.copytree(opt["save"], saves, dirs_exist_ok=True)
        values.append("gSettings.BootSequence=2")  # the file selection: the presses below open the first file
    args = ["--size", opt["size"]]
    for kv in values + opt["set"]:
        args += ["--set", kv]
    start = log_size(name)
    qa_play.cmd_start(name, args)
    pid = qa_play.read_pid(name)
    # With the light and the textures off the renderer of OOT Modern never starts: only the menu of the places tells
    off = {f"gSettings.Modern.Render.{x}=0" for x in ("Lighting", "Textures")} <= set(opt["set"])
    if off:
        time.sleep(8)
    if not off and not wait_log(name, start if log_size(name) >= start else 0, "Modern renderer ready", 25):
        # A message box before the game starts (missing files, wrong folder) is only visible in the window
        qa_play.capture(name, pid)
        qa_play.cmd_stop(name)
        raise SystemExit("the game did not start: see the capture above")
    time.sleep(1.5)
    for _ in range(12 if opt["save"] else 8):
        mark = log_size(name)
        hwnd = qa_play.game_window(pid)
        qa_play.post_key(hwnd, qa_play.KEYS["A"], False)
        time.sleep(0.12)
        qa_play.post_key(hwnd, qa_play.KEYS["A"], True)
        if wait_log(name, mark, "Scene Init", 2.0):
            break
    else:
        raise SystemExit("the game did not reach the first scene")
    time.sleep(2.0)
    with open(state_path(name), "w") as fh:
        json.dump(wanted_state(opt), fh)
    return pid


def tap(pid, spec):
    for item in filter(None, spec.split(",")):
        key, _, hold = item.partition(":")
        scans = [qa_play.KEYS[k.upper()] for k in key.split("+")]
        hwnd = qa_play.game_window(pid)
        for s in scans:
            qa_play.post_key(hwnd, s, False)
        time.sleep(int(hold or 120) / 1000.0)
        for s in reversed(scans):
            qa_play.post_key(hwnd, s, True)
        time.sleep(0.15)


def shoot(name, pid):
    shots = os.path.join(qa_play.session_dir(name), "shots")
    os.makedirs(shots, exist_ok=True)
    before = set(os.listdir(shots))
    stdout, sys.stdout = sys.stdout, open(os.devnull, "w")
    try:
        qa_play.capture(name, pid)
    finally:
        sys.stdout.close()
        sys.stdout = stdout
    new = [f for f in os.listdir(shots) if f not in before and f.endswith(".png")]
    return os.path.join(shots, new[0])


def sheets(name, cells, columns=3, rows=3, cell=(640, 360)):
    """[(label, capture)] -> pages of labelled captures."""
    from PIL import Image, ImageDraw, ImageFont
    try:
        font = ImageFont.truetype("arial.ttf", 17)
    except OSError:
        font = ImageFont.load_default()
    out = []
    per = columns * rows
    strip = 22
    height = cell[1] + strip
    for page in range(0, len(cells), per):
        chunk = cells[page:page + per]
        lines = (len(chunk) + columns - 1) // columns
        sheet = Image.new("RGB", (columns * cell[0], lines * height))
        draw = ImageDraw.Draw(sheet)
        for i, (label, path) in enumerate(chunk):
            x, y = (i % columns) * cell[0], (i // columns) * height
            image = Image.open(path).convert("RGB")
            image.thumbnail(cell, Image.LANCZOS)
            sheet.paste(image, (x, y + strip))
            draw.text((x + 4, y + 1), label, fill=(255, 230, 120), font=font)
        path = os.path.join(qa_play.session_dir(name), f"tour-{page // per}.jpg")
        sheet.save(path, quality=88)
        out.append(path)
    return out


def extremes(path):
    """Share of pure white and of black pixels, outside the borders where the HUD is."""
    from PIL import Image
    image = Image.open(path).convert("RGB").resize((320, 180), Image.BILINEAR).crop((40, 45, 280, 165))
    pixels = list(image.getdata())
    white = sum(1 for p in pixels if min(p) >= 244) / len(pixels)
    black = sum(1 for p in pixels if max(p) <= 10) / len(pixels)
    return white, black


def alive(pid):
    import subprocess
    return str(pid) in subprocess.run(["tasklist", "/FI", f"PID eq {pid}"], capture_output=True, text=True).stdout


def enter(remote, name, index):
    """Goes to an entrance. A command sent while the game is still fading in is lost, so it is sent again."""
    for _ in range(3):
        mark = log_size(name)
        remote.command(f"entrance {index:x}")
        if wait_log(name, mark, "Scene Init", 8.0) and wait_log(name, mark, f"Index: {index:#x}", 4.0):
            return True
    return False


def cmd_tour(name, args):
    opt, places = parse(args)
    pid = boot(name, opt)
    remote = Remote(name)
    cells, problems = [], []

    def view(label):
        cells.append((label, shoot(name, pid)))
        if opt["also"]:
            cvar, _, value = opt["also"].partition("=")
            remote.command(f"set {cvar} {value}")
            time.sleep(0.6)
            cells.append((f"{label} {cvar.rsplit('.', 1)[-1]}={value}", shoot(name, pid)))
            remote.command(f"set {cvar} 0")
            time.sleep(0.2)

    for place in places:
        index, label = resolve(place)
        if not enter(remote, name, index):
            problems.append(f"{label}: scene did not load")
            if not alive(pid):
                problems.append(f"CRASH entering {label} (0x{index:03X})")
                break
            continue
        time.sleep(2.6)
        try:
            if opt["do"]:
                run_commands(remote, opt["do"])
                time.sleep(1.5)
            view(label)
            if opt["walk"]:
                tap(pid, opt["walk"])
                time.sleep(0.5)
                view(label + " +")
        except SystemExit:
            problems.append(f"CRASH in {label} (0x{index:03X})")
            break
    remote.close()
    if not opt["keep"] and alive(pid):
        qa_play.cmd_stop(name)
    for path in sheets(name, cells):
        print(path)
    for label, path in cells:
        white, black = extremes(path)
        if white > 0.03 or black > 0.6:
            print(f"  {label}: {white:.0%} burnt, {black:.0%} black")
    print(f"{len(cells)} captures; problems: {problems or 'none'}")
    qa_play.cmd_log(name, 6)


def run_commands(remote, text):
    for command in filter(None, (c.strip() for c in text.split(";"))):
        status = remote.command(command)
        if status != "success":
            print(f"command '{command}': {status}")


def cmd_variants(name, args):
    """One place, one camera, several sets of options."""
    opt, rest = parse(args)
    pid = boot(name, opt)
    remote = Remote(name)
    index, label = resolve(rest[0])
    enter(remote, name, index)
    time.sleep(2.6)
    if opt["walk"]:
        tap(pid, opt["walk"])
    if opt["do"]:
        run_commands(remote, opt["do"])
        time.sleep(1.5)
    cells = []
    forget(name)
    for variant in rest[1:]:
        title, _, values = variant.partition(":")
        run_commands(remote, ";".join("set " + kv.replace("=", " ", 1) for kv in filter(None, values.split(","))))
        time.sleep(0.9)
        path = shoot(name, pid)
        if opt["crop"]:
            from PIL import Image
            box = [float(v) for v in opt["crop"].split(",")]
            image = Image.open(path)
            w, h = image.size
            image = image.crop((int(box[0] * w), int(box[1] * h), int(box[2] * w), int(box[3] * h)))
            path = path[:-4] + "-crop.png"
            image.save(path)
        cells.append((f"{label}: {title}", path))
    remote.close()
    if not opt["keep"]:
        qa_play.cmd_stop(name)
    for path in sheets(name, cells, columns=2, rows=3, cell=(960, 540)):
        print(path)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    cmd = sys.argv[1]
    if cmd == "scenes":
        want = sys.argv[2].upper() if len(sys.argv) > 2 else ""
        for scene, index in first_entrances().items():
            if want in scene:
                print(f"0x{index:03X} {scene}")
        return 0
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    if cmd == "stop":
        for name in sys.argv[2:]:
            qa_play.cmd_stop(name)
            os.remove(os.path.join(qa_play.session_dir(name), "play.pid"))
        return 0
    name, rest = sys.argv[2], sys.argv[3:]
    if cmd == "tour":
        cmd_tour(name, rest)
    elif cmd == "variants":
        cmd_variants(name, rest)
    elif cmd == "boot":
        opt, _ = parse(rest)
        boot(name, opt)
        print(f"session {name} ready")
    elif cmd in ("cmd", "fx"):
        remote = Remote(name)
        if cmd == "cmd":
            for text in rest:
                print(text, "->", remote.command(text))
        else:
            print(rest[0], "->", remote.effect(rest[0], *rest[1:]))
        time.sleep(0.2)
        remote.close()
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
