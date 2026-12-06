#!/usr/bin/env python3
"""Non-Destructive User game_settings.json Schema Migrator for Viewtiful Joe WinPort.

Upgrades a user's local `game_settings.json` to the latest schema defaults from
`config/game_settings.template.json` (or built-in `vj::RuntimeConfig` defaults):
  - Preserves all existing user settings including local `iso_path`, language, audio, and bindings.
  - Fills in newly introduced schema fields from defaults without discarding unknown/custom keys.
  - Clamps out-of-range numeric fields to `vj::RuntimeConfig` hardware-safe bounds
    (e.g. `internal_scale_factor` in [1, 6], `render_width` in [320, 7680],
    `render_height` in [240, 4320], `anisotropic_filtering` in [1, 16], `brightness` in [0.5, 2.0]).
  - Optionally writes a `.bak` backup before atomic replacement.
  - HARD GUARD: Refuses to write ANY non-empty `iso_path` into any `*.template.json` file!
"""

from __future__ import annotations

import argparse
import json
import pathlib
import shutil
import sys
from typing import Any, Dict, List, Optional, Sequence, Tuple

DEFAULT_SETTINGS: Dict[str, Any] = {
    "runtime_mode": "live",
    "iso_path": "",
    "locale_overlay_path": "assets/locales/zh_CN.json",
    "save_dir": "saves",
    "backend": 2,
    "render_width": 1920,
    "render_height": 1080,
    "internal_scale_factor": 3,
    "window_mode": 1,
    "msaa_mode": 4,
    "enable_fxaa": True,
    "anisotropic_filtering": 16,
    "aspect_ratio": 1,
    "remove_cinesco_bars": True,
    "disable_copy_deflicker": True,
    "vsync": True,
    "brightness": 1.0,
    "limit_fps_60": True,
    "audio_volume": 1.0,
    "audio_muted": False,
    "language": 6,
    "enable_hd_chinese_font": True,
    "enable_xinput": True,
    "controller_index": 0,
    "control_scheme_preset": 0,
    "left_stick_deadzone": 0.15,
    "right_stick_deadzone": 0.15,
    "trigger_threshold": 0.35,
    "enable_vibration": True,
    "vibration_strength": 1.0,
    "cheat_god_mode": False,
    "cheat_infinite_energy": False,
    "cheat_infinite_credits": False,
    "cheat_unlock_all": False,
    "log_dir": "logs",
    "log_level": "info",
    "log_max_file_mb": 4,
    "log_max_total_mb": 16,
    "log_max_files": 12,
}

VALID_MSAA_MODES = {0, 2, 4, 8, 16}


def is_template_config_path(path: pathlib.Path) -> bool:
    name_low = path.name.lower()
    return name_low.endswith(".template.json") or name_low == "game_settings.template.json"


def load_template_defaults(template_path: Optional[pathlib.Path]) -> Dict[str, Any]:
    defaults = dict(DEFAULT_SETTINGS)
    if template_path is not None and template_path.is_file():
        raw = template_path.read_bytes()
        if raw.startswith(b"\xef\xbb\xbf"):
            raise ValueError(f"Template file has forbidden UTF-8 BOM: {template_path}")
        loaded = json.loads(raw.decode("utf-8"))
        if not isinstance(loaded, dict):
            raise ValueError(f"Template JSON must be an object: {template_path}")
        defaults.update(loaded)
    defaults["iso_path"] = ""
    return defaults


def _clamp_int(val: Any, lo: int, hi: int, fallback: int) -> int:
    try:
        iv = int(val)
    except (TypeError, ValueError):
        return fallback
    return max(lo, min(hi, iv))


def _clamp_float(val: Any, lo: float, hi: float, fallback: float) -> float:
    try:
        fv = float(val)
    except (TypeError, ValueError):
        return fallback
    return max(lo, min(hi, fv))


