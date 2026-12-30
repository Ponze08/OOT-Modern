"""Redraws one group of game pictures at four times their size, keeping their design and colours.

Colour and transparency are redrawn apart: transparent texels first take the colour of what is next to them, so no dark
or bright rim appears around cut-out art. The result is then corrected so that, reduced to the original size, it has
the colours of the original.

The pictures of the places that are stretched over large surfaces are redrawn a second time, up to 16 times their size.
On an already clean picture the network finds nothing to add, so it is first given a light grain, which it turns into
the fine detail of earth, stone and moss; along the fibres of wood and grass the grain is drawn out into streaks.
"""
import numpy as np

SCALE = 4
PAD = 8
RECIPE = 3  # raise when the results change: pictures made by an older recipe are made again
DEEP_RECIPE = 1  # the same for those redrawn twice

# Kinds of picture
LETTERS, ART, FIGURE, PLACE, PANEL, SIGN = "letters", "art", "figure", "place", "panel", "sign"
TINY = 128  # texels: smaller pictures are only enlarged, unless they are letters
# Share of the "drawing" network, the rest comes from the "photo" one
DRAWING = {LETTERS: 1.0, ART: 0.4, FIGURE: 0.0, PLACE: 0.0, PANEL: 0.0}
# Shapes of a few texels (arrow and marks of the text boxes, " ' * , - . : ; and the skull of the map): the networks
# invent strokes in them
SIGNS = ("gMessageArrow", "gMessageContinueTriangle", "gMessageEndSquare", "gMsgChar22", "gMsgChar27", "gMsgChar2A",
         "gMsgChar2C", "gMsgChar2D", "gMsgChar2E", "gMsgChar3A", "gMsgChar3B", "gMapBossIcon")


def classify(name):
    file = name.rsplit("/", 1)[-1]
    if file.startswith(SIGNS):
        return SIGN
    if file.startswith("gMagicMeterFill"):  # a shade
        return ART
    if file.startswith(("gMsgChar23", "gMsgChar2B")):  # crossing strokes: # +
        return FIGURE
    if name.startswith("textures/"):
        group = name.split("/")[1]
        if group in ("nes_font_static", "kanji", "do_action_static", "message_static", "map_name_static",
                     "nintendo_rogo_static", "message_texture_static", "map_i_static", "map_48x85_static", "map_grand_static",
                     "parameter_static") or group.startswith("item_name"):
            return LETTERS
        if group.startswith("vr_") or "Pause" in file and "Cursor" not in file or "FileSelWindow" in file:
            return PANEL
        if group in ("icon_item_field_static",):
            return PANEL if "WorldMapImage" in file else ART
        return ART
    if "TitleCard" in file or "place_title_cards" in name:
        return LETTERS
    if name in ("room", "memory"):  # pre-rendered rooms
        return PANEL
    if name.startswith("scenes/"):
        return PLACE
    return FIGURE


def pad(x, wrap):
    """(batch, h, w, c) with PAD texels around, continuing the picture the way the game repeats it."""
    modes = ("wrap", "symmetric", "edge")
    x = np.pad(x, ((0, 0), (PAD, PAD), (0, 0), (0, 0)), mode=modes[wrap[1]])
    return np.pad(x, ((0, 0), (0, 0), (PAD, PAD), (0, 0)), mode=modes[wrap[0]])


def guess_wrap(rgba):
    """Repeats when the opposite edges continue each other; otherwise the edge texels go on outside."""
    f = rgba.astype(np.float32)
    def axis(a):
        inner = np.abs(np.diff(a, axis=0)).mean()
        return 0 if np.abs(a[0] - a[-1]).mean() <= inner * 1.4 + 1.0 else 2
    return axis(f.transpose(1, 0, 2)), axis(f)


