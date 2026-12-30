"""Reads the pictures of the game from the locally extracted archive (oot.o2r) the way the game decodes them."""
import collections
import os
import re
import struct
import zipfile

import numpy as np

RGBA32, RGBA16, CI4, CI8, I4, I8, IA4, IA8, IA16 = range(1, 10)
WRAP, MIRROR, CLAMP = 0, 1, 2
HEADER = 0x40

_P64 = np.uint64(0x9E3779B97F4A7C15)
_powers = np.ones(1, np.uint64)


def picture_hash(rgba):
    """The same number as Fast::HdHash (libultraship, src/fast/hd_textures.cpp)."""
    global _powers
    h, w = rgba.shape[:2]
    count = w * h
    if len(_powers) < count + 1:
        steps = np.full(count + 1, _P64, np.uint64)
        steps[0] = 1
        _powers = np.multiply.accumulate(steps)
    px = np.ascontiguousarray(rgba).view("<u4").reshape(-1).astype(np.uint64)
    total = np.uint64((w << 32) | h) * _powers[count:count + 1]
    total = total + np.add.reduce(px * _powers[:count][::-1])
    total ^= total >> np.uint64(32)
    total *= _P64
    total ^= total >> np.uint64(29)
    return int(total[0])


def _crc_table():
    table = []
    for i in range(256):
        c = i << 56
        for _ in range(8):
            c = ((c << 1) ^ 0x42F0E1EBA9EA3693 if c >> 63 else c << 1) & 0xFFFFFFFFFFFFFFFF
        table.append(c)
    return table


_CRC = _crc_table()


def path_hash(path):
    c = 0xFFFFFFFFFFFFFFFF
    for b in path.encode():
        c = _CRC[(c >> 56) ^ b] ^ ((c << 8) & 0xFFFFFFFFFFFFFFFF)
    return c


def colors16(data):
    v = (data[0::2].astype(np.uint32) << 8) | data[1::2]
    part = lambda s: (v >> s & 31) * 255 // 31
    return np.stack([part(11), part(6), part(1), (v & 1) * 255], -1).astype(np.uint8)


def decode(kind, w, h, data, palette=None):
    """RGBA picture (h, w, 4), or None when the data does not fit."""
    count = w * h
    if kind in (CI4, I4, IA4):
        if len(data) * 2 < count:
            return None
        nib = np.stack([data >> 4, data & 15], -1).reshape(-1)[:count]
    elif len(data) < count * {RGBA32: 4, RGBA16: 2, IA16: 2}.get(kind, 1):
        return None
    if kind == RGBA32:
        out = data[:count * 4].reshape(-1, 4)
    elif kind == RGBA16:
        out = colors16(data[:count * 2])
    elif kind in (CI4, CI8):
        index = nib if kind == CI4 else data[:count]
        if palette is None or int(index.max()) >= len(palette):
            return None
        out = palette[index]
    elif kind in (I4, I8):
        v = nib * 17 if kind == I4 else data[:count]
        out = np.stack([v] * 4, -1)
    elif kind == IA4:
        out = np.stack([(nib >> 1) * 0x24] * 3 + [(nib & 1) * 255], -1)
    elif kind == IA8:
        v = data[:count]
        out = np.stack([(v >> 4) * 17] * 3 + [(v & 15) * 17], -1)
    else:
        v = data[:count * 2].reshape(-1, 2)
        out = np.stack([v[:, 0]] * 3 + [v[:, 1]], -1)
    return np.ascontiguousarray(out.reshape(h, w, 4).astype(np.uint8))


class Picture:
    __slots__ = ("name", "kind", "rgba", "wrap", "hash")

    def __init__(self, name, kind, rgba, wrap):
        self.name, self.kind, self.rgba, self.wrap = name, kind, rgba, wrap
        self.hash = picture_hash(rgba)


def lines_of(file):
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), file), encoding="utf-8") as fh:
        return [line.strip() for line in fh if line.strip() and not line.startswith("#")]


def without_frame(rgba):
    """Skies and painted rooms end with a few plain columns and rows that are never shown: the picture goes on there
    instead, or the frame would leave a mark along the joints between them."""
    rgba = rgba.copy()
    for axis in (1, 0):
        lines = rgba if axis == 0 else rgba.transpose(1, 0, 2)
        last = len(lines) - 1
        while last > len(lines) - 8 and (lines[last] == lines[-1, -1]).all():
            last -= 1
        if 0 < len(lines) - 1 - last < 7:
            lines[last + 1:] = lines[last]
    return rgba


