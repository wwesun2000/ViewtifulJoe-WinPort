#!/usr/bin/env python3
"""Wave 7 Phase 5 Unified Release, SiYuan KB Export & Template Backport Orchestrator.

Pure Python 3.11+ stdlib closeout orchestrator automating:
  1. Zero-copyright release preflight verification (ISO/GCM/DOL/REL/BIOS/REA leaks, iso_path == "")
  2. Clean `ngc-winport-template` backport staging + leak verification (zero GVFJ08 / 0x80xxxxxx leaks)
  3. `ngc-winport-kit` skill evolution summary
  4. SiYuan KB additive/fork-only new-project entry payload (`siyuan_kb_viewtiful_joe_entry.md`)
  5. Unified `phase5_gate_summary.json` (`ready_for_phase5_ship` + exact `blockers`)

NEVER modifies external template directories outside `--stage-out` unless BOTH
`--apply-template-dir <path>` AND `--confirm-apply-template` are passed in `execute` mode.
"""

from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Set, Tuple

FORBIDDEN_COPYRIGHT_EXTS: Set[str] = {
    ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".wia", ".wbfs",
    ".dol", ".rel", ".elf", ".rom", ".bios", ".gci", ".bnr",
}

EXCLUDED_BACKPORT_PREFIXES: Tuple[str, ...] = (
    "src/decompiled/",
    "re_data/",
    "assets/locales/",
)

BACKPORT_SCAN_SUBDIRS: Tuple[str, ...] = (
    "src/runtime",
    "src/gfx",
    "src/l10n",
    "src/launcher",
)

TEXT_EXTS: Set[str] = {".hpp", ".h", ".cpp", ".c", ".py", ".json", ".md", ".cmake", ".txt"}