def bleed(rgb, alpha):
    """Transparent texels take the colour of the nearest visible ones."""
    if alpha.min() > 0:
        return rgb
    weight = (alpha > 0).astype(np.float32)
    color = rgb * weight
    known = weight.copy()
    for _ in range(max(rgb.shape[1:3])):
        if known.min() > 0:
            break
        c = np.pad(color * known, ((0, 0), (1, 1), (1, 1), (0, 0)))
        k = np.pad(known, ((0, 0), (1, 1), (1, 1), (0, 0)))
        cs = sum(c[:, dy:dy + rgb.shape[1], dx:dx + rgb.shape[2]] for dy in range(3) for dx in range(3))
        ks = sum(k[:, dy:dy + rgb.shape[1], dx:dx + rgb.shape[2]] for dy in range(3) for dx in range(3))
        new = (known == 0) & (ks > 0)
        color = np.where(new, cs / np.maximum(ks, 1e-6), color)
        known = np.where(new, 1.0, known).astype(np.float32)
        if not new.any():
            break
    return color.astype(np.float32)


def _weights():
    """B-spline (soft) and Catmull-Rom (sharp) weights of the 4 texels around each of the SCALE positions."""
    t = (np.arange(SCALE, dtype=np.float32) + 0.5) / SCALE - 0.5
    base = np.floor(t).astype(int)
    f = t - base
    soft = np.stack([(1 - f) ** 3, 3 * f ** 3 - 6 * f ** 2 + 4, -3 * f ** 3 + 3 * f ** 2 + 3 * f + 1, f ** 3], -1) / 6
    sharp = np.stack([f * (-0.5 + f * (1 - 0.5 * f)), 1 + f * f * (-2.5 + 1.5 * f), f * (0.5 + f * (2 - 1.5 * f)),
                      f * f * (-0.5 + 0.5 * f)], -1)
    return base, soft.astype(np.float32), sharp.astype(np.float32)


_BASE, _SOFT, _SHARP = _weights()


def enlarge(x, soft):
    """Cubic enlargement of a padded picture (batch, h, w, c); the outermost 2 texels are not reliable."""
    weights = _SOFT if soft else _SHARP
    for axis in (1, 2):
        n = x.shape[axis]
        at = np.arange(n)
        parts = []
        for s in range(SCALE):
            line = 0
            for k in range(4):
                line = line + np.take(x, np.clip(at + _BASE[s] + k - 1, 0, n - 1), axis) * weights[s, k]
            parts.append(line)
        x = np.stack(parts, axis + 1)
        shape = list(x.shape)
        shape[axis:axis + 2] = [n * SCALE]
        x = x.reshape(shape)
    return x


