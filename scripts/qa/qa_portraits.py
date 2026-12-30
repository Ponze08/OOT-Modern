"""Close-ups of the characters (Windows): the game looks at the player or at the characters nearest to the player.

usage: python -I scripts/qa/qa_portraits.py <name> [options of qa_remote.py] <place>:<who>[,<who>...] ...
  who: 0 the player, 1 the nearest character or creature, 2 the next one...
  --views close/turn[,close/turn...]   distance in units (0: whole body) and degrees from the front
                                       (default 0/25,46/25)
Captures: runtime/_qa/play-<name>/shots; sheet: runtime/_qa/play-<name>/portraits.jpg
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import qa_play  # noqa: E402
import qa_remote  # noqa: E402

CVAR = "gSettings.Modern.Render.Portrait."


def main():
    from PIL import Image, ImageDraw
    name, args = sys.argv[1], sys.argv[2:]
    views = "0/25,46/25"
    if "--views" in args:
        at = args.index("--views")
        views = args[at + 1]
        del args[at:at + 2]
    views = [tuple(v.split("/")) for v in views.split(",")]
    opt, places = qa_remote.parse(args)
    pid = qa_remote.boot(name, opt)
    remote = qa_remote.Remote(name)
    cells = []
    for place in places:
        place, _, who = place.partition(":")
        index, label = qa_remote.resolve(place)
        if not qa_remote.enter(remote, name, index):
            print(label, "did not load")
            continue
        time.sleep(3.4)
        remote.command("no_ui 1")
        if opt["do"]:
            qa_remote.run_commands(remote, opt["do"])
        for number in (who or "0").split(","):
            mark = qa_remote.log_size(name)
            remote.command(f"set {CVAR}Who {int(number) + 1}")
            qa_remote.wait_log(name, mark, "portrait of actor", 3.0)
            time.sleep(0.6)  # the view moves there
            for close, turn in views:
                remote.command(f"set {CVAR}Close {close}")
                remote.command(f"set {CVAR}Turn {turn}")
                time.sleep(0.45)
                cells.append((f"{label}:{number} {close}/{turn}", qa_remote.shoot(name, pid)))
        remote.command(f"set {CVAR}Who 0")
    remote.close()
    if not opt["keep"]:
        qa_play.cmd_stop(name)
    columns = 4 if len(views) % 2 == 0 else 3
    w, h = 480, 360
    sheet = Image.new("RGB", (columns * w, -(-len(cells) // columns) * h))
    for i, (label, path) in enumerate(cells):
        picture = Image.open(path).convert("RGB")
        side = picture.height * w // h
        x = (picture.width - side) // 2
        cell = picture.crop((x, 0, x + side, picture.height)).resize((w, h), Image.LANCZOS)
        ImageDraw.Draw(cell).text((4, 2), label, fill=(255, 255, 0))
        sheet.paste(cell, (i % columns * w, i // columns * h))
    out = os.path.join(qa_play.session_dir(name), "portraits.jpg")
    sheet.save(out, quality=92)
    print(len(cells), "captures:", out)


if __name__ == "__main__":
    main()