def sanitize_migrated_settings(cfg: Dict[str, Any]) -> Tuple[Dict[str, Any], List[str]]:
    out = dict(cfg)
    clamped: List[str] = []

    def _apply_int(key: str, lo: int, hi: int, default_val: int) -> None:
        old = out.get(key)
        new = _clamp_int(old, lo, hi, default_val)
        if old != new:
            clamped.append(f"{key}: {old!r} -> {new!r}")
        out[key] = new

    def _apply_float(key: str, lo: float, hi: float, default_val: float) -> None:
        old = out.get(key)
        new = round(_clamp_float(old, lo, hi, default_val), 4)
        if old != new:
            clamped.append(f"{key}: {old!r} -> {new!r}")
        out[key] = new

    _apply_int("render_width", 320, 7680, 1920)
    _apply_int("render_height", 240, 4320, 1080)
    _apply_int("internal_scale_factor", 1, 6, 3)
    _apply_int("anisotropic_filtering", 1, 16, 16)
    _apply_int("backend", 0, 2, 2)
    _apply_int("window_mode", 0, 2, 1)
    _apply_int("aspect_ratio", 0, 2, 1)
    _apply_int("language", 0, 6, 6)
    _apply_float("brightness", 0.5, 2.0, 1.0)
    _apply_float("audio_volume", 0.0, 1.0, 1.0)
    _apply_float("left_stick_deadzone", 0.0, 0.9, 0.15)
    _apply_float("right_stick_deadzone", 0.0, 0.9, 0.15)
    _apply_float("trigger_threshold", 0.05, 0.95, 0.35)
    _apply_float("vibration_strength", 0.0, 1.0, 1.0)

    msaa_raw = out.get("msaa_mode", 4)
    if msaa_raw not in VALID_MSAA_MODES:
        clamped.append(f"msaa_mode: {msaa_raw!r} -> 4")
        out["msaa_mode"] = 4

    return out, clamped


def migrate_settings_file(
    target_path: pathlib.Path,
    *,
    template_path: Optional[pathlib.Path] = None,
    dry_run: bool = False,
    create_backup: bool = True,
) -> Dict[str, Any]:
    defaults = load_template_defaults(template_path)

    existing: Dict[str, Any] = {}
    if target_path.is_file():
        raw = target_path.read_bytes()
        if raw.startswith(b"\xef\xbb\xbf"):
            raw = raw[3:]
        parsed = json.loads(raw.decode("utf-8"))
        if not isinstance(parsed, dict):
            raise ValueError(f"Settings file {target_path} must be a JSON object.")
        existing = parsed

    merged: Dict[str, Any] = {}
    added_keys: List[str] = []
    preserved_keys: List[str] = []

    for key, def_val in defaults.items():
        if key in existing:
            merged[key] = existing[key]
            preserved_keys.append(key)
        else:
            merged[key] = def_val
            added_keys.append(key)

    # Preserve any extra user/custom keys non-destructively
    for key, val in existing.items():
        if key not in merged:
            merged[key] = val
            preserved_keys.append(key)

    migrated, clamped_fields = sanitize_migrated_settings(merged)

    # Hard compliance guard: never write non-empty iso_path into a tracked .template.json
    if is_template_config_path(target_path) and str(migrated.get("iso_path", "")) != "":
        raise PermissionError(
            f"Refusing to write non-empty iso_path into tracked template '{target_path.name}'!"
        )

    backup_path_str: Optional[str] = None
    if not dry_run:
        target_path.parent.mkdir(parents=True, exist_ok=True)
        if create_backup and target_path.is_file():
            bak = target_path.with_suffix(target_path.suffix + ".bak")
            shutil.copy2(target_path, bak)
            backup_path_str = str(bak)
        tmp_path = target_path.with_suffix(target_path.suffix + ".tmp")
        tmp_path.write_text(
            json.dumps(migrated, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )
        tmp_path.replace(target_path)

    return {
        "ok": True,
        "target": str(target_path),
        "dry_run": dry_run,
        "backup_path": backup_path_str,
        "added_keys": added_keys,
        "preserved_count": len(preserved_keys),
        "clamped_fields": clamped_fields,
        "iso_path_preserved": bool(migrated.get("iso_path")),
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Non-destructively migrate user game_settings.json to latest schema defaults."
    )
    parser.add_argument("target", type=pathlib.Path, help="Path to user game_settings.json.")
    parser.add_argument(
        "--template",
        type=pathlib.Path,
        default=None,
        help="Optional path to config/game_settings.template.json.",
    )
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--no-backup", action="store_true")
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    try:
        res = migrate_settings_file(
            args.target,
            template_path=args.template,
            dry_run=args.dry_run,
            create_backup=not args.no_backup,
        )
    except (OSError, PermissionError, ValueError, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    print(json.dumps(res, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
