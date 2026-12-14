"""Synthetic port captures for the MA5 FIFO boundary report."""

import unittest

from ma5_fifo import boundaries


class BoundaryTests(unittest.TestCase):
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
            (12, 8, [(0, 0, 0, 16384, False), (1, 0, 7, 16384, True)]),
            (16, 4, [(1, 0, 0, 1, False)])])

    def test_truncated(self):
        for data in ([128], [128, 0, 0, 128, 130, 0], [128, 129, 1]):
            with self.assertRaises(ValueError):
                list(boundaries((0, 1, v) for v in data))


if __name__ == "__main__":
    unittest.main()
