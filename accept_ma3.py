"""Check the two MA-3 reference recordings, with optional live x86 replay."""
import argparse
import csv
import hashlib
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import wave

ROOT = Path(__file__).resolve().parent
NATIVE = ROOT / "native"


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(block)
    return sha.hexdigest()


def check(case, source, renderer, live):
    if digest(source) != case["input_sha256"]:
        raise ValueError(f"Wrong MMF revision for {case['device']}: {source}")
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        wav, log, state = [tmp / ("render." + ext) for ext in ("wav", "txt", "bin")]
        result = subprocess.run([renderer, "--ma3", source, wav, log, state],
                                check=True, capture_output=True, text=True)
        print(case["device"], result.stdout.strip(), flush=True)
        info = dict(item.split("=") for item in result.stdout.split() if "=" in item)
        if info.get("skipped") != "0" or info.get("fm_slots") != "16":
            raise ValueError("Unexpected skipped events or FM configuration")
        with wave.open(str(wav)) as audio:
            if audio.getparams()[:4] != (2, 2, 48000, int(case["frames"])):
                raise ValueError("Unexpected WAV format or duration")
        if live:
            prefix = str(tmp / "original_")
            subprocess.run([sys.executable, "-u", "score_oracle.py", "--ma3",
                            source, prefix, wav, state], cwd=ROOT, check=True)
            subprocess.run([sys.executable, "compare_score.py",
                            prefix + "score_commands.txt", log, "--ma3"],
                           cwd=ROOT, check=True)
        for file, field in [(wav, "wav"), (log, "commands"), (state, "state")]:
            if field == "commands":
                actual = hashlib.sha256(file.read_text(encoding="ascii").encode("ascii")).hexdigest()
            else:
                actual = digest(file)
            if actual != case[field + "_sha256"]:
                raise ValueError(f"{case['device']} {field} mismatch: {actual}")
        print(case["device"], "PASS", case["frames"], "frames", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reggae", type=Path)
    parser.add_argument("sekai", type=Path)
    parser.add_argument("--live", action="store_true", help="also run the original x86 DLL")
    parser.add_argument("--renderer", type=Path,
                        default=NATIVE / ("ma2render.exe" if os.name == "nt" else "ma2render"))
    args = parser.parse_args()
    with (NATIVE / "ma3_acceptance.csv").open(encoding="utf-8-sig", newline="") as file:
        cases = {row["device"]: row for row in csv.DictReader(file)}
    for key, path in (("Panasonic X300", args.reggae), ("Sharp J-SH010", args.sekai)):
        check(cases[key], path.resolve(), args.renderer.resolve(), args.live)


if __name__ == "__main__":
    main()
