"""Reapply small, warning-free LVGL 9.6.0 source fixes after library installs.

Keep zero circle-cache entries supported without unsigned '< 0' comparisons,
and combine style selectors using their public integer type. Neither fix changes
the configured pool, enables caching, nor disables compiler diagnostics.
"""

from pathlib import Path


FIXES = (
    (
        "src/draw/sw/lv_draw_sw_mask.c",
        "i < LV_DRAW_SW_CIRCLE_CACHE_SIZE",
        "i != LV_DRAW_SW_CIRCLE_CACHE_SIZE",
        3,
    ),
    (
        "src/core/lv_obj_style.c",
        "LV_PART_ANY | LV_STATE_ANY",
        "(lv_style_selector_t)LV_PART_ANY | (lv_style_selector_t)LV_STATE_ANY",
        1,
    ),
)


def apply_lvgl_compat(library: Path) -> list[Path]:
    properties = dict(
        line.split("=", 1) for line in
        (library / "library.properties").read_text(encoding="utf-8").splitlines()
        if "=" in line and not line.lstrip().startswith("#")
    )
    if properties.get("version") != "9.6.0":
        return []

    pending = []
    for relative, old, new, count in FIXES:
        path = library / relative
        original = path.read_bytes().decode("utf-8")
        if original.count(old) + original.count(new) != count:
            raise RuntimeError(f"Unexpected LVGL 9.6.0 source in {path}; review compatibility fixes")
        updated = original.replace(old, new)
        if updated != original:
            pending.append((path, updated.encode("utf-8")))

    # Validate both sources before changing either; preserve their line endings.
    for path, content in pending:
        path.write_bytes(content)
        print(f"Applied LVGL 9.6.0 warning fix: {path.name}", flush=True)
    return [path for path, _ in pending]


if __name__ == "__main__":
    apply_lvgl_compat(Path.home() / "Documents/Arduino/libraries/lvgl")
