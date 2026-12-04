"""Regression checks for SDK tool discovery and production build settings."""

import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import esp32_tools
import firmware_build_upload as firmware
import release_update_usb_flash as release


class BuildToolsTests(unittest.TestCase):
    def test_numeric_tool_versions_and_incomplete_install(self):
        with tempfile.TemporaryDirectory() as directory:
            with patch.dict(os.environ, {"LOCALAPPDATA": directory}):
                root = Path(directory) / "Arduino15/packages/esp32/tools/mklittlefs"
                for version in ("3.9.9", "3.10.0", "4.0.2-db0513a"):
                    executable = root / version / "mklittlefs.exe"
                    executable.parent.mkdir(parents=True)
                    executable.touch()
                (root / "99.0.0").mkdir()
                self.assertEqual(
                    esp32_tools.find_esp32_tool("mklittlefs", "mklittlefs.exe").parent.name,
                    "4.0.2-db0513a",
                )
                (root / "4.0.2-db0513a/mklittlefs.exe").unlink()
                self.assertEqual(
                    esp32_tools.find_esp32_tool("mklittlefs", "mklittlefs.exe").parent.name,
                    "3.10.0",
                )

    def test_missing_tool_has_actionable_error(self):
        with tempfile.TemporaryDirectory() as directory:
            with patch.dict(os.environ, {"LOCALAPPDATA": directory}):
                with self.assertRaisesRegex(FileNotFoundError, "esptool.exe not found"):
                    esp32_tools.find_esp32_tool("esptool_py", "esptool.exe")

    def test_production_command_forwards_logging_and_timeout(self):
        with patch.object(release.subprocess, "run") as run:
            release.compile_firmware(Path("build"), prod=True, compile_timeout=2400)
        command = run.call_args.args[0]
        self.assertIn("--automatic-debug-level", command)
        self.assertNotIn("--error", command)
        self.assertEqual(command[command.index("--compile-timeout") + 1], "2400")

    def test_normal_command_retains_error_logging(self):
        with patch.object(release.subprocess, "run") as run:
            release.compile_firmware(Path("build"))
        command = run.call_args.args[0]
        self.assertIn("--error", command)
        self.assertEqual(command[command.index("--compile-timeout") + 1], "1800")

    def test_cli_defaults_allow_clean_rebuild(self):
        with patch.object(sys, "argv", ["firmware_build_upload.py"]):
            self.assertEqual(firmware.parse_args().compile_timeout, 1800)
        with patch.object(sys, "argv", ["release_update_usb_flash.py", "--prod"]):
            args = release.parse_args()
            self.assertTrue(args.prod)
            self.assertEqual(args.compile_timeout, 1800)

    def test_release_core_logging_tracks_application_debug(self):
        with patch.object(firmware, "read_sketch_debug_enabled", return_value=False):
            descriptor = firmware.build_descriptor({}, force_error_debug_level=False)
            self.assertIn("DebugLevel=none", descriptor)


if __name__ == "__main__":
    unittest.main()
