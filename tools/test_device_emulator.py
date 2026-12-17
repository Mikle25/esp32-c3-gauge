import tempfile
import unittest
from pathlib import Path

from device_emulator import apply

GOOD = b'{"schemaVersion":1,"revision":7,"profiles":[{"name":"A","pages":[]}]}'


class EmulatorTest(unittest.TestCase):
    def test_bad_download_keeps_old_settings(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "settings.json"
            self.assertEqual(apply(GOOD, path), 7)
            for bad in (b"<html>", GOOD[:20], b"[]", b'{"schemaVersion":2}', GOOD + b" " * 20000):
                with self.subTest(bad=bad[:20]), self.assertRaises((ValueError, KeyError)):
                    apply(bad, path)
                self.assertEqual(path.read_bytes(), GOOD)


if __name__ == "__main__":
    unittest.main()
