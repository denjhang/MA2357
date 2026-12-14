from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import csv, subprocess, re, sys, os, hashlib

root = Path("archive_test")


def read(path):
    if path.exists():
        with path.open(encoding="utf-8-sig", newline="") as f:
            yield from csv.DictReader(f)


def data(path):
    return {r["sha"]: r for r in read(path)}


baseline = data(Path(os.getenv("MA5_BASELINE", root / "ma5_full_cd5459116fa9.csv")))
route = data(Path(os.getenv("MA5_ROUTE", root / "ma5_full_41a013c0df06.csv")))
if not baseline or not route:
    raise SystemExit("Set MA5_BASELINE and MA5_ROUTE to completed CSV files")
exe = Path(os.environ.get("MA5_RENDERER", "native/ma57render.exe"))
digest = hashlib.sha256(exe.read_bytes())
for var in ("MA5_VM5", "MA5_VM5_USER", "MA5_X86_WS15"):
    if os.getenv(var):
        digest.update(var.encode())
        digest.update(hashlib.sha256(Path(os.environ[var]).read_bytes()).digest())
stage = sys.argv[1]
reference = stage in ("devices-x86", "full-x86", "recheck-x86")
if reference:
    digest.update(b"--ma5-mix=x86")
key = digest.hexdigest()[:12]
cache = root / ("ma5_batch_" + key + ".csv")
known = data(root / ("ma5_full_" + key + ".csv"))
known.update(data(cache))
fields = list(next(iter(route.values())))
if stage == "recheck-x86":
    prior = data(Path(os.environ["MA5_SELECTION"]))
    if not prior or prior.keys() - baseline.keys():
        raise ValueError("Missing or incompatible selection")
    route.update(prior)
    selected = {
        k for k, row in prior.items()
        if row["status"] != "0" or any(
            int(row[field] or 0) for field in ("skipped", "unhandled", "fallback")
        )
    }
if stage == "devices-x86":
    rows = list(read(root / "ma5_devices.csv"))
    devices = {r["sha"] for r in rows}
    if not devices or devices - baseline.keys():
        raise ValueError("Missing device samples or unknown hashes")
    print(len({r["device"] for r in rows}), "devices", len(devices), "unique")


def included(k, r):
    if stage == "devices-x86":
        return k in devices
    if stage == "recheck-x86":
        return k in selected
    if stage == "full-x86":
        return True
    if stage.startswith("sha-"):
        return k.startswith(stage[4:])
    if stage in ("controls", "peaks", "kits"):
        return k in selected
    if stage == "pan":
        return (
            k in route
            and bytes.fromhex("4379077f0b") in (root / "57" / (k + ".mmf")).read_bytes()
        )
    if stage == "missed":
        return (k in route and int(route[k]["skipped"])) or k[:8] in (
            "13f6eb08",
            "f0fb6576",
        )
    if stage == "filters":
        return k in route and int(route[k]["filter_patches"])
    if stage == "banks":
        return k in route and int(route[k]["fallback"])
    if stage == "silent":
        return r["status"] == "1"
    if stage == "clip":
        return k in route and int(route[k]["clipped"])
    raise ValueError(stage)


if stage in ("controls", "peaks", "kits"):
    metric = {"controls": "unhandled", "peaks": "clipped", "kits": "fallback"}[stage]
    source = Path(os.getenv("MA5_SELECTION", root / "ma5_stage_summary.csv"))
    previous = data(source)
    if not previous:
        raise SystemExit("Missing selection CSV")
    route.update(previous)
    selected = {k for k, r in previous.items() if int(r[metric])}
    if not selected:
        raise SystemExit("No pending cases for " + stage)
cases = [k for k, r in baseline.items() if included(k, r)]
if stage.startswith("sha-") and (len(cases) != 1 or len(stage) < 12):
    raise SystemExit("Provide at least eight hex digits matching one file")
todo = [k for k in cases if k not in known]
print(stage, key, len(cases), "new", len(todo), flush=True)


def run(batch):
    inputs = "".join(str(root / "57" / (k + ".mmf")) + "\n" for k in batch)
    p = subprocess.run(
        [exe, "--check-list"] + (["--ma5-mix=x86"] if reference else []),
        text=True,
        input=inputs,
        capture_output=True,
        timeout=300,
        check=True,
    )
    parts = p.stdout.split("status=")
    assert len(parts) == len(batch) + 1
    for j, k in enumerate(batch):
        r = dict(re.findall(r"(\w+)=(\d+)", parts[j]))
        code = int(parts[j + 1].splitlines()[0])
        ok = (
            code == 0
            and (int(r.get("frames", 0)) > 0 if reference else r.get("frames") == baseline[k]["frames"])
            and int(r["peak"]) > 0
        )
        yield dict(sha=k, stage=stage, status=code, ok=int(ok), **r)


with cache.open("a", newline="") as f, ThreadPoolExecutor(4) as pool:
    w = csv.DictWriter(f, fields)
    if not f.tell():
        w.writeheader()
    for batch in pool.map(lambda i: list(run(todo[i : i + 4])), range(0, len(todo), 4)):
        for r in batch:
            known[r["sha"]] = r
            w.writerow(r)
        f.flush()
for label, rs in [
    ("before", [route.get(k, baseline[k]) for k in cases]),
    ("after", [known[k] for k in cases]),
]:
    print(
        label,
        {
            field: sum(int(r.get(field) or 0) > 0 for r in rs)
            for field in "ok skipped clipped fallback unhandled".split()
        },
        "skipped notes",
        sum(int(r.get("skipped") or 0) for r in rs),
    )
for metric in ("skipped", "clipped", "fallback", "unhandled"):
    # Rejected inputs can have only a status and no synthesis counters.
    before = {k for k in cases if int(route.get(k, baseline[k]).get(metric) or 0)}
    after = {k for k in cases if int(known[k].get(metric) or 0)}
    print(
        metric,
        "resolved",
        len(before - after),
        "new",
        len(after - before),
        "new ids",
        [k[:8] for k in sorted(after - before)[:12]],
    )
with (root / ("ma5_" + stage + "_" + key + ".csv")).open("w", newline="") as f:
    w = csv.DictWriter(f, fields)
    w.writeheader()
    w.writerows(known[k] for k in cases)
