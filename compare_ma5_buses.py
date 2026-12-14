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


def check(folder, trace, wav=None, full_score=False):
    pcm = load(folder / "ma5u_test.wav")
    fm = read(folder / "fm.s32", 2)
    dry = read(folder / "dry.s32", 2)
    model = read(trace, 4)
    captured = len(pcm)
    if not captured or len(fm) != captured or len(dry) != captured:
        raise ValueError("Incomplete or inconsistent bus capture")
    if full_score:
        n = len(model)
        if not n or captured != (n + 959) // 960 * 960:
            raise ValueError("Expected the full model duration rounded up to 20 ms")
        fm, dry, pcm = fm[:n], dry[:n], pcm[:n]
    else:
        n = captured
        if len(model) < n:
            raise ValueError("Model shorter than capture, use --full-score for --cover")
    m = model[:n]
    output = (np.clip(dry, -32767, 32767) * 32767) >> 15
    zero_blocks = np.flatnonzero(
        np.all(pcm[: n // 960 * 960].reshape(-1, 960, 2) == 0, axis=(1, 2))
    )
    report = dict(
        frames=n,
        reference_tail=captured - n,
        model_tail=len(model) - n,
        fm=stats(fm, m[:, :2]),
        non_fm=stats(dry.astype(np.int64) - fm, m[:, 2:].astype(np.int64) - m[:, :2]),
        dry=stats(dry, m[:, 2:]),
        capture_vs_scaled_dry=stats(pcm, output),
        silent_capture_blocks=zero_blocks.tolist(),
    )

    if wav is not None:
        rendered = load(wav)
        if len(rendered) != len(model):
            raise ValueError("WAV and model trace lengths differ")
        report["wav_vs_scaled_dry"] = stats(rendered[:n], output)
    return report


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("capture", type=Path)
    p.add_argument("model", type=Path)
    p.add_argument("--wav", type=Path, help="Also check PCM against the pre-host reference")
    p.add_argument("--strict", action="store_true", help="Fail on any bus or model PCM mismatch")
    p.add_argument("--full-score", action="store_true",
                   help="Require --cover capture and compare every model frame")
    args = p.parse_args()
    report = check(args.capture, args.model, args.wav, args.full_score)
    print(json.dumps(report, allow_nan=False))
    if args.strict:
        keys = ["fm", "non_fm", "dry"]
        if args.wav:
            keys.append("wav_vs_scaled_dry")
        if any(report[k]["different_samples"] for k in keys):
            raise SystemExit(1)