class Archive:
    # Commands followed by a 64-bit hash of the file they name
    LONG = (0x20, 0x31, 0x32, 0x33, 0x35, 0x36)

    def __init__(self, path):
        self.zip = zipfile.ZipFile(path)
        self.textures = {}
        self.by_hash = {}
        self.wraps = collections.defaultdict(set)
        self.palettes = collections.defaultdict(set)  # texture -> {(palette file, bank)}
        self.free_palettes = collections.defaultdict(set)  # folder -> palettes used by pictures chosen by the code
        self.seen_palettes = collections.defaultdict(set)  # pairs that only show while playing (palettes.txt)
        for line in lines_of("palettes.txt"):
            texture, palette, bank = line.split()
            self.seen_palettes[texture].add((palette, int(bank)))
        self.shapes = {}  # hash -> file of the points of the places
        self.points = {}
        self.faces = collections.defaultdict(list)  # texture -> [(position and texel of 3 points)], places only
        lists = []
        for info in self.zip.infolist():
            if info.file_size <= HEADER + 16:
                continue
            with self.zip.open(info) as fh:
                head = fh.read(HEADER + 16)
            kind = head[4:8]
            if kind == b"XETO":
                t, w, h, size = struct.unpack("<4I", head[HEADER:HEADER + 16])
                self.textures[info.filename] = (t, w, h, size)
                self.by_hash[path_hash(info.filename)] = info.filename
            elif kind == b"RRAO" and info.filename.startswith("scenes/"):
                self.shapes[path_hash(info.filename)] = info.filename
            elif kind == b"TLDO":
                lists.append(info.filename)
        for name in lists:
            self._scan(name)

    def data(self, name):
        raw = self.zip.read(name)
        size = self.textures[name][3]
        return np.frombuffer(raw, np.uint8, count=min(size, len(raw) - HEADER - 16), offset=HEADER + 16)

    def _scan(self, name):
        words = np.frombuffer(self.zip.read(name), "<u4", offset=HEADER).tolist()
        folder = name.rsplit("/", 1)[0]
        image = loaded = tlut = None
        pending = False
        place = name.startswith("scenes/")
        held, tiles, corner = {}, {}, {}  # pictures in the texture memory, tiles, loaded points
        scale, both = (1.0, 1.0), False  # of the texture; the surface shows two pictures at once
        i = 2 if words and words[0] & 0xFFFFFF00 == 0xFFFFFF00 else 0
        while i + 1 < len(words):
            w0, w1 = words[i], words[i + 1]
            op = w0 >> 24
            i += 2
            if op in self.LONG:
                if i + 1 >= len(words):
                    break
                if op == 0x20:
                    image = self.by_hash.get((words[i] << 32) | words[i + 1])
                elif op == 0x32 and place:
                    points = self._points((words[i] << 32) | words[i + 1])
                    count = w0 >> 12 & 0xFF
                    for k in range(count):
                        corner[(w0 >> 1 & 0x7F) - count + k] = points[w1 // 16 + k] if w1 // 16 + k < len(points) else None
                i += 2
            elif op == 0xFD:
                image = "?"  # an address set by the code
            elif op == 0xF0:
                tlut = image
            elif op in (0xF3, 0xF4):
                loaded, pending = image, True
                held[tiles.get(w1 >> 24 & 7, (0,))[0]] = image
            elif op == 0xD7:
                scale = (w1 >> 16) / 65536, (w1 & 0xFFFF) / 65536
            elif op == 0xFC:
                both = 2 in (w0 >> 20 & 15, w0 >> 15 & 31, w0 >> 5 & 15, w0 & 31, w1 >> 28, w1 >> 24 & 15, w1 >> 15 & 7,
                             w1 >> 6 & 7)
            elif op in (5, 6) and place:
                for word in (w0, w1)[:op - 4]:
                    three = [corner.get((word >> s & 0xFF) // 2) for s in (16, 8, 0)]
                    if any(c is None for c in three):
                        continue
                    for number in range(1 + both):
                        memory, su, sv = tiles.get(number, (None, 0, 0))
                        if held.get(memory) in self.textures:
                            u, v = scale[0] * su, scale[1] * sv
                            self.faces[held[memory]].append([(*c[:3], c[4] * u, c[5] * v) for c in three])
            if op == 0xF5 and place:
                shift = lambda n: 2.0 ** -n if n <= 10 else 2.0 ** (16 - n)
                tiles[w1 >> 24 & 7] = (w0 & 0x1FF, shift(w1 & 15) / 32, shift(w1 >> 10 & 15) / 32)
            if op == 0xF5 and pending and (w1 >> 24) & 7 != 7:
                pending = False
                if loaded is None:
                    continue
                indexed = (w0 >> 21) & 7 == 2
                bank = (w1 >> 20) & 15
                if loaded == "?":
                    if indexed and tlut in self.textures:
                        self.free_palettes[folder].add((tlut, bank))
                    continue
                axis = lambda cm, mask: CLAMP if cm & 2 or mask == 0 else MIRROR if cm & 1 else WRAP
                self.wraps[loaded].add((axis((w1 >> 8) & 3, (w1 >> 4) & 15), axis((w1 >> 18) & 3, (w1 >> 14) & 15)))
                if indexed and tlut in self.textures:
                    self.palettes[loaded].add((tlut, bank))

    def _points(self, number):
        name = self.shapes.get(number)
        if name is None:
            return []
        if name not in self.points:
            raw = self.zip.read(name)
            kind, count = struct.unpack_from("<2I", raw, HEADER)
            self.points[name] = (np.frombuffer(raw, "<i2", count * 8, HEADER + 8).reshape(-1, 8).tolist()
                                 if kind == 25 else [])
        return self.points[name]

    def density(self):
        """Texels of each picture per unit of the world (Link is about 60 tall), over half of the surface it covers."""
        out = {}
        for name, faces in self.faces.items():
            f = np.array(faces, np.float32)
            a, b = f[:, 1] - f[:, 0], f[:, 2] - f[:, 0]
            area = np.linalg.norm(np.cross(a[:, :3], b[:, :3]), axis=1) / 2
            texels = np.abs(a[:, 3] * b[:, 4] - a[:, 4] * b[:, 3]) / 2
            good = (area >= 1) & (texels > area * 1e-5)  # not the faces painted with one texel or one line
            if good.any():
                density = np.sqrt(texels[good] / area[good])
                order = np.argsort(density)
                covered = np.cumsum(area[good][order])
                out[name] = float(density[order][np.searchsorted(covered, covered[-1] / 2)])
        return out

    def _palette(self, name, bank, kind):
        t, w, h, _ = self.textures[name]
        if t != RGBA16:
            return None
        colors = colors16(self.data(name))
        if kind == CI4:
            first = bank * 16 if len(colors) >= (bank + 1) * 16 else 0
            colors = colors[first:first + 16]
        return colors

    def pictures(self, skip):
        """Every picture of the archive, once per palette it is shown with."""
        tluts = collections.defaultdict(list)
        for name in self.textures:
            if "TLUT" in name:
                tluts[name.rsplit("/", 1)[0]].append(name)
        seen = set()
        for name, (kind, w, h, _) in self.textures.items():
            if "TLUT" in name or w < 2 or h < 2 or w * h > 512 * 512 or skip(name):
                continue
            wraps = self.wraps.get(name)
            wrap = next(iter(wraps)) if wraps and len(wraps) == 1 else None
            data = self.data(name)
            if kind in (CI4, CI8):
                folder = name.rsplit("/", 1)[0]
                choices = self.palettes.get(name)
                if not choices:
                    own = re.sub(r"(Tex)?(_\w+)?$", "", name)
                    named = [t for t in tluts[folder] if t.startswith(own)]
                    if not named:  # the rooms painted around the player: each picture has a palette of its own
                        painted = re.sub(r"(\d*)Bg$", r"Bg\1", own.replace("_static/", "_pal_static/")) + "TLUT"
                        named = [painted] if painted in self.textures else []
                    choices = ({(t, 0) for t in named} or self.free_palettes.get(folder)
                               or {(t, 0) for t in tluts[folder] + tluts[re.sub("_static$", "_pal_static", folder)]}
                               or {(t, 0) for t in tluts.get("objects/gameplay_keep", [])})
                choices = choices | {c for c in self.seen_palettes.get(name, ()) if c[0] in self.textures}
                # The code changes the eyes and the mouths of the characters: every palette that may be theirs
                face = re.search("Eye|Mouth", name)
                if face and folder.startswith("objects/"):
                    own = [t for t in tluts[folder] if face[0] in t]
                    choices = choices | {(t, 0) for t in own or (tluts[folder] if len(tluts[folder]) <= 6 else ())}
                looks = [decode(kind, w, h, data, self._palette(t, bank, kind)) for t, bank in sorted(choices)]
            else:
                looks = [decode(kind, w, h, data)]
            for rgba in looks:
                if rgba is None:
                    continue
                picture = Picture(name, kind, rgba, wrap)
                if picture.hash not in seen:
                    seen.add(picture.hash)
                    if name.startswith("textures/vr_"):
                        picture.rgba = without_frame(rgba)
                    yield picture


def collected(path):
    """Pictures written by the game itself (Render.CollectPictures)."""
    with open(path, "rb") as fh:
        blob = fh.read()
    at, seen = 0, set()
    while at + 16 <= len(blob):
        w, h, wrap, length = struct.unpack_from("<4I", blob, at)
        at += 16
        name = blob[at:at + length].decode("utf-8", "replace")
        at += length
        if w == 0 or h == 0 or at + w * h * 4 > len(blob):
            break
        rgba = np.frombuffer(blob, np.uint8, w * h * 4, at).reshape(h, w, 4).copy()
        at += w * h * 4
        if name == "memory" and w * h <= 64 * 64:
            continue  # the shadow of a character, drawn by the game and different in every frame
        axis = lambda cm: CLAMP if cm & 2 else MIRROR if cm & 1 else WRAP
        picture = Picture(name, 0, rgba, None if name in ("room", "memory") else (axis(wrap & 255), axis(wrap >> 8)))
        if picture.hash not in seen:
            seen.add(picture.hash)
            yield picture
