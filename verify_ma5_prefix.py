"""Check MA5 x86 FM, dry and host PCM prefixes using private local inputs."""
import argparse
import csv
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import tempfile
import wave


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as source:
        yield from csv.DictReader(source)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("renderer", type=Path)
    parser.add_argument("banks", type=Path)
    parser.add_argument("root", type=Path)
    parser.add_argument("inventory", type=Path)
    parser.add_argument("--jobs", type=int, default=1)
    args = parser.parse_args()
    root = args.root.resolve()
    refs = list(rows(Path(__file__).parent / "native/ma5_prefix.csv"))
    keys = {row["sha256"] for row in refs}
    if not refs or len(keys) != len(refs):
        raise ValueError("empty or duplicate references")
    files = {}
    for row in rows(args.inventory):
        key = row["sha256"]
        if key in keys and key not in files:
            path = (root / row["path"]).resolve()
            if path.is_relative_to(root) and path.is_file():
                files[key] = path
    if keys != files.keys():
        raise ValueError(f"missing inputs {keys - files.keys()}")
    env = dict(os.environ, MA5_HV_BANKS=str(args.banks.resolve(strict=True)))
    env.pop("MA5_HV_COMMANDS", None)

    def check(ref):
        key = ref["sha256"]
        src = files[key]
        if sha256(src.read_bytes()).hexdigest() != key:
            raise ValueError(f"input changed {key}")
        n = int(ref["frames"])
        with tempfile.TemporaryDirectory() as folder:
            bus = Path(folder) / "bus"
            wav = Path(folder) / "out.wav"
            subprocess.run([args.renderer.resolve(), "--ma5-mix=x86", src, wav],
                           env=dict(env, MA5_BUS_TRACE=str(bus)), check=True)
            with bus.open("rb") as f:
                raw = memoryview(f.read(n * 16)).cast("Q")
            with wave.open(str(wav)) as w:
                if w.getparams()[:3] != (2, 2, 48000):
                    raise ValueError(f"format {key}")
                pcm = w.readframes(n)
            if len(raw) != 2 * n or len(pcm) != 4 * n or not 0 < n <= 96000:
                raise ValueError(f"length {key}")
            for label, samples in (("fm", raw[::2].tobytes()),
                                   ("dry", raw[1::2].tobytes()), ("host", pcm)):
                if sha256(samples).hexdigest() != ref[label]:
                    raise ValueError(f"{key} {label} mismatch")
        print("PASS", key, n, flush=True)
        return n

    with ThreadPoolExecutor(args.jobs) as pool:
        total = sum(pool.map(check, refs))
    print(len(refs), "prefixes matched", total, "frames")


if __name__ == "__main__":
    main()
