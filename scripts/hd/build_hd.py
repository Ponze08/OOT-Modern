"""Redraws the pictures of the game in high resolution on this computer, from the player's own extracted copy.

usage: python -I scripts/hd/build_hd.py [--collected FILE ...] [--all] [--again FILE] [--only TEXT] [--jobs N] [--out FILE]

The result (runtime/oot-modern-hd.bin) is for this computer only: it is made from the game's art and must not be
shared. Run it again after playing with Render.CollectPictures on to add what the game showed and was still missing.
"""
import argparse
import collections
import multiprocessing
import os
import struct
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
MODELS = os.path.join(ROOT, "build", "hd", "models")
ARCHIVE = os.path.join(ROOT, "Shipwright", "build", "x64", "soh", "oot.o2r")
MAGIC = b"OMHD0001"
ENTRY = struct.Struct("<Q4HQ2I")
SAVE_EVERY = 180  # seconds: an interrupted run goes on from here

redraw = None


def start_worker():
    global redraw
    import hd_net
    import hd_redraw
    redraw = hd_redraw.Redrawer(hd_net.DrawingNet(os.path.join(MODELS, "RealESRGAN_x4plus_anime_6B.pth")),
                                hd_net.PhotoNet(os.path.join(MODELS, "realesr-general-x4v3.pth")))


def work(task):
    import numpy as np
    hashes, pictures, wrap, kind, scale, surface = task
    done = []
    for h, rgba in zip(hashes, pictures):
        big = redraw(rgba[None], wrap, kind)[0]
        if scale > 4:
            big = redraw.again(big, wrap, scale, surface, h)
        channels = 3 if big[..., 3].min() == 255 else 4
        packed = zlib.compress(np.ascontiguousarray(big[..., :channels]).tobytes(), 6)
        done.append((h, rgba.shape[1], rgba.shape[0], big.shape[1], big.shape[0], channels, packed))
    return done


def read_pack(path):
    entries = {}
    with open(path, "rb") as fh:
        magic, count, recipe = struct.unpack("<8s2I", fh.read(16))
        if magic != MAGIC:
            return {}, 0
        table = [ENTRY.unpack(fh.read(ENTRY.size)) for _ in range(count)]
        for h, sw, sh, w, hh, offset, size, channels in table:
            fh.seek(offset)
            entries[h] = (h, sw, sh, w, hh, channels, fh.read(size))
    return entries, recipe


