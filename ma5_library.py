"""Sample each device first, then render the remaining MA5 candidates once per SHA."""

import csv, hashlib, subprocess, re, sys, os
from pathlib import Path
from collections import defaultdict, Counter
from concurrent.futures import ThreadPoolExecutor

root = Path("archive_test")
exe = Path(os.environ.get("MA5_RENDERER", "native/ma57render.exe"))


def rows(name):
    with (root / name).open(encoding="utf-8-sig", newline="") as fp:
        yield from csv.DictReader(fp)


scores = {r["sha256"]: r for r in rows("score57.csv") if r["format"] != "3"}
devices = defaultdict(set)
for r in rows("catalog.csv"):
    k = r["sha256"]
    if k in scores:
        devices[r["device"]].add(k)
selected = {}
for dev, keys in sorted(devices.items()):
    if dev.split("/")[0] in ("! Misc", "Carriers"):
        continue
    for stream in ("0", "1"):
        candidates = [
            k
            for k in keys
            if scores[k]["stream"] == stream
            and scores[k]["rc"] == "0"
            and scores[k]["crc"] == "1"
        ]
        if candidates:
            k = max(
                candidates,
                key=lambda k: (
                    int(scores[k]["ms"]) <= 120000,
                    int(scores[k]["notes"]),
                    k,
                ),
            )
            selected[dev, stream] = k


def write(name, header, data):
    with (root / name).open("w", encoding="utf-8-sig", newline="") as fp:
        w = csv.writer(fp)
        w.writerow(header)
        w.writerows(data)


write(
    "ma5_devices.csv",
    ["device", "stream", "sha"],
    [(d, s, k) for (d, s), k in selected.items()],
)
sample = set(selected.values())
sample.update(r["sha"] for r in rows("ma5_sample.csv") if r["sha"] in scores)
fields = "sha stage status ok frames crc fm wt fallback skipped steals unhandled filter_patches stream_blocks peak clipped streams inactive_streams".split()
digest = hashlib.sha256(exe.read_bytes())
for var in ("MA5_VM5", "MA5_VM5_USER"):
    if os.getenv(var):
        digest.update(var.encode())
        digest.update(hashlib.sha256(Path(os.environ[var]).read_bytes()).digest())
binary = digest.hexdigest()
name = "ma5_full_" + binary[:12] + ".csv"


def check(batch):
    paths = [root / "57" / (k + ".mmf") for k in batch]
    try:
        p = subprocess.run(
            [exe, "--check-list"],
            input="".join(str(x) + "\n" for x in paths),
            text=True,
            capture_output=True,
            timeout=600,
        )
        parts = p.stdout.split("status=")
        if p.returncode or len(parts) != len(batch) + 1:
            raise ValueError
    except (subprocess.TimeoutExpired, ValueError):
        if len(batch) == 1:
            return [dict(sha=batch[0], status=3, ok=0)]
        m = len(batch) // 2
        return check(batch[:m]) + check(batch[m:])
    results = []
    for j, k in enumerate(batch):
        r = dict(re.findall(r"(\w+)=(\d+)", parts[j]))
        status = int(parts[j + 1].splitlines()[0])
        ok = (
            status == 0
            and int(r["frames"]) == 48 * int(scores[k]["ms"])
            and int(r["peak"]) > 0
        )
        results.append(dict(sha=k, status=status, ok=int(ok), **r))
    return results


done = {r["sha"]: r for r in rows(name)} if (root / name).exists() else {}


def report(stage, keys):
    data = [done[k] for k in keys if k in done]
    print(
        stage,
        len(data),
        {
            f: sum(int(r.get(f) or 0) > 0 for r in data)
            for f in "ok status clipped skipped fallback unhandled filter_patches".split()
        },
        flush=True,
    )


with (root / name).open("a", newline="") as fp, ThreadPoolExecutor(6) as pool:
    w = csv.DictWriter(fp, fields)
    if fp.tell() == 0:
        w.writeheader()
    for stage, keys in [("sample", sample), ("full", set(scores) - sample)]:
        todo = sorted(keys - done.keys())
        print(name, stage, len(todo), flush=True)
        for batch in pool.map(check, [todo[j : j + 8] for j in range(0, len(todo), 8)]):
            for r in batch:
                r["stage"] = stage
                w.writerow(r)
                done[r["sha"]] = r
            fp.flush()
        report(stage, keys)
        if stage == "sample" and "--sample-only" in sys.argv:
            break
report("total", scores)
write(
    "ma5_issues_" + binary[:12] + ".csv",
    fields,
    (
        [r.get(f, "") for f in fields]
        for r in done.values()
        if any(
            int(r.get(k) or 0)
            for k in "status clipped skipped fallback unhandled filter_patches".split()
        )
    ),
)
