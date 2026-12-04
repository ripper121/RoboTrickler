"""Check that LVGL warning fixes are repeatable and reject unexpected sources."""

import tempfile
import unittest
from pathlib import Path

from lvgl_compat import FIXES, apply_lvgl_compat


class LvglCompatTests(unittest.TestCase):
    def make_library(self, root: Path, version: str = "9.6.0") -> None:
        (root / "library.properties").write_text(f"version={version}\n")
        for relative, old, _, count in FIXES:
            path = root / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(((old + "\r\n") * count).encode())

    def test_fixes_are_idempotent_and_preserve_line_endings(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            self.make_library(root)
            self.assertEqual(len(apply_lvgl_compat(root)), 2)
            self.assertEqual(apply_lvgl_compat(root), [])
            for relative, old, new, count in FIXES:
                content = (root / relative).read_bytes()
                self.assertNotIn(old.encode(), content)
                self.assertEqual(content, ((new + "\r\n") * count).encode())

    def test_unknown_source_leaves_both_files_unchanged(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            self.make_library(root)
            (root / FIXES[1][0]).write_text("unexpected source")
            original = (root / FIXES[0][0]).read_bytes()
            with self.assertRaisesRegex(RuntimeError, "Unexpected LVGL"):
                apply_lvgl_compat(root)
            self.assertEqual((root / FIXES[0][0]).read_bytes(), original)

    def test_other_versions_are_not_patched(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            self.make_library(root, "9.7.0")
            self.assertEqual(apply_lvgl_compat(root), [])
            self.assertIn(FIXES[0][1].encode(), (root / FIXES[0][0]).read_bytes())


if __name__ == "__main__":
    unittest.main()
