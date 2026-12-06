#!/usr/bin/env python3
"""
Merge a trilingual Viewtiful Joe WinPort delta patch JSON (e.g.
assets/locales/vj_locales_stage4_7_patch.json) into assets/locales/{zh_CN,en_US,ja_JP}.json.

Features:
  - Preserves UTF-8 without BOM and all existing keys in target locale files.
  - Verifies symmetric keys across zh_CN / en_US / ja_JP, valid ComicPaletteToken,
    valid OverlayScope, non-empty text, and zero leaked control codes.
  - Supports --dry-run and --overwrite (default: preserve existing keys unless --overwrite).
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

VALID_PALETTES = {
    "DialogueWhite",
    "HeroRed",
    "VfxGold",
    "AlertYellow",
    "SystemCyan",
    "OutlineBlack",
    "ShadowDark",
}

VALID_SCOPES = {
    "StoryDialogue",
    "FunctionalMenu",
    "SystemPrompt",
    "StylizedArtSkip",
}

LOCALES = ("zh_CN", "en_US", "ja_JP")
# Allow legitimate Viewtiful Joe pagination break '<04>', reject any other leaked <XX> hex code or control byte.
CONTROL_CODE_RE = re.compile(r"<(?!04>)[0-9A-Fa-f]{2}>|[\x00-\x08\x0b\x0c\x0e-\x1f]")


def _normalize_patch_entries(patch: dict) -> tuple[dict | None, list[str]]:
    entries = patch.get("entries")
    if isinstance(entries, dict) and entries:
        return entries, []

    locales_obj = patch.get("locales")
    if not isinstance(locales_obj, dict) or not locales_obj:
        return None, ["Patch JSON must contain a non-empty 'entries' or 'locales' object"]

    errors: list[str] = []
    for loc in LOCALES:
        if not isinstance(locales_obj.get(loc), dict) or not locales_obj[loc]:
            errors.append(f"Patch 'locales' missing non-empty '{loc}' object")
    if errors:
        return None, errors

    key_sets = {loc: set(locales_obj[loc].keys()) for loc in LOCALES}
    base_keys = key_sets[LOCALES[0]]
    for loc in LOCALES[1:]:
        if key_sets[loc] != base_keys:
            errors.append(f"Patch 'locales.{loc}' keys do not match '{LOCALES[0]}'")
    if errors:
        return None, errors

    normalized: dict = {}
    for key in sorted(base_keys):
        zh_rec = locales_obj["zh_CN"][key]
        if not isinstance(zh_rec, dict):
            errors.append(f"Patch entry '{key}' must be an object")
            continue
        merged_item = {
            "palette": zh_rec.get("palette"),
            "scope": zh_rec.get("scope"),
            "page_tag": zh_rec.get("page_tag"),
        }
        for loc in LOCALES:
            rec = locales_obj[loc][key]
            merged_item[loc] = rec.get("text") if isinstance(rec, dict) else None
        normalized[key] = merged_item
    return normalized, errors


def validate_patch(patch: dict) -> list[str]:
    entries, norm_errors = _normalize_patch_entries(patch)
    if norm_errors or entries is None:
        return norm_errors or ["Patch JSON must contain a non-empty 'entries' object"]

    errors: list[str] = []

    for key, item in entries.items():
        if not isinstance(key, str) or not key.strip():
            errors.append("Empty key in patch")
            continue
        if not isinstance(item, dict):
            errors.append(f"Patch entry '{key}' must be an object")
            continue
        palette = item.get("palette")
        scope = item.get("scope")
        page_tag = item.get("page_tag")
        if palette not in VALID_PALETTES:
            errors.append(f"Patch entry '{key}' has invalid palette '{palette}'")
        if scope not in VALID_SCOPES:
            errors.append(f"Patch entry '{key}' has invalid scope '{scope}'")
        if not isinstance(page_tag, str) or not page_tag.strip():
            errors.append(f"Patch entry '{key}' missing valid 'page_tag'")

        for loc in LOCALES:
            text = item.get(loc)
            if not isinstance(text, str) or not text.strip():
                errors.append(f"Patch entry '{key}' missing or empty '{loc}' text")
            elif CONTROL_CODE_RE.search(text):
                errors.append(f"Patch entry '{key}' ({loc}) contains leaked control code")
    return errors


def merge_patch(
    patch_path: Path,
    locales_dir: Path,
    overwrite: bool = False,
    dry_run: bool = False,
) -> dict:
    raw = patch_path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        raise ValueError(f"Patch file has UTF-8 BOM: {patch_path}")
    patch = json.loads(raw.decode("utf-8"))
    errors = validate_patch(patch)
    if errors:
        raise ValueError("Patch validation failed:\n  " + "\n  ".join(errors[:20]))

    patch_entries, _ = _normalize_patch_entries(patch)
    assert patch_entries is not None
    summary: dict[str, dict[str, int]] = {}

    for loc in LOCALES:
        target = locales_dir / f"{loc}.json"
        if not target.is_file():
            raise FileNotFoundError(f"Missing target locale file: {target}")
        doc = json.loads(target.read_text(encoding="utf-8"))
        entries = doc.get("entries")
        if not isinstance(entries, dict):
            raise ValueError(f"Target locale '{target}' missing 'entries' object")

        added = 0
        updated = 0
        skipped = 0
        for key, item in patch_entries.items():
            record = {
                "text": item[loc],
                "palette": item["palette"],
                "page_tag": item["page_tag"],
                "scope": item["scope"],
            }
            if key in entries:
                if overwrite:
                    entries[key] = record
                    updated += 1
                else:
                    skipped += 1
            else:
                entries[key] = record
                added += 1

        if not dry_run:
            target.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

        summary[loc] = {
            "total": len(entries),
            "added": added,
            "updated": updated,
            "skipped": skipped,
        }

    return {
        "patch": str(patch_path),
        "locales_dir": str(locales_dir),
        "dry_run": dry_run,
        "overwrite": overwrite,
        "patch_entry_count": len(patch_entries),
        "results": summary,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Merge a trilingual Viewtiful Joe locale delta patch into assets/locales/*.json"
    )
    parser.add_argument(
        "--patch",
        default="assets/locales/vj_locales_stage4_7_patch.json",
        help="Path to the trilingual delta patch JSON",
    )
    parser.add_argument(
        "--locales-dir",
        default="assets/locales",
        help="Directory containing zh_CN.json, en_US.json, and ja_JP.json",
    )
    parser.add_argument(
        "--overwrite",
        action="store_true",
        help="Overwrite existing keys if already present in target locale files",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Validate and compute merge counts without writing target files",
    )
    args = parser.parse_args(argv)

    result = merge_patch(
        Path(args.patch),
        Path(args.locales_dir),
        overwrite=args.overwrite,
        dry_run=args.dry_run,
    )
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