def write_pack(path, entries, recipe):
    rows = [entries[h] for h in sorted(entries)]
    offset = 16 + ENTRY.size * len(rows)
    temporary = path + ".tmp"
    with open(temporary, "wb") as fh:
        fh.write(struct.pack("<8s2I", MAGIC, len(rows), recipe))
        for h, sw, sh, w, hh, channels, packed in rows:
            fh.write(ENTRY.pack(h, sw, sh, w, hh, offset, len(packed), channels))
            offset += len(packed)
        for row in rows:
            fh.write(row[6])
    try:
        os.replace(temporary, path)
    except PermissionError:  # the game keeps the file open while it runs
        return False
    return True


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--collected", nargs="*", default=[])
    parser.add_argument("--all", action="store_true", help="make again what is already in the file")
    parser.add_argument("--again", default="", help="make again the pictures named in this file, one per line")
    parser.add_argument("--only", default="", help="only pictures whose name contains this text")
    parser.add_argument("--jobs", type=int, default=max(2, (os.cpu_count() or 4) * 5 // 8))
    parser.add_argument("--out", default=os.path.join(ROOT, "runtime", "oot-modern-hd.bin"))
    options = parser.parse_args()
    os.makedirs(os.path.dirname(os.path.abspath(options.out)), exist_ok=True)
    os.environ["OPENBLAS_NUM_THREADS"] = "1"
    import numpy as np
    import hd_assets
    import hd_materials
    import hd_redraw
    recipe_now = hd_redraw.RECIPE | hd_redraw.DEEP_RECIPE << 8

    start = time.time()
    entries = {}
    for path in (options.out, options.out + ".tmp"):  # .tmp: finished while the game was open
        try:
            found, recipe = read_pack(path)
        except (OSError, struct.error):
            continue
        if recipe & 255 == hd_redraw.RECIPE and all(len(r[6]) for r in found.values()):
            deep = recipe >> 8 == hd_redraw.DEEP_RECIPE
            entries.update((h, r) for h, r in found.items() if deep or r[3] <= r[1] * hd_redraw.SCALE)
    again = set(open(options.again, encoding="utf-8").read().split()) if options.again else ()
    pictures = []
    density = {}
    if os.path.exists(ARCHIVE):
        # Of the Japanese letters only the Latin ones and hiragana: title, timer and name entry of every version
        skip = lambda n: "/kanji/" in n and "gMsgKanji82" not in n or options.only not in n
        archive = hd_assets.Archive(ARCHIVE)
        pictures += archive.pictures(skip)
        density = archive.density()
    for path in options.collected:
        pictures += [p for p in hd_assets.collected(path) if options.only in p.name]
    care = {name: surface for surface, name in map(str.split, hd_assets.lines_of("surfaces.txt"))}
    care = {p.hash: care[p.name] for p in pictures if p.name in care}
    wanted = {}  # the same picture may be in several places
    for p in pictures:
        plain = int(np.ptp(p.rgba, (0, 1)).max()) < 8
        scale = 4 if plain else hd_redraw.times(density.get(p.name, 1.0), p.rgba.shape[0] * p.rgba.shape[1])
        wanted[p.hash] = max(wanted.get(p.hash, 4), scale)
    groups = collections.defaultdict(list)
    seen = set()
    for p in pictures:
        there = p.hash in entries and entries[p.hash][3] >= entries[p.hash][1] * wanted[p.hash]
        if p.hash in seen or (there and not options.all and p.name not in again):
            continue
        seen.add(p.hash)
        groups[(p.wrap or hd_redraw.guess_wrap(p.rgba), hd_redraw.classify(p.name), wanted[p.hash],
                care.get(p.hash, ""))].append(p)
    tasks = []
    for (wrap, kind, scale, surface), found in groups.items():
        found.sort(key=lambda p: -p.rgba.size)
        batch, size = [], 0
        for p in found:
            batch.append(p)
            size += (p.rgba.size // 4 + 1500) * (16 if scale > 4 else 1)
            if size > 60000:
                tasks.append((size, batch, wrap, kind, scale, surface))
                batch, size = [], 0
        if batch:
            tasks.append((size, batch, wrap, kind, scale, surface))
    tasks.sort(key=lambda t: -t[0])
    tasks = [([p.hash for p in t[1]], [p.rgba for p in t[1]], *t[2:]) for t in tasks]
    print(f"{len(seen)} pictures to draw, {len(entries)} already there", flush=True)
    if tasks:
        context = multiprocessing.get_context("spawn")
        with context.Pool(min(options.jobs, len(tasks)), start_worker) as pool:
            if os.name == "nt":  # the computer stays usable meanwhile
                import ctypes
                for child in multiprocessing.active_children():
                    handle = ctypes.windll.kernel32.OpenProcess(0x0200, False, child.pid)
                    ctypes.windll.kernel32.SetPriorityClass(handle, 0x4000)
                    ctypes.windll.kernel32.CloseHandle(handle)
            done, saved = 0, time.time()
            for number, rows in enumerate(pool.imap_unordered(work, tasks), 1):
                entries.update((r[0], r) for r in rows)
                done += len(rows)
                if number % 40 == 0 or number == len(tasks):
                    print(f"{done}/{len(seen)} in {time.time() - start:.0f} s", flush=True)
                if time.time() - saved > SAVE_EVERY:
                    write_pack(options.out, entries, recipe_now)
                    saved = time.time()
    # What the pictures of the characters are made of, in the spare bits of the number of channels
    known = {name: hd_materials.NAMES[kind] for kind, name in map(str.split, hd_assets.lines_of("materials.txt"))}
    for p in pictures:
        if p.hash in entries:
            made = hd_materials.material(p.name, p.rgba, known)
            strands = hd_materials.direction(p.rgba) if made == hd_materials.HAIR else 0
            row = entries[p.hash]
            entries[p.hash] = (*row[:5], row[5] & 0xFF | made << 8 | strands << 16, row[6])
    if not write_pack(options.out, entries, recipe_now):
        sys.exit(f"{options.out} is in use: close the game and run this again (nothing is drawn twice).")
    print(f"{len(entries)} pictures, {sum(len(r[6]) for r in entries.values()) / 1e6:.0f} MB: {options.out}")


if __name__ == "__main__":
    main()