RE_MEM1_ADDR = re.compile(r"\b0x80[0-9A-Fa-f]{6}(?:[uU][lL]{0,2})?\b")
ALLOWED_HW_CONSTANTS: Set[str] = {"0x80000000", "0x80000000u", "0x80000200", "0x80000200u"}
RE_GAME_SPECIFIC = re.compile(r"\b(GVFJ08|GVFE08|GVFP08|Viewtiful\s+Joe)\b", re.IGNORECASE)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def run_release_preflight(repo_root: Path) -> Dict[str, Any]:
    copyright_leaks: List[str] = []
    rea_evidence_leaks: List[str] = []
    template_iso_ok = True
    template_iso_error = ""

    for p in sorted(repo_root.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(repo_root).as_posix()
        if rel.startswith(".git/"):
            continue
        if p.suffix.lower() in FORBIDDEN_COPYRIGHT_EXTS:
            copyright_leaks.append(rel)
        if rel.startswith("re_data/rea_evidence/"):
            rea_evidence_leaks.append(rel)

    tmpl_path = repo_root / "config" / "game_settings.template.json"
    if tmpl_path.is_file():
        try:
            with tmpl_path.open("r", encoding="utf-8") as f:
                data = json.load(f)
            iso_val = data.get("iso_path", "")
            if iso_val != "":
                template_iso_ok = False
                template_iso_error = f"config/game_settings.template.json has non-empty iso_path: {iso_val!r}"
        except (OSError, json.JSONDecodeError) as exc:
            template_iso_ok = False
            template_iso_error = f"Failed to parse config/game_settings.template.json: {exc}"

    ok = (len(copyright_leaks) == 0) and (len(rea_evidence_leaks) == 0) and template_iso_ok
    return {
        "ok": ok,
        "copyright_leaks": copyright_leaks,
        "rea_evidence_leaks": rea_evidence_leaks,
        "template_iso_clean": template_iso_ok,
        "template_iso_error": template_iso_error,
    }


def scan_template_backport_candidates(repo_root: Path) -> Dict[str, Any]:
    approved_files: List[Dict[str, Any]] = []
    leaks: List[Dict[str, Any]] = []

    for subdir in BACKPORT_SCAN_SUBDIRS:
        base = repo_root / subdir
        if not base.is_dir():
            continue
        for p in sorted(base.rglob("*")):
            if not p.is_file():
                continue
            rel = p.relative_to(repo_root).as_posix()
            if any(rel.startswith(pref) for pref in EXCLUDED_BACKPORT_PREFIXES):
                continue
            if p.suffix.lower() not in TEXT_EXTS:
                continue

            with p.open("r", encoding="utf-8", errors="replace") as f:
                text = f.read()

            file_leaks: List[str] = []
            for m in RE_MEM1_ADDR.finditer(text):
                tok = m.group(0)
                if tok.lower() not in {c.lower() for c in ALLOWED_HW_CONSTANTS}:
                    file_leaks.append(f"MEM1 address leak: {tok}")
            for m in RE_GAME_SPECIFIC.finditer(text):
                file_leaks.append(f"Game-specific token leak: {m.group(0)}")

            if file_leaks:
                leaks.append({"file": rel, "issues": sorted(set(file_leaks))})
            else:
                approved_files.append({
                    "relative_path": rel,
                    "size_bytes": p.stat().st_size,
                    "sha256": sha256_file(p),
                })

    return {
        "ok": len(leaks) == 0,
        "approved_count": len(approved_files),
        "approved_files": approved_files,
        "leaks": leaks,
    }


def render_siyuan_kb_markdown(version: str, preflight: Dict[str, Any], backport: Dict[str, Any]) -> str:
    now_iso = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    lines = [
        f"# Viewtiful Joe WinPort ({version}) — Phase 5 经验沉淀与模板反哺档案",
        "",
        "> **Mode**: Additive / Fork-Only (strictly creates a new project note; never overwrites historical template notes)",
        f"> **Generated (UTC)**: `{now_iso}`",
        "",
        "## 1. Verified Patterns (可复用架构模式)",
        "- **Dual GFX Parity (Vulkan 1.3 + D3D11)**: Headless offscreen RGBA8 FNV-1a parity, symmetric 2D ortho bounds centered on `[0..640]`, DEC-022 4:3 FMV pillarbox isolation, and `GXCopyTex` EFB cache invalidation.",
        "- **Zero Non-Entry Hook Static Recompilation**: Every `DecompDispatchRegistry` handler targets a 4-byte aligned entry point verified verbatim in `re_data/vj_text_symbols.json`.",
        "- **DEC-004 Zero-Motion Static Launcher**: Pure C++20 static comic panel command list with zero Win32 timers/animations and clean `iso_path == \"\"` template guard.",
        "- **DEC-022 Comic GPU Text Compositor**: Preserves original 7-color palette (`DialogueWhite`, `HeroRed`, `VfxGold`, `AlertYellow`, `SystemCyan`, `OutlineBlack`, `ShadowDark`), `StylizedArtSkip`, `<04>` pagination, and CJK kinsoku wrapping.",
        "",
        "## 2. Pitfalls & Anti-Patterns (反例与防漂移红线)",
        "- Never include Win32 headers inside non-Win32 `.hpp` headers; isolate platform APIs in `.cpp` translation units.",
        "- Never leave unclosed `std::ofstream` / `std::ifstream` handles before `std::filesystem::remove` on Windows.",
        "- Never leak `0x80xxxxxx` game-specific MEM1 addresses or `GVFJ08` identifiers into `ngc-winport-template` backports.",
        "- Never ship `.iso` / `.gcm` / `.dol` / `.rel` / BIOS dumps or `re_data/rea_evidence/` inside Git or release archives.",
        "",
        "## 3. ngc-winport-kit Skill Evolution Summary",
        "- Added Wave 7 live runtime wiring hub, dual-backend headless parity comparison, Tarjan SCC include-cycle DAG gate, and automated `--mcp-stdio` Stage 1..7 playtest + showcase staging harness.",
        "",
        "## 4. Phase 5 Verification Snapshot",
        f"- **Release Preflight Clean**: `{preflight['ok']}` (copyright leaks: `{len(preflight['copyright_leaks'])}`, REA leaks: `{len(preflight['rea_evidence_leaks'])}`)",
        f"- **Template Backport Candidates**: `{backport['approved_count']}` approved, `{len(backport['leaks'])}` leaks detected",
        "",
    ]
    return "\n".join(lines)


def orchestrate_phase5(
    repo_root: Path,
    stage_out: Path,
    mode: str,
    version: str,
    apply_template_dir: Optional[Path] = None,
    confirm_apply_template: bool = False,
) -> Dict[str, Any]:
    root = repo_root.resolve()
    preflight = run_release_preflight(root)
    backport = scan_template_backport_candidates(root)
    siyuan_md = render_siyuan_kb_markdown(version, preflight, backport)

    blockers: List[str] = []
    if not preflight["ok"]:
        if preflight["copyright_leaks"]:
            blockers.append(f"Copyrighted assets present: {preflight['copyright_leaks']}")
        if preflight["rea_evidence_leaks"]:
            blockers.append(f"REA evidence leaks present: {preflight['rea_evidence_leaks']}")
        if not preflight["template_iso_clean"]:
            blockers.append(preflight["template_iso_error"])
    if not backport["ok"]:
        blockers.append(f"Template backport leaks in {len(backport['leaks'])} file(s)")

    if apply_template_dir is not None and not confirm_apply_template:
        blockers.append("Refused --apply-template-dir without explicit --confirm-apply-template guard.")

    ready = (len(blockers) == 0)

    staged_files: List[Dict[str, str]] = []
    applied_to_template = False

    gate_summary: Dict[str, Any] = {
        "schema": "vj.w7.phase5_gate_summary.v1",
        "version": version,
        "mode": mode,
        "repo_root": root.as_posix(),
        "ready_for_phase5_ship": ready,
        "blockers": blockers,
        "preflight_ok": preflight["ok"],
        "backport_ok": backport["ok"],
        "approved_backport_files": backport["approved_count"],
        "staged_artifacts": staged_files,
        "applied_to_template": applied_to_template,
    }

    if mode == "execute":
        stage_out.mkdir(parents=True, exist_ok=True)
        p_preflight = stage_out / "release_preflight.json"
        p_backport = stage_out / "template_backport_manifest.json"
        p_siyuan = stage_out / "siyuan_kb_viewtiful_joe_entry.md"
        p_summary = stage_out / "phase5_gate_summary.json"

        with p_preflight.open("w", encoding="utf-8") as f:
            json.dump(preflight, f, indent=2)
        with p_backport.open("w", encoding="utf-8") as f:
            json.dump(backport, f, indent=2)
        with p_siyuan.open("w", encoding="utf-8") as f:
            f.write(siyuan_md)

        for p in (p_preflight, p_backport, p_siyuan):
            staged_files.append({"file": p.name, "sha256": sha256_file(p)})

        if apply_template_dir is not None and confirm_apply_template and ready:
            apply_template_dir.mkdir(parents=True, exist_ok=True)
            for item in backport["approved_files"]:
                rel = item["relative_path"]
                dst = apply_template_dir / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(root / rel, dst)
            applied_to_template = True
            gate_summary["applied_to_template"] = True

        with p_summary.open("w", encoding="utf-8") as f:
            json.dump(gate_summary, f, indent=2)
        staged_files.append({"file": p_summary.name, "sha256": sha256_file(p_summary)})

    return {
        "gate_summary": gate_summary,
        "release_preflight": preflight,
        "template_backport_manifest": backport,
        "siyuan_kb_markdown": siyuan_md,
    }


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Viewtiful Joe WinPort Phase 5 Unified Release & Backport Orchestrator")
    p.add_argument("--repo", default=".", help="Repository root directory")
    p.add_argument("--stage-out", default="build/phase5_stage", help="Staging output directory")
    p.add_argument("--mode", choices=("dry-run", "execute"), default="dry-run")
    p.add_argument("--version", default="v1.0.0-w7", help="Release version tag")
    p.add_argument("--json-report", default=None, help="Optional full JSON report output path")
    p.add_argument("--apply-template-dir", default=None, help="Optional target template directory (requires --confirm-apply-template)")
    p.add_argument("--confirm-apply-template", action="store_true", help="Explicit guard to allow writing to --apply-template-dir")
    return p.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)
    result = orchestrate_phase5(
        repo_root=Path(args.repo),
        stage_out=Path(args.stage_out),
        mode=args.mode,
        version=args.version,
        apply_template_dir=Path(args.apply_template_dir) if args.apply_template_dir else None,
        confirm_apply_template=args.confirm_apply_template,
    )
    if args.json_report:
        out_p = Path(args.json_report)
        out_p.parent.mkdir(parents=True, exist_ok=True)
        with out_p.open("w", encoding="utf-8") as f:
            json.dump(result["gate_summary"], f, indent=2)

    summary = result["gate_summary"]
    print(json.dumps({
        "ready_for_phase5_ship": summary["ready_for_phase5_ship"],
        "mode": summary["mode"],
        "blockers": len(summary["blockers"]),
        "approved_backport_files": summary["approved_backport_files"],
    }))
    return 0 if summary["ready_for_phase5_ship"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
