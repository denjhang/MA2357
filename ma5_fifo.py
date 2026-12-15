"""Locate MA5 commands spanning multiple x86 MMF callbacks at one FIFO tick."""

import argparse
import csv
from itertools import groupby
from pathlib import Path


def port2_commands(rows):
    """Yield (callback, address, register bytes or None, payload length).

    The callback is the ordinal at the start of the command. A payload can
    include any byte, including a complete apparent command header.
    """
    data = ((cb, byte) for cb, port, byte in rows if port == 2)

    def take():
        item = next(data, None)
        if item is None:
            raise ValueError("Incomplete port 2 command")
        return item[1]

    for cb, first in data:
        address = first & 127
        if first & 128:
            width = 1
        else:
            second = take()
            address |= (second & 127) << 7
            width = 2 if second & 128 else 3
        if width < 3:
            values = bytearray()
            while True:
                values.append(take())
                if values[-1] & 128:
                    break
            yield cb, address, bytes(values), len(values)
            continue
        address |= (take() & 127) << 14
        low = take()
        length = low & 127
        if not low & 128:
            length |= (take() & 127) << 7
        for _ in range(length):
            take()
        yield cb, address, None, length


def stream_writes(rows):
    """Yield (callback, ring offset, bytes) for port 2's upper 992-byte page."""
    for cb, address, values, length in port2_commands(rows):
        if values is not None:
            continue
        start = max(address, 0x5C20)
        end = min(address + length, 0x6000)
        if start < end:
            yield cb, start - 0x5C20, end - start


def commands(rows, dispatch=None):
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

        tick += 4 * sum(v << (7 * i) for i, v in enumerate(field(first)))
        address = field()
        values = field()
        if len(address) > 3:
            raise ValueError("invalid address width")
        if len(address) == 3:
            size = sum(v << (7 * i) for i, v in enumerate(values))
            for _ in range(size):
                take()
        addr = sum(v << (7 * i) for i, v in enumerate(address))
        if dispatch is not None and len(address) == 2:
            for i, value in enumerate(values):
                raw = value | (128 if i + 1 == len(values) else 0)
                dispatch(tick, addr + i, raw)
        yield tick, addr, spans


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


def execution(rows, events):
    """Verify the executed prefix byte-for-byte and report split FIFO ticks."""
    events = iter(events)
    count = 0
    splits = []
    previous = None

    def check(tick, address, value):
        nonlocal count, previous
        event = next(events, None)
        if event is None:
            return
        frame, callback, actual, raw = event
        if (address, value) != (actual, raw):
            raise ValueError(f"byte {count} at {tick} ms: expected {(address, value)}, "
                             f"got {(actual, raw)}")
        if previous:
            old_tick, old_frame = previous
            if frame < old_frame:
                raise ValueError("dispatch frames went backwards")
            if tick == old_tick and frame != old_frame:
                splits.append((tick, old_frame, frame, callback, address))
        previous = tick, frame
        count += 1

    for _ in commands(rows, check):
        pass
    if not count or next(events, None) is not None:
        raise ValueError("empty or unmatched dispatch log")
    return count, splits


def predict(rows, library):
    """Pass command metadata to C, retaining callback IDs only for validation."""
    import ctypes as ct

    items = []
    first = None

    def value(tick, address, raw):
        nonlocal first
        if first is None:
            first = raw

    for tick, address, spans in commands(rows, value):
        if len(spans) != 1:
            raise ValueError(f"callback split inside command at {tick} ms")
        items.append((tick, address, spans[0][1], first or 0, spans[0][0]))
        first = None

    header = [(192, 19), (208, 19), (224, 19), (240, 35)]

    def setup(i):
        return [(r, n) for t, r, n, _, _ in items[i:i + 4] if not t] == header

    repeat = next((i for i in range(4, min(128, len(items))) if setup(i)), 0)
    prefix = [item[:4] for item in items[:2 * repeat]]
    if not repeat or not setup(0) or prefix[:repeat] != prefix[repeat:]:
        raise ValueError("unrecognized initialization")
    items = items[2 * repeat:]
    command = ct.c_uint32 * 6
    data = (command * len(items))(*(command(*item[:4]) for item in items))
    plan = ct.CDLL(str(library.resolve())).ma5_fifo_plan
    plan.argtypes = [ct.POINTER(command), ct.c_size_t]
    plan.restype = ct.c_int
    if not plan(data, len(data)):
        raise ValueError("invalid FIFO sequence")
    splits = []
    for i in range(1, len(items)):
        # Both preloaded packets share the initialization callback.
        boundary = data[i][4] >= 2 and data[i][4] != data[i - 1][4]
        if boundary != (items[i][-1] != items[i - 1][-1]):
            raise ValueError(f"refill mismatch at score command {i}, tick {items[i][0]}")
        if data[i][5] != data[i - 1][5]:
            splits.append((data[i][0], data[i][1], data[i][5]))
    return data[-1][4] + 1, splits


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=Path)
    parser.add_argument("--min-callbacks", type=int, default=3)
    parser.add_argument("--stream-writes", action="store_true",
                        help="List port 2 upper stream page transfers as callback, offset, bytes")
    parser.add_argument("--dispatch", action="store_true",
                        help="Verify dispatch.csv and report splits by audio frame")
    parser.add_argument("--predict", type=Path, metavar="LIBRARY",
                        help="Check native packet predictions against callback boundaries")
    args = parser.parse_args()
    if args.stream_writes and (args.predict or args.dispatch):
        parser.error("Use --stream-writes separately from port 1 reports")
    for folder in args.captures:
        with (folder / "writes.csv").open(newline="") as f:
            rows = (tuple(map(int, row)) for row in csv.reader(f))
            if args.stream_writes:
                for transfer in stream_writes(rows):
                    print(folder.name, *transfer)
                continue
            if args.predict:
                rows = list(rows)
                packets, predicted = predict(rows, args.predict)
                print(folder.name, packets, "packets", predicted)
                if not args.dispatch:
                    continue
            if args.dispatch:
                with (folder / "dispatch.csv").open(newline="") as log:
                    events = (tuple(map(int, row)) for row in csv.reader(log))
                    count, splits = execution(rows, events)
                print(folder.name, count, "register bytes matched")
                if args.predict:
                    got = [(t, addr, end - start) for t, start, end, _, addr in splits]
                    if got != [(t, addr, 48) for t, addr, _ in predicted]:
                        raise ValueError(f"dispatch mismatch: {got} vs {predicted}")
                for split in splits:
                    print(folder.name, *split)
                continue
            for tick, size, changes in boundaries(rows):
                if len(changes) >= args.min_callbacks:
                    print(folder.name, tick, size, *(
                        f"{cb}@{index}+{offset}/0x{addr:x}" + ("*" if split else "")
                        for cb, index, offset, addr, split in changes
                    ))


if __name__ == "__main__":
    main()
