"""Locate MA5 commands spanning multiple x86 MMF callbacks at one FIFO tick."""

import argparse
import csv
from itertools import groupby
from pathlib import Path


def commands(rows):
    # A callback number is an ordinal, not an audio timestamp. Keep the
    # callback of every byte, including split headers and opaque data.
    data = ((cb, v) for cb, port, v in rows if port == 1)
    tick = 0
    while True:
        first = next(data, None)
        if first is None:
            return
        spans = []

        def take(item=None):
            cb, value = item if item is not None else next(data, (None, None))
            if cb is None:
                raise ValueError(f"truncated FIFO command at {tick} ms")
            if not 0 <= value <= 255:
                raise ValueError("invalid port byte")
            if not spans or spans[-1][0] != cb:
                spans.append([cb, 0])
            spans[-1][1] += 1
            return value

        def field(item=None):
            result = []
            while True:
                value = take(item)
                item = None
                result.append(value & 127)
                if value & 128:
                    return result

        tick += 4 * sum(field(first))
        address = field()
        values = field()
        if len(address) > 3:
            raise ValueError("invalid address width")
        if len(address) == 3:
            size = sum(v << (7 * i) for i, v in enumerate(values))
            for _ in range(size):
                take()
        yield tick, sum(v << (7 * i) for i, v in enumerate(address)), spans


def boundaries(rows):
    for tick, group in groupby(commands(rows), key=lambda x: x[0]):
        offset = 0
        previous = None
        changes = []
        for index, (_, address, spans) in enumerate(group):
            for part, (cb, size) in enumerate(spans):
                if previous != cb:
                    changes.append((cb, index, offset, address, bool(part)))
                previous = cb
                offset += size
        yield tick, offset, changes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=Path)
    parser.add_argument("--min-callbacks", type=int, default=3)
    args = parser.parse_args()
    for folder in args.captures:
        with (folder / "writes.csv").open(newline="") as f:
            rows = (tuple(map(int, row)) for row in csv.reader(f))
            for tick, size, changes in boundaries(rows):
                if len(changes) >= args.min_callbacks:
                    print(folder.name, tick, size, *(
                        f"{cb}@{index}+{offset}/0x{addr:x}" + ("*" if split else "")
                        for cb, index, offset, addr, split in changes
                    ))


if __name__ == "__main__":
    main()
