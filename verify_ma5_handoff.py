"""Check MA5 FM and dry buses against original x86 captures."""

import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import wave


FULL_SCORES = {
    "609875c400e83007f27ace6e9cc037b74ad3a97cc45f9dceebdfc8a01111c7c1",
    "98c3746158ff81fc9df332aa003c1eb83557301f2497194b67158eda05cbb995",
    "9aea3c4b28398638d2c19298fb42ad7be51a060daddecb3bc72532e57dc1f76b",
    "af1c76b840f0b974272a16cae663784f2d6467aa58e60d9e0fd8c50e7985ed85",
    "bf810fd76a2783d9879db5d040c9925d2c871dc86644c3b02be3f40bab11e37f",
    "6113af688bb10db2765573f2fb5089be30c78cb1a70b472eca3cd336ab0867bc",
    "6f5523e0cc3f788d165c76a2954d68f4bb975c003958d6b4661544d6a4dd54a8",
    "e65832141baa78ce650195cd4100cd5fe3c62d1eedfc067e0cb35e542667fc37",
}

CAPTURES = {
    "609875c400e83007f27ace6e9cc037b74ad3a97cc45f9dceebdfc8a01111c7c1": (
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
        1419120,
        "f0e6e63f1e367e6e1476ef392073d433dc65bdc56c136c92759f878966798e3e",
        "152d5581692cbce6d1a546a0881c565c4f310e5c5d2e76c08b26984326664ea7",
    ),
    "6113af688bb10db2765573f2fb5089be30c78cb1a70b472eca3cd336ab0867bc": (
        2383008,
        "b340991b34702dca0a93acc19118f39cd4d0710e95a895198d28fc0f39ab778b",
        "c3e054dad6d8b2178a5daffc9764b1a103f38deed96ed38b8ac2baca5b4dd4de",
    ),
    "6f5523e0cc3f788d165c76a2954d68f4bb975c003958d6b4661544d6a4dd54a8": (
        2383008,
        "b2955ecc452ca86216bb82ff424fea34ad7cb15d355e4df11ba26ce2a654ae82",
        "b2498cd9688d5836189ab9ca86fc161529136f9e08d802c155b5be92e1ed0a1c",
    ),
    "e65832141baa78ce650195cd4100cd5fe3c62d1eedfc067e0cb35e542667fc37": (
        2193744,
        "72152eb2b56ac00f7ce57b4aed2f8c8bbec5ea9223efc86031b69a0f8861daef",
        "87acb73ec099916ee4c44d750d73dc51b553f3a29bd293b6a73d00744a44190b",
    ),
    "98c3746158ff81fc9df332aa003c1eb83557301f2497194b67158eda05cbb995": (
        29376,
        "234dca974a9148f2846c93763b8bd6df13da2e9cc76e26c5f6f98492c74cba78",
        "234dca974a9148f2846c93763b8bd6df13da2e9cc76e26c5f6f98492c74cba78",
    ),
    "9aea3c4b28398638d2c19298fb42ad7be51a060daddecb3bc72532e57dc1f76b": (
        221952,
        "84f99155e0a78b4c8de1121cc4b6e59836f70c776986af738a2e88242e2a71e5",
        "84f99155e0a78b4c8de1121cc4b6e59836f70c776986af738a2e88242e2a71e5",
    ),
    "af1c76b840f0b974272a16cae663784f2d6467aa58e60d9e0fd8c50e7985ed85": (
        17088,
        "e64f5e5c1143e4920275d83725e112f4b2941956d95e378737ee96ef12897eeb",
        "e64f5e5c1143e4920275d83725e112f4b2941956d95e378737ee96ef12897eeb",
    ),
    "06423efe3a68ad99eb1507bfde7085fc6e293fc3711a20a1bfd32bd5bc1d57a6": (
        96000,
        "15f80aa04ef806fef9f07b535afb4e3c77bf560e603c17f8ceaa9d534a915262",
        "72e26abd293f5343dad840167265f331bb36188948d57d9cf2e16fd5797f6ecf",
    ),
    "48fef720393e9b9c61dfe2d286862ae6a8c828de80d0cfc0a9fc04fa9f8d84dd": (
        96000,
        "3a9885ea2dfbe198be07dbbe356c78a90d2b59487998f208b9c6d5a93d754309",
        "d1c01095c094a42e267a3e572393479cfc14df694c4fd756ce715a9fe22a4495",
    ),
    "c0866040baaaaca2c0918191d6bf4c8f1408fe1556928101918fc01c31b354e8": (
        96000,
        "aa3bda3464e1a09be1de320df4031579e451a95a6a6550838bf5b6294bcbf7b8",
        "61c94ce4e78587e206fd1b8349aacd69e00399c189b73f399c06b537b2edc022",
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
        if key in FULL_SCORES and trace.stat().st_size != frames * 16:
            raise ValueError("Unexpected model tail")
        pairs = memoryview(raw).cast("Q")
        for lane, label, expected in ((0, "FM", expected_fm), (1, "dry", expected_dry)):
            if hashlib.sha256(pairs[lane::2].tobytes()).hexdigest() != expected:
                raise ValueError(f"{key[:8]} {label} bus mismatch")
        # The dry bus is now authenticated against the original x86 capture.
        with wave.open(str(Path(folder) / "out.wav"), "rb") as w:
            if w.getparams()[:4] != (2, 2, 48000, trace.stat().st_size // 16):
                raise ValueError("WAV format or length mismatch")
            pcm = w.readframes(frames)
            if len(pcm) != frames * 4:
                raise ValueError("Short WAV")
            for i, ((x,), (sample,)) in enumerate(zip(
                struct.iter_unpack("<i", pairs[1::2].tobytes()),
                struct.iter_unpack("<h", pcm),
            )):
                expected = (max(-32767, min(32767, x)) * 32767) >> 15
                if sample != expected:
                    raise ValueError(f"{key[:8]} PCM mismatch at frame {i // 2}, side {i % 2}")
        print(f"{key[:8]} FM, dry and PCM match over {frames} frames", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("renderer", type=Path, help="ma57render built with -DMA5_TRACE_BUSES")
    parser.add_argument("score", type=Path, nargs="+")
    args = parser.parse_args()
    for score in args.score:
        verify(args.renderer, score)
