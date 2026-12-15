"""Exercise score identity checks without any private music files."""

import hashlib
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import verify_ma5_handoff as handoff


class PriorityTests(unittest.TestCase):
    def test_title_is_not_an_identity(self):
        with TemporaryDirectory() as temp:
            root = Path(temp)
            names = ["A/Same.mmf", "B/Same.mmf"]
            digests = {}
            for name in names:
                path = root / name
                path.parent.mkdir()
                path.write_bytes(name.encode())
                digests[name] = hashlib.sha256(name.encode()).hexdigest()
            with patch.object(handoff, "PRIORITY", digests):
                self.assertEqual(handoff.priority_scores(root),
                                 [root / name for name in names])
                (root / names[0]).write_bytes(names[1].encode())
                with self.assertRaisesRegex(ValueError, "Wrong input for A/Same"):
                    handoff.priority_scores(root)

    def test_named_references_are_distinct_and_complete(self):
        keys = set(handoff.PRIORITY.values())
        self.assertEqual(len(keys), len(handoff.PRIORITY))
        self.assertFalse(keys - handoff.FULL_SCORES)
        self.assertFalse(keys - handoff.CAPTURES.keys())
        self.assertEqual(keys, set(handoff.HOST_PCM))
        for digest in handoff.HOST_PCM.values():
            self.assertEqual(len(bytes.fromhex(digest)), 32)


if __name__ == "__main__":
    unittest.main()
