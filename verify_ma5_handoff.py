"""Check MA5 FM and dry buses against original x86 captures."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import wave


SILENT = "609875c400e83007f27ace6e9cc037b74ad3a97cc45f9dceebdfc8a01111c7c1"
CAPTURES = {
    SILENT: (
        28416,
        "2d188bd44694bc5f5711cecb33f79f25dbd84eb791cd753ffc5e1a09f6e42716",
        "2d188bd44694bc5f5711cecb33f79f25dbd84eb791cd753ffc5e1a09f6e42716",
    ),
    "e05b4e0a82063390bb431be7ab72f56e721422a8bd69f1079262a4f8a657b05e": (
        96000,
        "75c9150c94d661361fca80f80ccfc298d330b269393ab69703107410a1d04238",
        "c6aa93cc564e1bd0e30d853433ac18e8c98435a8c596cb86a7f83ab47f2eddc9",
    ),
    "ceb1ef02e31b32c4d943497cb7868ffff3e76f0974c5edb3eb4e0ab2a96c77b1": (
        96000,
        "bcc2eaccaf46ac5822b5f675b8ff8c884423849739492f420675e56979d30fdb",
        "4342f79f62205c31d428c28dd08540c0da97af1bfb059f5a036b81091703c3e6",
    ),
    "542ec70a016fd3821439a328a3110971af8786af4d58c248145ca41dde567cef": (
        96000,
        "a3a53b4b5465217b02108af79f32d05d010e620d6e7401b05d9473e71c4d8806",
        "ab18aa7d1238e5846d413f7b49432b17e08d4862529eb6fb579b4e15b1072336",
    ),
    "bf810fd76a2783d9879db5d040c9925d2c871dc86644c3b02be3f40bab11e37f": (
        1418880,
        "d9e07c03fcc94d96f5f0ca65b6339ab48ef0a8a901de90b328753a1dff8c587c",
        "77793f1dcdcb9a8c3aed7916389af7134d911ec9ef559df711a446707d69ecbe",
    ),
    "6113af688bb10db2765573f2fb5089be30c78cb1a70b472eca3cd336ab0867bc": (
        2382720,
        "72285d04683b976caa50ba5eac7c556e0a606e9db97402a20eb80c817bfc4a32",
        "922ee3b81e3980f7a57ff3cea964c10312029e76f875620ac2f07a7271b4ad7c",
    ),
    "6f5523e0cc3f788d165c76a2954d68f4bb975c003958d6b4661544d6a4dd54a8": (
        2382720,
        "4184ab9a9029e8752c0c53981dd64a9134ff7284e2a664698b012a4c798afe16",
        "60a87b95a54588208c27798e06defaef162e626ad23515c727797216cc672da8",
    ),
    "e65832141baa78ce650195cd4100cd5fe3c62d1eedfc067e0cb35e542667fc37": (
        2193600,
        "2813d1e3b1eac61d8c2572cff4c6c65db9adb527fb3d974252ba059f05211691",
        "5313fd80db9648a8ad4863c46d6a63966e7dcf8ec4020ae3bef16fd014975655",
    ),
}


def verify(renderer, score):
    key = hashlib.sha256(score.read_bytes()).hexdigest()
    if key not in CAPTURES:
        raise ValueError(f"No reference for {key}")
    frames, expected_fm, expected_dry = CAPTURES[key]
    with tempfile.TemporaryDirectory() as folder:
        trace = Path(folder) / "trace.s32"
        subprocess.run(
            [renderer.resolve(), "--ma5-mix=x86", score, Path(folder) / "out.wav"],
            env=dict(os.environ, MA5_BUS_TRACE=str(trace)), check=True
        )
        with trace.open("rb") as fp:
            raw = fp.read(frames * 16)
        if len(raw) != frames * 16:
            raise ValueError("Short trace")
        if key == SILENT:
            with wave.open(str(Path(folder) / "out.wav"), "rb") as w:
                if (w.getparams()[:4] != (2, 2, 48000, frames)
                        or w.readframes(frames) != bytes(4 * frames)):
                    raise ValueError("Expected a complete silent stereo WAV")
        pairs = memoryview(raw).cast("Q")
        for lane, label, expected in ((0, "FM", expected_fm), (1, "dry", expected_dry)):
            if hashlib.sha256(pairs[lane::2].tobytes()).hexdigest() != expected:
                raise ValueError(f"{key[:8]} {label} bus mismatch")
        print(f"{key[:8]} FM and dry buses match over {frames} frames", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("renderer", type=Path, help="ma57render built with -DMA5_TRACE_BUSES")
    parser.add_argument("score", type=Path, nargs="+")
    args = parser.parse_args()
    for score in args.score:
        verify(args.renderer, score)
