"""Synthetic port captures for the MA5 FIFO boundary report."""

import unittest

from ma5_fifo import boundaries, execution, port2_commands, stream_writes


class BoundaryTests(unittest.TestCase):
    def test_hv_registers(self):
        data = bytes.fromhex("74 83 00 26 80 18 84 bf 18 84 a0")
        rows = [(i // 3, 2, v) for i, v in enumerate(data)]
        self.assertEqual(list(port2_commands(rows)), [
            (0, 500, bytes.fromhex("00 26 80"), 3),
            (1, 536, bytes([191]), 1), (2, 536, bytes([160]), 1)])
        self.assertEqual(list(stream_writes(rows)), [])

    def test_stream_writes(self):
        # Short registers, split long header and an embedded false header.
        data = [128, 0, 128, 124, 131, 128, 32, 56, 129, 133,
                32, 56, 129, 129, 0, 127, 63, 129, 130, 0, 0]
        rows = [(i // 8, 2, v) for i, v in enumerate(data)]
        rows.insert(8, (1, 1, 255))
        self.assertEqual(list(stream_writes(rows)), [(0, 0, 5), (1, 991, 1)])
        with self.assertRaises(ValueError):
            list(stream_writes(rows[:-1]))

    def test_stream_page(self):
        data = [32, 56, 129, 96, 135] + [128] * 992
        self.assertEqual(list(stream_writes((4, 2, x) for x in data)),
                         [(4, 0, 992)])

    def test_same_tick(self):
        rows = [(cb, 1, v) for cb in (10, 16, 20)
                for v in (130 if cb == 10 else 128, 39, 129, 128)]
        rows.insert(2, (11, 2, 255))
        self.assertEqual(list(boundaries(rows)), [
            (8, 12, [(10, 0, 0, 167, False), (16, 1, 4, 167, False),
                     (20, 2, 8, 167, False)])])

    def test_split_payload(self):
        data = [1, 130, 0, 0, 129, 130, 255, 0, 129, 1, 128, 129]
        rows = [(i // 7, 1, v) for i, v in enumerate(data)]
        self.assertEqual(list(boundaries(rows)), [
            (1028, 8, [(0, 0, 0, 16384, False), (1, 0, 7, 16384, True)]),
            (1032, 4, [(1, 0, 0, 1, False)])])

    def test_long_delay(self):
        # Two time bytes with the high group last, 4 ms per tick.
        rows = [(0, 1, x) for x in [130, 1, 128, 128, 94, 131, 5, 128, 128]]
        self.assertEqual([t for t, _, _ in boundaries(rows)], [8, 1920])

    def test_dispatch_split(self):
        rows = [(0, 1, x) for x in [129, 39, 129, 9, 130, 128, 5, 128, 128]]
        events = [(192, 1, 167, 9), (192, 1, 168, 130), (240, 2, 5, 128)]
        self.assertEqual(execution(rows, events), (3, [(4, 192, 240, 2, 5)]))
        self.assertEqual(execution(rows, events[:1]), (1, []))
        for bad in [[], events + events, [(192, 1, 167, 8)], [(192, 1, 166, 9)],
                    events[:2] + [(144, 2, 5, 128)]]:
            with self.assertRaises(ValueError):
                execution(rows, bad)

    def test_truncated(self):
        for data in ([128], [128, 0, 0, 128, 130, 0], [128, 129, 1]):
            with self.assertRaises(ValueError):
                list(boundaries((0, 1, v) for v in data))


if __name__ == "__main__":
    unittest.main()
