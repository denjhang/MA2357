"""Replay the frozen archive sample with optional original x86 verification."""
import argparse
import csv
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent


def check(row, source, renderer, live):
    opts = ["--ma3"] if row["model"] == "3" else []
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        src = work / "input.mmf"
        data = source.read_bytes()
        if hashlib.sha256(data).hexdigest() != row["input_sha256"]:
            raise ValueError("source changed since inventory")
        src.write_bytes(data)
        wav, log, state = [work / ("out." + ext) for ext in ("wav", "txt", "bin")]
        full = row["reference"] == "pcm+fm"
        subprocess.run([renderer, *opts, src, wav, log] + ([state] if live and full else []),
                       check=True, stdout=subprocess.DEVNULL, timeout=120)
        if hashlib.sha256(wav.read_bytes()).hexdigest() != row["wav_sha256"]:
            raise ValueError("WAV mismatch")
        if live:
            command = [sys.executable, "score_oracle.py", *opts, src, str(work / "ref")]
            result = subprocess.run(command + ([wav, state] if full else []), cwd=ROOT,
                                    stdout=subprocess.PIPE, timeout=600)
            if result.returncode:
                sys.stderr.buffer.write(result.stdout[-4096:])
                result.check_returncode()
            subprocess.run([sys.executable, "compare_score.py", work / "refscore_commands.txt",
                            log, *opts], cwd=ROOT, check=True, stdout=subprocess.DEVNULL)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("inventory", type=Path)
    parser.add_argument("--live", action="store_true")
    parser.add_argument("--renderer", type=Path, default=ROOT / "native" / "ma2render.exe")
    args = parser.parse_args()
    base = (args.archive / "retro_tones").resolve()
    with (ROOT / "native" / "archive_checks.csv").open(encoding="utf-8-sig") as f:
        cases = list(csv.DictReader(f))
    if not cases:
        raise SystemExit("empty acceptance list")
    wanted = {r["input_sha256"] for r in cases}
    files = {}
    with args.inventory.open(encoding="utf-8-sig", newline="") as f:
        for r in csv.DictReader(f):
            if r["sha256"] in wanted:
                path = (base / r["path"]).resolve()
                if path.is_relative_to(base) and path.is_file():
                    files.setdefault(r["sha256"], path)
    failed = 0
    for i, row in enumerate(cases, 1):
        key = row["input_sha256"]
        try:
            check(row, files[key], args.renderer.resolve(), args.live)
        except (KeyError, ValueError, OSError, subprocess.SubprocessError) as exc:
            failed += 1
            print("FAIL", i, key, row["model"], exc, flush=True)
        else:
            print("PASS", i, key[:12], row["model"], flush=True)
    print(f"{len(cases)-failed}/{len(cases)} passed")
    sys.exit(int(failed != 0))


if __name__ == "__main__":
    main()
