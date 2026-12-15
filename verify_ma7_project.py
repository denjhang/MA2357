"""Rebuild or check the public metadata index from a private ATS-MA7 project."""
import argparse
import hashlib
import struct
from pathlib import Path


def fields(data):
    zero, length, count = struct.unpack_from(">III", data)
    if zero or length != len(data) - 8:
        raise ValueError("invalid container")
    pos = 12
    for _ in range(count):
        tag, size = struct.unpack_from(">II", data, pos)
        pos += 8
        yield tag, data[pos:pos+size]
        pos += size
    if pos != len(data):
        raise ValueError("field length mismatch")


def label(data):
    return data.split(b"\0")[0].decode("cp932").replace("|", "&#124;")


def describe(record, address, drum):
    parts = list(fields(record))
    name = label(parts[0][1])
    header = dict(fields(parts[1][1]))[1200]
    if header[6 if drum else 5] != address or header[7] not in (0, 1):
        raise ValueError("unexpected voice address or type")
    if not header[7]:
        return name + " FM"
    refs = []
    for tag, part in parts:
        if tag != 1003:
            continue
        zone = dict(fields(part))
        index = int.from_bytes(zone[1800], "big")
        params = zone[1802]
        if any(params[3:9]):
            if params[9] & 128:
                refs.append(f"R{index}")
            else:
                refs.append(f"P{index}" if 66 <= index <= 127 else f"待核({index})")
    return name + " " + ("/".join(dict.fromkeys(refs)) or "WT?")


def inventory(data):
    if hashlib.sha256(data).hexdigest() != "c4bfad22a6ccc6504f2496eb0d4c82ace0d747108106ad894fce58660abbacaa":
        raise ValueError("expected ATS-MA7 default.m7p revision c4bfad22")
    project = dict(fields(dict(fields(data))[601]))
    banks = list(fields(project[500]))
    lines = ["# MA7 默认工程逐项选音表", "",
             "[四代库存](VOICES.md#按代查库存) · [旋律](#旋律) · [鼓组](#鼓组) · [工程采样](#工程采样)", "",
             "来自 ATS-MA7 的 default.m7p。每格按原名列出音色和声源。FM 表示合成参数，R 是[采样 ROM](VOICES.md#ma7-采样名称表)的零基索引（加 128 查表），P 是下方工程采样编号。多个编号表示不同分区引用过的素材，重复编号合并。WT? 表示选中 WT 路径但没有可判读的采样范围，不能读成底鼓。", "",
             "这里按工程记录推断默认分配。工程可以修改，尚未用原版逐键回放验证分区、噪声及混合模式。", ""]
    for drum, title in enumerate(("旋律", "鼓组")):
        lines.extend(["## " + title, ""])
        groups = {}
        for i in range(10):
            kind, bank = banks[10*drum+i]
            items = list(fields(bank))
            if kind != 2600+drum or items[0][1][0] != 124+drum:
                raise ValueError("bank mismatch")
            voices = [v for tag, v in items if tag == 2200]
            keys = range(24, 85) if drum else range(128)
            column = tuple(describe(voices[k], k, drum) for k in keys)
            groups.setdefault(column, []).append(str(i))
        columns = list(groups)
        for start in range(0, len(columns), 3):
            subset = columns[start:start+3]
            labels = [("鼓组 PC " if drum else "LSB ") + "、".join(groups[c]) for c in subset]
            lines += ["| " + ("键" if drum else "PC") + " | " + " | ".join(labels) + " |",
                      "|---" * (1 + len(labels)) + "|"]
            for key, row in zip(keys, zip(*subset)):
                lines.append(f"| {key} | " + " | ".join(row) + " |")
            lines.append("")
    lines.extend(["## 工程采样", "", "文件名按工程字段保留，部分后缀被截断。长度按 4002 字段计。", "",
                  "| 编号 | 名称 | 字节 |", "|---|---|---|"])
    for tag, wave in fields(project[503]):
        entry = dict(fields(wave))
        lines.append(f"| P{int.from_bytes(entry[4000], 'big')} | {label(entry[4001])} | {len(entry[4002])} |")
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path)
    parser.add_argument("--write", action="store_true")
    args = parser.parse_args()
    result = inventory(args.project.read_bytes())
    target = Path(__file__).with_name("MA7_BANKS.md")
    if args.write:
        target.write_text(result, encoding="utf8")
    elif target.read_text(encoding="utf8") != result:
        raise SystemExit("MA7_BANKS.md differs")
    print("MA7 project index OK")
