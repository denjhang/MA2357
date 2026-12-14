"""Compare complete stereo WAVs with explicit leading silence and tail accounting."""

import argparse
import json
from pathlib import Path
import wave
import numpy as np


def load(path):
    with wave.open(str(path), "rb") as w:
        if (w.getframerate(), w.getnchannels(), w.getsampwidth()) != (48000, 2, 2):
            raise ValueError("Expected 48 kHz stereo PCM16")
        data = w.readframes(w.getnframes())
        if len(data) != 4 * w.getnframes():
            raise ValueError(f"Truncated capture {path}")
    return np.frombuffer(data, dtype="<i2").reshape(-1, 2).astype(np.float64)


def onset(x):
    hits = np.flatnonzero(np.abs(x).max(axis=1) > 20)
    if not hits.size:
        raise ValueError("No active audio")
    return int(hits[0])


def levels(x):
    power = np.mean(x * x, axis=0)
    return dict(
        rms=np.sqrt(power).round(2).tolist(),
        peak=np.max(np.abs(x), axis=0).tolist(),
        rail=(np.abs(x) >= 32767).sum(axis=0).tolist(),
        positive_32766=(x == 32766).sum(axis=0).tolist(),
        negative_32767=(x == -32767).sum(axis=0).tolist(),
        side_rms=round(float(np.sqrt(np.mean((x[:, 0] - x[:, 1]) ** 2)) / 2), 2),
    )


def drift(x, y):
    # Half-second stereo windows every three seconds. Do not realign the error metrics.
    lags = np.arange(-2400, 2401)
    out = []
    for i in range(0, len(x) - 23999, 144000):
        a, b = x[i : i + 24000], y[i : i + 24000]
        energy = np.sqrt(np.sum(a * a) * np.sum(b * b))
        if not energy:
            continue
        f = np.fft.rfft(a, 65536, axis=0)
        g = np.fft.rfft(b, 65536, axis=0)
        cc = np.fft.irfft((f * g.conj()).sum(axis=1), 65536)
        k = int(lags[cc[lags].argmax()])
        out.append([i // 48000, k, round(float(cc[k] / energy), 6)])
    return out


def compare(a, b):
    i, j = onset(a), onset(b)
    n = min(len(a) - i, len(b) - j)
    x, y = a[i : i + n], b[j : j + n]
    blocks = n // 480

    def env(z):
        return np.sqrt(np.mean(z[: blocks * 480].reshape(blocks, 480, 2) ** 2, axis=1))

    ex, ey = env(x), env(y)

    def corr(u, v):
        u = u - u.mean()
        v = v - v.mean()
        den = np.sqrt(np.sum(u * u) * np.sum(v * v))
        return round(float(np.sum(u * v) / den), 6) if den else None

    return dict(
        frames=[len(a), len(b)],
        onset=[i, j],
        compared=n,
        lag_windows=drift(x, y),
        tail=[len(a) - i - n, len(b) - j - n],
        reference=levels(x),
        candidate=levels(y),
        different_samples=int(np.count_nonzero(x != y)),
        error_rms=np.sqrt(np.mean((x - y) ** 2, axis=0)).round(2).tolist(),
        env_corr=(
            [[corr(ex[:, s], ey[:, t]) for t in range(2)] for s in range(2)]
            if blocks
            else None
        ),
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("reference", type=Path)
    p.add_argument("candidates", type=Path, nargs="+")
    args = p.parse_args()
    a = load(args.reference)
    for path in args.candidates:
        print(
            json.dumps(dict(path=str(path), **compare(a, load(path))), allow_nan=False)
        )
