#!/usr/bin/env python3
"""Deterministic GitHub Release Notes & Checksum Summary Generator for Viewtiful Joe WinPort.

Composes clean bilingual (English / Simplified Chinese) Markdown release notes from:
  - Release tag version (e.g. v1.0.0)
  - SHA256SUMS.txt checksum manifest
  - CI verification summary JSON (e.g. output of tools/ci_local_verify.py)
  - Trilingual locale dictionaries under assets/locales/{zh_CN,en_US,ja_JP}.json
  - config/game_settings.template.json (strictly checks iso_path == ""; warns and exits non-zero
    unless --allow-dirty-config is explicitly passed).
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from typing import Any, Dict, List, Optional, Sequence, Tuple

SHA256_LINE_RE = re.compile(r"^(?P<hash>[0-9a-fA-F]{64})\s+\*?(?P<file>.+?)\s*$")
LOCALES: Tuple[str, ...] = ("zh_CN", "en_US", "ja_JP")


def parse_sha256sums(sha_path: pathlib.Path) -> List[Tuple[str, str]]:
    entries: List[Tuple[str, str]] = []
    for raw_line in sha_path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        m = SHA256_LINE_RE.match(line)
        if not m:
            raise ValueError(f"Invalid SHA256SUMS.txt line: '{line}'")
        entries.append((m.group("file").strip(), m.group("hash").lower()))
    entries.sort(key=lambda item: item[0])
    return entries


def read_locale_counts(locales_dir: pathlib.Path) -> Dict[str, int]:
    counts: Dict[str, int] = {}
    for loc in LOCALES:
        fp = locales_dir / f"{loc}.json"
        if not fp.is_file():
            counts[loc] = 0
            continue
        doc = json.loads(fp.read_text(encoding="utf-8"))
        entries = doc.get("entries", {})
        counts[loc] = len(entries) if isinstance(entries, dict) else 0
    return counts


def inspect_settings_template(template_path: pathlib.Path) -> Tuple[bool, str]:
    if not template_path.is_file():
        return False, f"Missing settings template: {template_path}"
    data = json.loads(template_path.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        return False, "game_settings.template.json root must be a JSON object."
    iso_val = data.get("iso_path", None)
    if iso_val != "":
        return (
            False,
            f"WARNING: Dirty config detected! game_settings.template.json has non-empty iso_path={iso_val!r} "
            "(must be empty string \"\" for zero-copyright release compliance).",
        )
    return True, "clean"


def summarize_ci_report(ci_data: Dict[str, Any]) -> Dict[str, Any]:
    steps = ci_data.get("steps", [])
    passed = 0
    failed = 0
    if isinstance(steps, list):
        for s in steps:
            if isinstance(s, dict):
                if str(s.get("status", "")).lower() == "passed":
                    passed += 1
                elif str(s.get("status", "")).lower() == "failed":
                    failed += 1
    overall_ok = bool(ci_data.get("ok", failed == 0))
    return {
        "ok": overall_ok,
        "passed_steps": int(ci_data.get("passed_steps", passed)),
        "failed_steps": int(ci_data.get("failed_steps", failed)),
        "total_steps": int(ci_data.get("total_steps", passed + failed)),
    }


def generate_release_notes(
    *,
    tag: str,
    sha256_entries: Sequence[Tuple[str, str]],
    ci_summary: Dict[str, Any],
    locale_counts: Dict[str, int],
    config_clean: bool,
    config_warning: str = "",
    changelog_highlights: Optional[Sequence[str]] = None,
) -> str:
    symmetric = len({locale_counts.get(loc, 0) for loc in LOCALES}) == 1
    ci_badge = "PASS" if ci_summary["ok"] else "FAIL"

    lines: List[str] = [
        f"# Viewtiful Joe: Revival (GVFJ08) WinPort — Release {tag}",
        "",
        f"> **Zero-Copyright Native Windows x64 C++20 Frontend** · **零版权原生 Windows x64 C++20 前端**",
        f"> Mount your own legally dumped `GVFJ08` disc image (`iso_path` ships empty by default).",
        "",
    ]

    if not config_clean:
        lines.extend(
            [
                f"> **COMPLIANCE WARNING / 合规警告**: {config_warning}",
                "",
            ]
        )

    lines.extend(
        [
            "## Verification & Localization Summary / 自动化校验与三语词库统计",
            "",
            "| Gate / 门禁项 | Status / 状态 | Details / 详情 |",
            "| :--- | :--- | :--- |",
            f"| CI Verification (`ci_local_verify.py`) | `{ci_badge}` | {ci_summary['passed_steps']}/{ci_summary['total_steps']} passed ({ci_summary['failed_steps']} failed) |",
            f"| Trilingual Locales (`zh_CN` / `en_US` / `ja_JP`) | `{'SYMMETRIC' if symmetric else 'ASYMMETRIC'}` | zh_CN={locale_counts.get('zh_CN', 0)}, en_US={locale_counts.get('en_US', 0)}, ja_JP={locale_counts.get('ja_JP', 0)} |",
            f"| Clean Template (`game_settings.template.json`) | `{'CLEAN' if config_clean else 'DIRTY'}` | `iso_path == \"\"` {'verified' if config_clean else 'VIOLATED'} |",
            "",
        ]
    )

    if changelog_highlights:
        lines.extend(["## Highlights / 更新亮点", ""])
        for item in changelog_highlights:
            lines.append(f"- {item}")
        lines.append("")

    lines.extend(
        [
            "## SHA256 Checksums / 发布包校验和 (`SHA256SUMS.txt`)",
            "",
            "| Artifact / 文件名 | SHA-256 |",
            "| :--- | :--- |",
        ]
    )
    if sha256_entries:
        for fname, digest in sha256_entries:
            lines.append(f"| `{fname}` | `{digest}` |")
    else:
        lines.append("| *(no checksums provided)* | `-` |")

    lines.append("")
    return "\n".join(lines)


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Generate deterministic bilingual GitHub Release notes with SHA256 and compliance checks."
    )
    parser.add_argument("--tag", required=True, help="Release tag version (e.g. v1.0.0).")
    parser.add_argument("--sha256sums", type=pathlib.Path, required=True, help="Path to SHA256SUMS.txt.")
    parser.add_argument("--ci-summary", type=pathlib.Path, required=True, help="Path to CI summary JSON.")
    parser.add_argument("--locales-dir", type=pathlib.Path, required=True, help="Path to assets/locales directory.")
    parser.add_argument(
        "--settings-template",
        type=pathlib.Path,
        required=True,
        help="Path to config/game_settings.template.json.",
    )
    parser.add_argument("--out", type=pathlib.Path, default=None, help="Output Markdown path.")
    parser.add_argument(
        "--allow-dirty-config",
        action="store_true",
        help="Emit warning but still return exit code 0 when iso_path is non-empty.",
    )
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    try:
        sha_entries = parse_sha256sums(args.sha256sums)
        ci_raw = json.loads(args.ci_summary.read_text(encoding="utf-8"))
        ci_summary = summarize_ci_report(ci_raw)
        locale_counts = read_locale_counts(args.locales_dir)
        config_clean, config_msg = inspect_settings_template(args.settings_template)
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2

    if not config_clean:
        print(config_msg, file=sys.stderr)

    md = generate_release_notes(
        tag=args.tag,
        sha256_entries=sha_entries,
        ci_summary=ci_summary,
        locale_counts=locale_counts,
        config_clean=config_clean,
        config_warning="" if config_clean else config_msg,
    )

    if args.out is not None:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(md, encoding="utf-8")
    else:
        print(md, end="")

    if not config_clean and not args.allow_dirty_config:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
