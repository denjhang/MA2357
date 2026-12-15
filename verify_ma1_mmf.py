"""Render the eight local MA1 HPS inputs. Check timing only against MA3."""
import argparse
import csv
import ctypes as c
import hashlib
from pathlib import Path
import wave

SINK = c.CFUNCTYPE(c.c_int, c.c_void_p, c.POINTER(c.c_int16), c.c_uint)


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as f:
        yield from csv.DictReader(f)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("library", type=Path)
    ap.add_argument("root", type=Path)
    ap.add_argument("inventory", type=Path)
    ap.add_argument("--wav", type=Path)
    args = ap.parse_args()
    root = args.root.resolve()
    refs = {r["input_sha256"]: int(r["frames"])
            for r in rows(Path(__file__).parent / "native/archive_checks.csv")
            if r["group"] == "MA1" and r["model"] == "3"}
    if len(refs) != 8:
        raise SystemExit("incomplete MA1 timing references")
    render = c.CDLL(str(args.library.resolve())).ma1_mmf
    render.argtypes = [c.c_char_p, c.c_size_t, c.c_uint, SINK, c.c_void_p,
                       c.POINTER(c.c_uint)]
    if args.wav:
        args.wav.mkdir(parents=True, exist_ok=False)
    for row in rows(args.inventory):
        key = row["sha256"]
        if key not in refs:
            continue
        src = (root / row["path"]).resolve()
        if not src.is_relative_to(root) or not src.is_file():
            continue
        data = src.read_bytes()
        if hashlib.sha256(data).hexdigest() != key:
            raise SystemExit(f"changed input {key}")
        pcm = bytearray()

        @SINK
        def collect(_, samples, n):
            pcm.extend(c.string_at(samples, n * 2))
            return 1

        notes = c.c_uint()
        if not render(data, len(data), 48000, collect, None, c.byref(notes)):
            raise SystemExit(f"unsupported {key}")
        if len(pcm) != refs.pop(key) * 2 or not any(pcm) or not notes.value:
            raise SystemExit(f"length or activity mismatch {key}")
        print(src.name, notes.value, len(pcm) // 2)
        if args.wav:
            with wave.open(str(args.wav / (key + ".wav")), "wb") as w:
                w.setparams((1, 2, 48000, 0, "NONE", "NONE"))
                w.writeframes(pcm)
    if refs:
        raise SystemExit(f"missing inputs {list(refs)}")


if __name__ == "__main__":
    main()
