"""Check nominal MA1 feedback and the eight local HPS inputs' MA3 timings."""
import argparse
import csv
import ctypes as c
import hashlib
import math
from pathlib import Path
import struct
import wave

SINK = c.CFUNCTYPE(c.c_int, c.c_void_p, c.POINTER(c.c_int16), c.c_uint)


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as f:
        yield from csv.DictReader(f)


def check_feedback(render):
    """Generated A4 with an 880 Hz modulator, 6 dB below full amplitude."""
    def chunk(tag, body):
        return tag + len(body).to_bytes(4, "big") + body

    for fl in range(8):
        words = struct.pack(">4H", 0x4803, 0xc080 | fl, 0x2803, 0xc000)
        setup = bytes([255, 240, 19, 67, 2, 0, 0, 0, 0]) + words + bytes(4) + b"\xf7"
        seq = bytes([0, 0x29, 100, 100, 0, 0, 0])
        track = bytes(6) + chunk(b"Mtsu", setup) + chunk(b"Mtsq", seq)
        data = chunk(b"MMMD", chunk(b"MTR\0", track) + bytes(2))
        pcm = []

        @SINK
        def collect(_, samples, n):
            pcm.extend(samples[:n])
            return 1

        notes = c.c_uint()
        if not render(data, len(data), 48000, collect, None, c.byref(notes)):
            raise AssertionError(f"feedback probe rejected FL={fl}")
        if notes.value != 1 or len(pcm) != 4800:
            raise AssertionError(f"feedback probe timing FL={fl}")
        # Compare the initial samples before feedback amplifies numerical
        # rounding. This exercises the model equation, not a hardware oracle.
        fb = math.pi * (2 ** fl) / 32 if fl else 0
        m = 0
        for i in range(10):
            phase = math.tau * i * 440 / 48000
            m = 10 ** (-6 / 20) * math.sin(2 * phase + fb * m)
            y = round(8191 * math.sin(phase + math.tau * m))
            if abs(pcm[i] - y) > 1:
                raise AssertionError(f"feedback FL={fl} frame={i}, {pcm[i]} vs {y}")
    print("MA1 nominal modulator feedback FL=0..7 passed")


def check_ssc(path):
    """Inspect a private conversion table without exporting its contents."""
    data = path.read_bytes()
    # SSC-MA1 v1.21, program lookup at 0x4029b0. Check the table hash
    # before interpreting records so other converter revisions fail closed.
    bank = data[0x561fc:0x561fc + 128 * 13]
    if hashlib.sha256(bank).hexdigest() != (
            "d814dcce021f9fb5136e9f57dbab8816a2835fd5cf1ccebc2e68fc88bd000ecb"):
        raise SystemExit("expected the SSC-MA1 1.21 conversion table")
    patches = [bank[i:i + 13] for i in range(0, len(bank), 13)]
    counts = [sum((p[3] & 7) == i for p in patches) for i in range(8)]
    if counts != [33, 7, 7, 10, 17, 15, 17, 22] or any(p[7] & 7 for p in patches):
        raise AssertionError("unexpected SSC-MA1 feedback distribution")
    print("SSC-MA1 converter FL histogram", counts, "carrier FL all zero")
    return patches


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("library", type=Path)
    ap.add_argument("root", type=Path)
    ap.add_argument("inventory", type=Path)
    ap.add_argument("--wav", type=Path)
    ap.add_argument("--ssc", type=Path, help="check the private SSC-MA1 1.21 EXE")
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
    check_feedback(render)
    patches = check_ssc(args.ssc) if args.ssc else None
    matched = set()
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
        if patches:
            for tone in data.split(b"\xff\xf0\x13\x43\x02")[1:]:
                if len(tone) >= 17 and tone[16] == 247 and tone[2] < 128:
                    if tone[4:16] == patches[tone[2]][:12]:
                        matched.add(tone[2])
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
    if patches:
        if not {0, 73, 80}.issubset(matched):
            raise AssertionError(f"missing SSC-MA1 patch matches, got {matched}")
        print("Matched embedded tone payloads at program numbers", sorted(matched))


if __name__ == "__main__":
    main()
