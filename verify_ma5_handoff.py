"""Check the LG F2100 stereo-to-mono transition against x86 bus hashes."""

import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile


def verify(renderer, score):
    if hashlib.sha256(score.read_bytes()).hexdigest() != (
        "ceb1ef02e31b32c4d943497cb7868ffff3e76f0974c5edb3eb4e0ab2a96c77b1"
    ):
        raise ValueError("Expected the LG F2100 Let's Go MMF")
    with tempfile.TemporaryDirectory() as folder:
        trace = Path(folder) / "trace.s32"
        subprocess.run(
            [renderer.resolve(), "--ma5-mix=x86", score, Path(folder) / "out.wav"],
            env=dict(os.environ, MA5_BUS_TRACE=str(trace)), check=True
        )
        with trace.open("rb") as fp:
            raw = fp.read(96000 * 16)
        if len(raw) != 96000 * 16:
            raise ValueError("Short trace")
        fm, dry = hashlib.sha256(), hashlib.sha256()
        for a, b in struct.iter_unpack("8s8s", raw):
            fm.update(a)
            dry.update(b)
        if fm.hexdigest() != "bcc2eaccaf46ac5822b5f675b8ff8c884423849739492f420675e56979d30fdb":
            raise ValueError("FM bus mismatch")
        if dry.hexdigest() != "4342f79f62205c31d428c28dd08540c0da97af1bfb059f5a036b81091703c3e6":
            raise ValueError("Dry bus mismatch")
        print("LG F2100: FM and dry buses match over 96000 frames")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("renderer", type=Path, help="ma57render built with -DMA5_TRACE_BUSES")
    parser.add_argument("score", type=Path)
    args = parser.parse_args()
    verify(args.renderer, args.score)
