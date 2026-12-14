"""Probe x86 MaSound_Load separately from playback. Private files stay local."""

import argparse
from collections import Counter
import csv
from pathlib import Path
import re
import subprocess

from capture_ma5 import build, digest


def probe(folder, score):
    try:
        proc = subprocess.run([folder / "capture.exe", score], cwd=folder,
                              capture_output=True, timeout=30)
    except subprocess.TimeoutExpired:
        return "timeout"
    codes = re.findall(rb"MaSound_Load -> (-?\d+)", proc.stderr + proc.stdout)
    if len(codes) != 1:
        return "host-error"
    code = int(codes[0])
    if proc.returncode != (0 if code > 0 else 1):
        return "host-error"
    return str(code)


def summarize(results, reports):
    """Join load probes to the exact set of render inputs, once per hash."""
    expected = {}
    with results.open(encoding="utf-8-sig", newline="") as fp:
        for row in csv.DictReader(fp):
            key = row["sha"]
            if not re.fullmatch("[0-9a-f]{64}", key) or key in expected:
                raise ValueError(f"Invalid or duplicate input {key}")
            expected[key] = row
    counts = Counter()
    for report in reports:
        with report.open(encoding="utf-8-sig", newline="") as fp:
            for probe_row in csv.DictReader(fp):
                key = probe_row["sha"]
                row = expected.pop(key, None)
                if row is None:
                    raise ValueError(f"Duplicate or unexpected probe {key}")
                if any(row[k] != probe_row[k] for k in ("crc", "status")):
                    raise ValueError(f"Render metadata changed for {key}")
                if not re.fullmatch(r"-?[0-9]+", probe_row["load"]):
                    raise ValueError(f"Incomplete probe {key}")
                counts[probe_row["cnti0"], row["crc"], row["status"],
                       row["ok"], probe_row["load"]] += 1
    print("CNTI CRC status audible load count")
    for fields, count in sorted(counts.items()):
        print(*(v or "-" for v in fields), count)
    print("Probed", sum(counts.values()), "missing", len(expected))
    if expected or not counts:
        raise SystemExit("Incomplete load audit")


def audit(args):
    folder = args.output.resolve()
    build(args.source.resolve(), folder, args.unicorn.resolve(), load_only=True)
    counts = Counter()
    visited = set()
    with args.results.open(encoding="utf-8-sig", newline="") as source, (
        folder / "loads.csv"
    ).open("x", newline="") as out:
        writer = csv.writer(out)
        writer.writerow(("sha", "cnti0", "crc", "status", "load"))
        for row in csv.DictReader(source):
            key = row["sha"]
            if not re.fullmatch("[0-9a-f]{64}", key) or key in visited:
                raise ValueError(f"Invalid or duplicate input {key}")
            visited.add(key)
            path = args.scores.resolve() / (key + ".mmf")
            with path.open("rb") as fp:
                header = fp.read(17)
            kind = header[16] if len(header) == 17 and header[8:12] == b"CNTI" else -1
            ordinary = kind == 0 and row["crc"] == "1" and row["ok"] == "1"
            if not args.all and ordinary != args.ordinary:
                continue
            if digest(path) != key:
                raise ValueError(f"Score hash mismatch {key}")
            result = probe(folder, path)
            writer.writerow((key, kind, row["crc"], row["status"], result))
            out.flush()
            counts[kind, row["crc"], result] += 1
    print("Inputs", len(visited), "probed", sum(counts.values()), counts)
    if any(not code.lstrip("-").isdigit() for _, _, code in counts):
        raise SystemExit("Incomplete load audit")


if __name__ == "__main__":
    import sys

    parser = argparse.ArgumentParser(description=__doc__)
    if sys.argv[1:2] == ["summary"]:
        parser.add_argument("action", choices=["summary"])
        parser.add_argument("results", type=Path)
        parser.add_argument("reports", nargs="+", type=Path)
        args = parser.parse_args()
        summarize(args.results, args.reports)
        raise SystemExit(0)
    for name in ("source", "unicorn", "output", "results", "scores"):
        parser.add_argument(name, type=Path)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--all", action="store_true", help="Probe every input")
    modes.add_argument("--ordinary", action="store_true",
                       help="Only probe audible CRC-valid inputs with CNTI byte zero")
    audit(parser.parse_args())
