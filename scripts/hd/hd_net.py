"""Small CPU runner for the two Real-ESRGAN networks used to redraw the game's pictures (numpy only).

The weights (RealESRGAN_x4plus_anime_6B.pth, realesr-general-x4v3.pth; BSD-3-Clause, github.com/xinntao/Real-ESRGAN)
are read as plain numbers: the reader accepts only tensors, nothing stored in the files is executed.
Pictures are float32 arrays (batch, height, width, 3) in 0..1; the result is four times larger.
"""
import collections
import pickle
import zipfile

import numpy as np


class _Storage:
    def __init__(self, data):
        self.data = data


def _tensor(storage, offset, size, stride, *_):
    count = int(np.prod(size)) if size else 1
    flat = storage.data[offset:offset + count]
    expected = []
    step = 1
    for n in reversed(size):
        expected.append(step)
        step *= n
    if tuple(reversed(expected)) != tuple(stride):
        raise ValueError("unexpected tensor layout")
    return flat.reshape(size)


class _Reader(pickle.Unpickler):
    """Knows tensors and dictionaries; any other object in the file is refused."""

    ALLOWED = {
        ("collections", "OrderedDict"): collections.OrderedDict,
        ("torch._utils", "_rebuild_tensor_v2"): _tensor,
        ("torch", "FloatStorage"): np.float32,
    }

    def __init__(self, archive, name):
        super().__init__(archive.open(name))
        self.archive = archive
        self.root = name.rsplit("/", 1)[0]

    def find_class(self, module, name):
        try:
            return self.ALLOWED[(module, name)]
        except KeyError:
            raise pickle.UnpicklingError(f"refused: {module}.{name}") from None

    def persistent_load(self, pid):
        kind, dtype, key, _, _ = pid
        if kind != "storage" or dtype is not np.float32:
            raise pickle.UnpicklingError("only float tensors are accepted")
        return _Storage(np.frombuffer(self.archive.read(f"{self.root}/data/{key}"), np.float32))


def load_weights(path):
    with zipfile.ZipFile(path) as archive:
        name = next(n for n in archive.namelist() if n.endswith("data.pkl"))
        state = _Reader(archive, name).load()
    for key in ("params_ema", "params"):
        if key in state:
            state = state[key]
            break
    return dict(state)


class _Conv:
    """3x3 convolution: one matrix product gives what every pixel adds to its nine neighbours, then they are summed."""

    def __init__(self, weights, name):
        w = weights[name + ".weight"]
        self.cout, self.cin = w.shape[:2]
        self.m = w.transpose(1, 2, 3, 0).reshape(self.cin, 9 * self.cout).astype(np.float32).copy(order="C")
        self.b = weights[name + ".bias"].astype(np.float32)

    def flat(self, x, shape):
        """x: (pixels, channels), may be the first columns of a wider array."""
        n, h, w = shape
        part = (x @ self.m).reshape(n, h, w, 9, self.cout)
        out = np.zeros((n, h + 2, w + 2, self.cout), np.float32)
        for k in range(9):
            dy, dx = divmod(k, 3)
            out[:, 2 - dy:2 - dy + h, 2 - dx:2 - dx + w] += part[..., k, :]
        return out[:, 1:-1, 1:-1] + self.b

    def __call__(self, x):
        return self.flat(x.reshape(-1, x.shape[-1]), x.shape[:3])


def _lrelu(x):
    return np.where(x > 0, x, x * np.float32(0.2))


def _double(x):
    return x.repeat(2, 1).repeat(2, 2)


class DrawingNet:
    """RRDBNet, 6 blocks: clean drawings and painted surfaces."""

    def __init__(self, path):
        w = load_weights(path)
        self.first = _Conv(w, "conv_first")
        self.body = _Conv(w, "conv_body")
        self.up1 = _Conv(w, "conv_up1")
        self.up2 = _Conv(w, "conv_up2")
        self.hr = _Conv(w, "conv_hr")
        self.last = _Conv(w, "conv_last")
        self.blocks = []
        blocks = 1 + max(int(k.split(".")[1]) for k in w if k.startswith("body."))
        for i in range(blocks):
            for j in (1, 2, 3):
                self.blocks.append([_Conv(w, f"body.{i}.rdb{j}.conv{k}") for k in range(1, 6)])

    def __call__(self, x):
        shape = x.shape[:3]
        feat = self.first(x)
        cur = feat
        dense = np.empty((shape[0] * shape[1] * shape[2], 64 + 4 * 32), np.float32)
        for i in range(0, len(self.blocks), 3):
            start = cur
            for convs in self.blocks[i:i + 3]:
                dense[:, :64] = cur.reshape(-1, 64)
                used = 64
                for conv in convs[:4]:
                    dense[:, used:used + 32] = _lrelu(conv.flat(dense[:, :used], shape)).reshape(-1, 32)
                    used += 32
                cur = cur + convs[4].flat(dense, shape) * np.float32(0.2)
            cur = start + cur * np.float32(0.2)
        feat = feat + self.body(cur)
        feat = _lrelu(self.up1(_double(feat)))
        feat = _lrelu(self.up2(_double(feat)))
        return self.last(_lrelu(self.hr(feat)))


class PhotoNet:
    """SRVGGNetCompact, 32 convolutions: photographic and noisy pictures."""

    def __init__(self, path):
        w = load_weights(path)
        last = max(int(k.split(".")[1]) for k in w)
        self.steps = []
        for i in range(last + 1):
            if f"body.{i}.bias" in w:
                self.steps.append(_Conv(w, f"body.{i}"))
            elif f"body.{i}.weight" in w:
                self.steps.append(w[f"body.{i}.weight"].reshape(1, 1, 1, -1).astype(np.float32))

    def __call__(self, x):
        n, h, w, _ = x.shape
        y = x
        for step in self.steps:
            y = step(y) if isinstance(step, _Conv) else np.where(y > 0, y, y * step)
        y = y.reshape(n, h, w, 3, 4, 4).transpose(0, 1, 4, 2, 5, 3).reshape(n, h * 4, w * 4, 3)
        return y + x.repeat(4, 1).repeat(4, 2)