def reduce(x):
    n, h, w, c = x.shape
    return x.reshape(n, h // SCALE, SCALE, w // SCALE, SCALE, c).mean((2, 4))


def times(density, texels):
    """How many times larger a picture of the places has to be, from its texels per unit of the world and its size."""
    return SCALE if density >= 0.3 or texels <= TINY else 16 if density < 0.13 and texels <= 64 * 64 else 8


def _haze(x, radius):
    """Gaussian blur of (h, w, c), going on at the opposite side."""
    h, w = x.shape[:2]
    fade = np.exp(-2 * (np.pi * radius) ** 2 * (np.fft.fftfreq(h)[:, None] ** 2 + np.fft.rfftfreq(w)[None] ** 2))
    return np.fft.irfft2(np.fft.rfft2(x, axes=(0, 1)) * fade[..., None], (h, w), (0, 1)).astype(np.float32)


def _direction(tensor):
    """Direction in which the picture changes least, and how clearly (0..1)."""
    d = tensor[..., 0] - tensor[..., 1]
    clear = np.sqrt(d * d + 4 * tensor[..., 2] ** 2) / (tensor[..., 0] + tensor[..., 1] + 1e-6)
    return 0.5 * np.arctan2(2 * tensor[..., 2], d) + np.pi / 2, clear


def grain(x, seed, fibrous, strength):
    """(h, w, 3) with a light grain, stronger where the picture is livelier."""
    h, w = x.shape[:2]
    light = x @ np.array([0.299, 0.587, 0.114], np.float32)
    noise = np.random.default_rng(seed).standard_normal((h, w)).astype(np.float32)
    dots, large = _haze(noise[..., None], 0.5)[..., 0], _haze(noise[::-1, ::-1, None], 1.3)[..., 0]
    g = dots / dots.std() + large / large.std() * 0.4
    if fibrous:
        s = _haze(light[..., None], 1)[..., 0]
        gx, gy = np.roll(s, -1, 1) - np.roll(s, 1, 1), np.roll(s, -1, 0) - np.roll(s, 1, 0)
        tensor = _haze(np.stack([gx * gx, gy * gy, gx * gy], -1), 4)
        angle, here = _direction(tensor)
        # Fibres go the same way all around, whatever their contrast: a knot or the edge of the grass do not
        contrast = tensor[..., :1] + tensor[..., 1:2]
        _, around = _direction(_haze(tensor / (contrast + contrast.mean() * 0.05 + 1e-9), 12))
        fibre = np.clip((around - 0.35) / 0.3, 0, 1) * np.clip((here - 0.25) / 0.45, 0, 1)
        yy, xx = np.mgrid[:h, :w].astype(np.float32)
        streaks = 0
        for k in range(-7, 8):
            y, u = yy + np.sin(angle) * k, xx + np.cos(angle) * k
            y0, x0 = np.floor(y).astype(int), np.floor(u).astype(int)
            fy, fx = y - y0, u - x0
            near = lambda a, b: noise[(y0 + a) % h, (x0 + b) % w]
            streaks = streaks + (1 - abs(k) / 8) * ((near(0, 0) * (1 - fx) + near(0, 1) * fx) * (1 - fy) +
                                                    (near(1, 0) * (1 - fx) + near(1, 1) * fx) * fy)
        g = g * (1 - fibre) + streaks / streaks.std() * fibre * 0.75
    lively = np.sqrt(np.maximum(_haze((light - _haze(light[..., None], 2.5)[..., 0])[..., None] ** 2, 4), 0))[..., 0]
    # The same everywhere, except that black stays black and white has no room above
    amount = (0.045 * np.minimum(np.minimum(light, 1 - light) * 5, 1) + 0.24 * lively) * strength
    out = np.clip(x + (g * amount)[..., None], 0, 1)
    return np.clip(out + _haze(x - out, 4), 0, 1).astype(np.float32)  # as light as before


def is_soft(x, step):
    """Glows, smoke, clouds, light: no edges to redraw, only steps between their few shades to smooth away."""
    d = np.abs(x - _blur(x))
    d = d[d > 0.002]  # a small sign on an empty picture is not a glow
    return d.size == 0 or bool(np.quantile(d, 0.97) < step * 0.75)


def _blur(x):
    p = np.pad(x, ((0, 0), (1, 1), (1, 1), (0, 0)), mode="edge")
    y = p[:, :-2] * 0.25 + p[:, 1:-1] * 0.5 + p[:, 2:] * 0.25
    return y[:, :, :-2] * 0.25 + y[:, :, 1:-1] * 0.5 + y[:, :, 2:] * 0.25


class Redrawer:
    def __init__(self, drawing, photo):
        self.drawing, self.photo = drawing, photo

    def _draw(self, x, share):
        """Padded picture in, padded enlarged picture out."""
        out = 0
        if share > 0:
            out = out + self.drawing(x) * share
        if share < 1:
            out = out + self.photo(x) * (1 - share)
        # The colours of the original: the difference is measured at its size and added back smoothly
        for _ in range(2):
            out = out + enlarge(_blur(x - reduce(out)), True)
        return out

    def _plane(self, x, share, soft):
        """One channel, as a grey picture."""
        if soft:
            return enlarge(_blur(x), True)
        return self._draw(np.repeat(x, 3, -1), share).mean(-1, keepdims=True)

    def __call__(self, rgba, wrap, kind):
        """rgba: (batch, h, w, 4) uint8, all of the same kind and repeated the same way."""
        if kind == SIGN:
            return self._sign(rgba)
        x = pad(rgba.astype(np.float32) / 255, wrap)
        if rgba.shape[1] * rgba.shape[2] <= TINY and kind != LETTERS:
            return self._tiny(x)
        rgb, alpha = x[..., :3], x[..., 3:]
        share = DRAWING[kind]
        cut = slice(PAD * SCALE, -PAD * SCALE)
        intensity = bool((rgb == alpha).all())
        if intensity:
            v = self._plane(alpha, share, is_soft(alpha, 17 / 255))[:, cut, cut]
            out = np.repeat(v, 4, -1)
        else:
            opaque = alpha.min() >= 1
            grey = bool((rgb[..., 0] == rgb[..., 1]).all() and (rgb[..., 1] == rgb[..., 2]).all())
            color = rgb if opaque else bleed(rgb, alpha)
            soft = is_soft(color, (17 if grey else 9) / 255)
            if soft:
                color = enlarge(_blur(color), True)
            elif grey:
                color = np.repeat(self._plane(color[..., :1], share, False), 3, -1)
            else:
                color = self._draw(color, share)
            color = color[:, cut, cut]
            if opaque:
                a = np.ones_like(color[..., :1])
            else:
                binary = bool(((alpha == 0) | (alpha == 1)).all())
                a = self._plane(alpha, share, not binary and is_soft(alpha, 17 / 255))[:, cut, cut]
                if binary:
                    a = (a - 0.5) * 1.6 + 0.5  # a clean outline about one new texel wide
            out = np.concatenate([color, a], -1)
        if kind == PANEL:
            out = self._join(rgba, out)
        return (np.clip(out, 0, 1) * 255 + 0.5).astype(np.uint8)

    def again(self, big, wrap, scale, surface, seed):
        """big: (h, w, 4) uint8 made by a first pass; the result is scale (8 or 16) times the game's own picture.
        surface: "clean", "fibre" or "" (surfaces.txt)."""
        x = big.astype(np.float32) / 255
        rgb, alpha = x[..., :3], x[..., 3:]
        if surface != "clean":
            rgb = grain(rgb, seed, surface == "fibre", 1.0 if scale == 16 else 0.7)
        cut = slice(PAD * SCALE, -PAD * SCALE)
        out = self._draw(pad(rgb[None], wrap), 0.0)[:, cut, cut]
        if (big[..., 0] == big[..., 3]).all():  # light and transparency are the same thing
            a = out.mean(-1, keepdims=True)
            out = np.repeat(a, 3, -1)
        elif alpha.min() >= 1:
            a = np.ones_like(out[..., :1])
        else:
            a = enlarge(pad(alpha[None], wrap), False)[:, cut, cut]
            if ((alpha < 0.02) | (alpha > 0.98)).mean() > 0.7:
                a = (a - 0.5) * 3 + 0.5  # cut-out: the outline stays about one new texel wide
        out = np.clip(np.concatenate([out, a], -1), 0, 1)
        if scale < SCALE * SCALE:
            n, h, w, c = out.shape
            out = out.reshape(n, h // 2, 2, w // 2, 2, c).mean((2, 4))
        return (out[0] * 255 + 0.5).astype(np.uint8)

    @staticmethod
    def _tiny(x):
        """A shade or a dot: with so few texels the networks would make up a drawing of their own."""
        rgb, alpha = x[..., :3], x[..., 3:]
        color = rgb if alpha.min() >= 1 else bleed(rgb, alpha)
        cut = slice(PAD * SCALE, -PAD * SCALE)
        out = enlarge(np.concatenate([color, alpha], -1), False)[:, cut, cut]
        return (np.clip(out, 0, 1) * 255 + 0.5).astype(np.uint8)

    @staticmethod
    def _sign(rgba):
        """A plain shape: enlarged, then given a clean outline."""
        x = pad(rgba.astype(np.float32) / 255, (2, 2))
        cut = slice(PAD * SCALE, -PAD * SCALE)
        out = ((enlarge(x, True) + enlarge(x, False)) / 2)[:, cut, cut]
        peak = np.maximum(x.max((1, 2), keepdims=True), 0.01)
        out = np.clip((out / peak - 0.5) * 2.6 + 0.5, 0, 1) * peak
        return (out * 255 + 0.5).astype(np.uint8)

    @staticmethod
    def _join(rgba, out):
        """Pieces of a larger picture: near their borders they fade into a plain enlargement, so they still meet."""
        x = pad(rgba.astype(np.float32) / 255, (2, 2))
        cut = slice(PAD * SCALE, -PAD * SCALE)
        plain = enlarge(x, False)[:, cut, cut]
        h, w = out.shape[1:3]
        line = lambda n: np.minimum(np.arange(n), np.arange(n)[::-1]) / (2.0 * SCALE)
        t = np.clip(np.minimum(line(h)[:, None], line(w)[None]), 0, 1).astype(np.float32)[None, :, :, None]
        t = t * t * (3 - 2 * t)
        return plain + (out - plain) * t
