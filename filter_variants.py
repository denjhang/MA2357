"""Select unusual containers and structurally related MLD files from inventory_smaf.py."""
import csv
import sys
from pathlib import Path


def classify(row):
    sig = row["signature"]
    if sig == "melo":
        if "WMC-MA3" in row["supt"]:
            return "WMC-MA3"
        if row["candidate_rates"]:
            return "similar payload"
        return "MFi"
    if sig in ("mfmp", "ma3a"):
        return sig.upper()
    if sig == "MMMD" and row["ext"] != ".mmf":
        return "SMAF signature"
    if sig != "MMMD" and row["ext"] == ".mmf":
        return "other"
    return ""


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: python filter_variants.py INVENTORY.csv NEW_DIRECTORY")
    out = Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=False)
    with Path(sys.argv[1]).open(encoding="utf-8-sig", newline="") as src:
        reader = csv.DictReader(src)
        fields = reader.fieldnames + ["classification"]
        rows = []
        for row in reader:
            label = classify(row)
            if label:
                rows.append(dict(row, classification=label))
    priority = {"WMC-MA3": 0, "similar payload": 1}
    rows.sort(key=lambda r: (priority.get(r["classification"], 2), r["path"]))
    for name, selection in [
        ("variants", rows),
        ("MLD_candidates", [r for r in rows if r["classification"] in priority]),
    ]:
        with (out / (name + ".csv")).open("x", encoding="utf-8-sig", newline="") as f:
            writer = csv.DictWriter(f, fieldnames=fields, lineterminator="\n")
            writer.writeheader()
            writer.writerows(selection)
        print(name, len(selection))


if __name__ == "__main__":
    main()
