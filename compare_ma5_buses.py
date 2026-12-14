"""Compare stereo MA5 buses on the same sample clock, without alignment."""

from pathlib import Path
import argparse
import json
import numpy as np
from compare_ma5_pcm import load


def read(path, channels):
    if path.stat().st_size % (4 * channels):
        raise ValueError("Partial bus frame")
    return np.memmap(path, mode="r", dtype="<i4").reshape(-1, channels)


def stats(x, y):
    diff = x.astype(np.float64) - y
    rows = np.flatnonzero(np.any(diff != 0, axis=1))
    return dict(
        different_samples=int(np.count_nonzero(diff)),
        first_frame=int(rows[0]) if len(rows) else None,
        rms=np.sqrt(np.mean(diff**2, axis=0)).tolist(),
        max_abs=np.abs(diff).max(axis=0).tolist(),
    )


def check(folder, trace):
    pcm = load(folder / "ma5u_test.wav")
    fm = read(folder / "fm.s32", 2)
    dry = read(folder / "dry.s32", 2)
    model = read(trace, 4)
    n = len(pcm)
    if not n or len(fm) != n or len(dry) != n or len(model) < n:
        raise ValueError("Incomplete or inconsistent bus capture")
    m = model[:n]
    output = (np.clip(dry, -32767, 32767) * 32767) >> 15
    zero_blocks = np.flatnonzero(
        np.all(pcm[: n // 960 * 960].reshape(-1, 960, 2) == 0, axis=(1, 2))
    )
    return dict(
        frames=n,
        model_tail=len(model) - n,
        fm=stats(fm, m[:, :2]),
        non_fm=stats(dry.astype(np.int64) - fm, m[:, 2:].astype(np.int64) - m[:, :2]),
        dry=stats(dry, m[:, 2:]),
        capture_vs_scaled_dry=stats(pcm, output),
        silent_capture_blocks=zero_blocks.tolist(),
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("capture", type=Path)
    p.add_argument("model", type=Path)
    args = p.parse_args()
    print(json.dumps(check(args.capture, args.model), allow_nan=False))
