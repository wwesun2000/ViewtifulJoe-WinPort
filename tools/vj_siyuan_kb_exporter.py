#!/usr/bin/env python3
"""
Offline SiYuan KB Distillation & Cross-Project Template Backport Reporter.

Compiles `DECISIONS.md`, `docs/SIYUAN_KB_DRAFT_GVFJ08.md`, and
`docs/TEMPLATE_BACKPORT_CHECKLIST.md` into deterministic, zero-copyright,
offline SiYuan-ready Markdown and JSON archival artifacts without touching
any live SiYuan HTTP ports.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path
from typing import Iterable

SCHEMA_VERSION = "vj_siyuan_kb_archive_v1"

DRIVE_PATH_RE = re.compile(r"[A-Za-z]:[\\/][^\s\"'`]+")
DECISION_HEADING_RE = re.compile(r"^#{2,3}\s+(DEC-\d+)\s*[:：\-—]?\s*(.+)$")
KB_CARD_HEADING_RE = re.compile(r"^##\s+(卡片\s*\d+[^\n]*|Card\s*\d+[^\n]*)$", re.IGNORECASE)
FORBIDDEN_ASSET_PATH_RE = re.compile(
    r"(?:[A-Za-z]:[\\/][^\s\"']+\.(?:iso|gcm|dol|rel|eff|bkr))",
    re.IGNORECASE,
)


def _strip_drive_paths(text: str) -> str:
    return DRIVE_PATH_RE.sub("<REDACTED_LOCAL_PATH>", text)


def parse_decisions_markdown(text: str) -> list[dict[str, str]]:
    decisions: list[dict[str, str]] = []
    current: dict[str, str] | None = None
    body_lines: list[str] = []

    def flush() -> None:
        nonlocal current, body_lines
        if current is not None:
            summary_lines = [ln.strip() for ln in body_lines if ln.strip()]
            current["summary"] = _strip_drive_paths(" ".join(summary_lines[:3]))
            decisions.append(current)
            current = None
            body_lines = []

    for line in text.splitlines():
        m = DECISION_HEADING_RE.match(line.strip())
        if m:
            flush()
            current = {
                "id": m.group(1).strip(),
                "title": _strip_drive_paths(m.group(2).strip()),
                "summary": "",
            }
        elif current is not None:
            if line.strip().startswith("#"):
                flush()
            else:
                body_lines.append(line)
    flush()
    decisions.sort(key=lambda d: d["id"])
    return decisions


def parse_siyuan_kb_cards(text: str) -> tuple[dict[str, str], list[dict[str, str]]]:
    frontmatter: dict[str, str] = {}
    lines = text.splitlines()
    start_idx = 0
    if lines and lines[0].strip() == "---":
        for i in range(1, len(lines)):
            if lines[i].strip() == "---":
                start_idx = i + 1
                break
            if ":" in lines[i]:
                k, v = lines[i].split(":", 1)
                if k.strip() and v.strip():
                    frontmatter[k.strip()] = v.strip().strip('"').strip("'")

    cards: list[dict[str, str]] = []
    cur_title: str | None = None
    cur_lines: list[str] = []

    def flush() -> None:
        nonlocal cur_title, cur_lines
        if cur_title is not None:
            body = _strip_drive_paths("\n".join(cur_lines).strip())
            cards.append({"title": _strip_drive_paths(cur_title), "content": body})
            cur_title = None
            cur_lines = []

    for line in lines[start_idx:]:
        m = KB_CARD_HEADING_RE.match(line.strip())
        if m:
            flush()
            cur_title = m.group(1).strip()
        elif cur_title is not None:
            if line.strip().startswith("## "):
                flush()
            else:
                cur_lines.append(line)
    flush()
    return frontmatter, cards


def parse_backport_checklist(text: str) -> list[dict[str, str]]:
    modules: list[dict[str, str]] = []
    for line in text.splitlines():
        s = line.strip()
        if not s.startswith("|") or s.startswith("| :---") or s.startswith("| Domain"):
            continue
        cells = [c.strip() for c in s.strip("|").split("|")]
        if len(cells) >= 4:
            modules.append({
                "domain": _strip_drive_paths(cells[0].strip("* ")),
                "source_files": _strip_drive_paths(cells[1]),
                "capability": _strip_drive_paths(cells[2]),
                "requirements": _strip_drive_paths(cells[3]),
            })
    return modules


def build_siyuan_archive_bundle(
    decisions_path: Path,
    kb_draft_path: Path,
    backport_checklist_path: Path,
) -> tuple[dict, str]:
    dec_text = decisions_path.read_text(encoding="utf-8") if decisions_path.is_file() else ""
    kb_text = kb_draft_path.read_text(encoding="utf-8") if kb_draft_path.is_file() else ""
    bp_text = backport_checklist_path.read_text(encoding="utf-8") if backport_checklist_path.is_file() else ""

    decisions = parse_decisions_markdown(dec_text)
    frontmatter, kb_cards = parse_siyuan_kb_cards(kb_text)
    backport_modules = parse_backport_checklist(bp_text)

    md_lines = [
        "---",
        f'title: "{frontmatter.get("title", "GVFJ08 SiYuan KB Archive")}"',
        f'schema: "{SCHEMA_VERSION}"',
        'compliance: "Zero-Copyright / Zero-Local-Paths / Offline-Only"',
        "---",
        "",
        "# GVFJ08 离线思源知识库归档与模板反哺报告",
        "",
        f"- 决策条目数：{len(decisions)}",
        f"- 知识卡片数：{len(kb_cards)}",
        f"- 可反哺通用模块数：{len(backport_modules)}",
        "",
        "## 一、核心架构决策索引（DECISIONS）",
        "",
    ]
    for d in decisions:
        md_lines.append(f"- **{d['id']}**: {d['title']}")
    md_lines.extend(["", "## 二、知识库蒸馏卡片（SiYuan KB）", ""])
    for card in kb_cards:
        md_lines.append(f"### {card['title']}")
        md_lines.append(card["content"])
        md_lines.append("")
    md_lines.extend(["## 三、跨项目模板反哺清单（ngc-winport-template）", ""])
    md_lines.append("| Domain | Source Files | Reusable Capability | Backport Requirements |")
    md_lines.append("| :--- | :--- | :--- | :--- |")
    for mod in backport_modules:
        md_lines.append(
            f"| {mod['domain']} | {mod['source_files']} | {mod['capability']} | {mod['requirements']} |"
        )
    markdown_out = _strip_drive_paths("\n".join(md_lines).rstrip() + "\n")

    digest = hashlib.sha256(markdown_out.encode("utf-8")).hexdigest()
    bundle = {
        "schema": SCHEMA_VERSION,
        "offline_only": True,
        "live_siyuan_http_touched": False,
        "frontmatter": frontmatter,
        "counts": {
            "decisions": len(decisions),
            "kb_cards": len(kb_cards),
            "backport_modules": len(backport_modules),
        },
        "decisions": decisions,
        "kb_cards": kb_cards,
        "backport_modules": backport_modules,
        "markdown_sha256": digest,
    }
    return bundle, markdown_out


def export_siyuan_archive(
    repo_root: Path,
    out_dir: Path,
) -> dict:
    repo_root = repo_root.resolve()
    out_dir = out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    bundle, md_text = build_siyuan_archive_bundle(
        repo_root / "DECISIONS.md",
        repo_root / "docs" / "SIYUAN_KB_DRAFT_GVFJ08.md",
        repo_root / "docs" / "TEMPLATE_BACKPORT_CHECKLIST.md",
    )

    md_path = out_dir / "siyuan_kb_archive_gvfj08.md"
    json_path = out_dir / "siyuan_kb_archive_gvfj08.json"
    json_text = json.dumps(bundle, ensure_ascii=False, indent=2, sort_keys=True) + "\n"

    md_path.write_text(md_text, encoding="utf-8")
    json_path.write_text(json_text, encoding="utf-8")

    has_drive_leak = bool(DRIVE_PATH_RE.search(md_text) or DRIVE_PATH_RE.search(json_text))
    has_copyright_path = bool(
        FORBIDDEN_ASSET_PATH_RE.search(md_text) or FORBIDDEN_ASSET_PATH_RE.search(json_text)
    )

    return {
        "ok": (not has_drive_leak) and (not has_copyright_path),
        "md_path": str(md_path),
        "json_path": str(json_path),
        "markdown_sha256": bundle["markdown_sha256"],
        "counts": bundle["counts"],
        "has_drive_leak": has_drive_leak,
        "has_copyright_path": has_copyright_path,
    }


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Offline SiYuan KB Distillation & Template Backport Reporter"
    )
    parser.add_argument("--repo", type=Path, default=Path("."), help="Repository root")
    parser.add_argument("--out-dir", type=Path, required=True, help="Output directory for archive files")
    args = parser.parse_args(list(argv) if argv is not None else None)

    report = export_siyuan_archive(args.repo, args.out_dir)
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
