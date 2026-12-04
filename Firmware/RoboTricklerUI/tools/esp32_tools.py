"""Locate installed ESP32 Arduino tools without pinning SDK tool versions."""

import os
import re
from pathlib import Path


def find_esp32_tool(package: str, executable: str) -> Path:
    tool_root = (
        Path(os.environ.get("LOCALAPPDATA", ""))
        / "Arduino15" / "packages" / "esp32" / "tools" / package
    )

    def version_key(path: Path) -> tuple[tuple[int, ...], str]:
        version = re.match(r"\d+(?:\.\d+)*", path.parent.name)
        numbers = tuple(int(part) for part in version[0].split(".")) if version else ()
        return numbers, path.parent.name

    candidates = sorted(
        (path for path in tool_root.glob(f"*/{executable}") if path.is_file()),
        key=version_key,
        reverse=True,
    )
    if not candidates:
        raise FileNotFoundError(f"ESP32 tool {executable} not found under {tool_root}")
    return candidates[0]
