"""Check 32 FM + 32 WT voices against a captured MA5 ALL64 probe."""
import argparse
import binascii
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import wave

from ma5_fifo import commands

SEED = "35fe7491f100b09ee8b40f3b1a25d85ae5661c8d570fb1a171dba563d3d94084"
FRAMES = 39936
EXPECTED = {
    "input": "a28b5d4a659c9dfbe2956eece546460b2799c7019e0de91ec33c42a287597111",
    "fm.s32": "2e93e3f2b387c34d77c4f4e4d8799c8da37a57762b1b95841ec08fd10220151a",
    "dry.s32": "de615879e1336688e8b76f03c2208f1f3006bbe9ab2120807096235c764c5eb7",
    "post.s16": "aa3f6775aec096b95989e74bfb0a49dcbaea92412ce28be4af80c8a4c8006952"
}


def chunk(tag, data):
    return tag + len(data).to_bytes(4, "big") + data


def probe(seed):
    if hashlib.sha256(seed).hexdigest() != SEED:
        raise ValueError("Expected unmodified Cuba 1964, SHA-256 " + SEED)
    # Keep the private setup, replace all music and set a 208-tick cue.
    seq = bytearray.fromhex("00 f0 07 43 79 07 7f 00 54 f7")
    for ch, program in [(0, 61), (1, 0)]:
        seq.extend([0, 176+ch, 0, 124, 0, 176+ch, 32, 1, 0, 192+ch, program])
    for key in range(40, 72):
        for ch in (0, 1):
            seq.extend([1-ch, 144+ch, key, 58, 129, 0])
    seq.extend(bytes.fromhex("81 30 ff 2f 00"))
    header = seed[8:74] + bytes(4) + (208).to_bytes(4, "big")
    track = seed[90:7557] + chunk(b"Mtsq", seq)
    data = chunk(b"MMMD", header + chunk(b"MTR\x06", track) + seed[12356:-2] + bytes(2))
    return data[:-2] + (65535 ^ binascii.crc_hqx(data[:-2], 65535)).to_bytes(2, "big")


def check(name, data):
    if hashlib.sha256(data).hexdigest() != EXPECTED[name]:
        raise ValueError(name + " differs from the ALL64 reference")


def audio(path, exact=False):
    with wave.open(str(path)) as w:
        if w.getparams()[:3] != (2, 2, 48000) or (exact and w.getnframes() != FRAMES):
            raise ValueError("Unexpected WAV format or length")
        return w.readframes(FRAMES)


def capture(directory):
    check("input", (directory / "input.mmf").read_bytes())
    for name in ("fm.s32", "dry.s32", "post.s16"):
        check(name, (directory / name).read_bytes()[:FRAMES*(4 if name == "post.s16" else 8)])
    check("post.s16", audio(directory / "ma5u_test.wav"))
    held = set()
    peak = 0

    def dispatch(tick, address, value):
        nonlocal peak
        for page in (0, 0x60, 0x110, 0x170):
            if page <= address < page + 96 and (address-page) % 6 == 5:
                if value & 0xe0 == 0xc0:
                    held.add(address)
                else:
                    held.discard(address)
                peak = max(peak, len(held))

    with (directory / "writes.csv").open() as f:
        for _ in commands((list(map(int, line.split(","))) for line in f), dispatch):
            pass
    if peak != 64:
        raise ValueError(f"Only {peak} concurrent FIFO keys")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("renderer", type=Path, help="build with MA5_TRACE_BUSES and MA5_TRACE_POLYPHONY")
    parser.add_argument("seed", type=Path)
    parser.add_argument("--capture", type=Path)
    args = parser.parse_args()
    if args.capture:
        capture(args.capture)
    with tempfile.TemporaryDirectory() as name:
        folder = Path(name)
        src, dst, trace = folder / "input.mmf", folder / "out.wav", folder / "bus"
        score = probe(args.seed.read_bytes())
        check("input", score)
        src.write_bytes(score)
        env = dict(os.environ, MA5_BUS_TRACE=str(trace))
        env.pop("MA5_HV_COMMANDS", None)
        run = subprocess.run([args.renderer.resolve(), "--ma5-mix=x86", src, dst],
                             env=env, check=True, text=True, capture_output=True)
        fields = dict(t.split("=", 1) for t in run.stdout.split() if "=" in t)
        for key, expected in dict(fm=32, wt=32, steals=0, skipped=0, fallback=0,
                                  unhandled=0, all64_left=13278).items():
            if fields.get(key) != str(expected):
                raise ValueError(f"{key}: expected {expected}, got {fields.get(key)}")
        bus = trace.read_bytes()
        if len(bus) != FRAMES * 16:
            raise ValueError("Wrong bus length")
        for start, key in [(0, "fm.s32"), (8, "dry.s32")]:
            check(key, b"".join(bus[i:i+8] for i in range(start, len(bus), 16)))
        check("post.s16", audio(dst, True))
        print("ALL64: 13278 simultaneous nonzero left contributions, 39936 frames match")


if __name__ == "__main__":
    main()
