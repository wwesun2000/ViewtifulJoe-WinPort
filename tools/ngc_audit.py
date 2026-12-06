#!/usr/bin/env python3
"""
Day-1 engineering & compliance gate for NGC Windows static recompilation ports:
  1. Zero non-entry HLE `case 0x80......:` audit against `re_data/*symbols*.json` (when present),
     auto-resolving `.text` bounds from `re_data/vj_dol_layout.json` when available.
  2. Zero copyrighted asset / firmware / hardcoded local-drive-path audit (src/, tests/, config/).
  3. Optional `--check-todos` scan for leftover TODO/FIXME/XXX markers in tracked sources.
  4. Optional `--check-launcher-static` DEC-004 zero-motion audit on `src/launcher/`.
  5. Phase 4 verified function-entry anchor check (`re_data/re_anchors_phase4_gameplay.json`
     against `re_data/*symbols*.json` `.text` entries when both files are present).
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

DEFAULT_TEXT_LO = 0x800034C0
DEFAULT_TEXT_HI = 0x80180000

FORBIDDEN_EXTS = {
    ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".wia", ".wbfs", ".wux",
    ".dol", ".rel", ".elf", ".gci", ".bnr", ".sav", ".bin", ".img", ".rom",
    ".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2", ".dat",
}
FORBIDDEN_NAMES_RE = re.compile(
    r"(main\.dol|apploader\.img|opening\.bnr|ipl.*\.bin|dsp_.*\.bin|.*bios.*)",
    re.IGNORECASE,
)
DRIVE_PATH_RE = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:(?:\\\\|[/\\])(?![\"'nrt])")
DRIVE_PATH_ALLOW_MARKER = "ngc-audit: allow-drive-path"
DRIVE_PATH_SCAN_PREFIXES = ("src/", "tests/", "config/")
DRIVE_PATH_SCAN_EXTS = {
    ".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx",
    ".py", ".json", ".toml", ".ini", ".cfg", ".yml", ".yaml",
}
CASE_RE = re.compile(r"case\s+(0x80[0-9A-Fa-f]{6})u?\s*:")
TODO_RE = re.compile(r"\b(TODO|FIXME|XXX)\b")
SOURCE_EXTS = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".py"}
CPP_EXTS = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx"}
LAUNCHER_MOTION_RE = re.compile(
    r"\b(SetTimer|KillTimer|WM_TIMER|AlphaBlend|AnimateWindow|timeSetEvent)\b"
)
HEX_ADDR_RE = re.compile(r"^0x[0-9A-Fa-f]{8}$")


def list_checked_files(root: Path) -> list[Path]:
    if (root / ".git").exists():
        try:
            out = subprocess.check_output(
                ["git", "ls-files"],
                cwd=root,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            return [root / line.strip() for line in out.splitlines() if line.strip()]
        except Exception:
            pass
    return [p for p in root.rglob("*") if p.is_file() and ".git" not in p.parts]


def resolve_text_range(
    root: Path,
    cli_lo: int | None,
    cli_hi: int | None,
    dol_layout_arg: str | None,
) -> tuple[int, int, str]:
    layout_path = (
        Path(dol_layout_arg)
        if dol_layout_arg
        else (root / "re_data" / "vj_dol_layout.json")
    )
    if not layout_path.is_absolute():
        layout_path = (root / layout_path).resolve()

    lo = cli_lo
    hi = cli_hi
    source = "cli" if (cli_lo is not None and cli_hi is not None) else "default_template"

    if (lo is None or hi is None) and layout_path.is_file():
        try:
            layout = json.loads(layout_path.read_text(encoding="utf-8"))
            text_range = layout.get("text_range")
            if isinstance(text_range, list) and len(text_range) == 2:
                layout_lo = int(str(text_range[0]), 0)
                layout_hi = int(str(text_range[1]), 0)
                if lo is None:
                    lo = layout_lo
                if hi is None:
                    hi = layout_hi
                source = layout_path.name if (cli_lo is None and cli_hi is None) else "cli+dol_layout"
        except Exception:
            pass

    if lo is None:
        lo = DEFAULT_TEXT_LO
    if hi is None:
        hi = DEFAULT_TEXT_HI
    return lo, hi, source


def audit_drive_paths(root: Path) -> list[dict]:
    violations: list[dict] = []
    for path in list_checked_files(root):
        if not path.is_file() or path.suffix.lower() not in DRIVE_PATH_SCAN_EXTS:
            continue
        rel = path.relative_to(root).as_posix()
        if not rel.startswith(DRIVE_PATH_SCAN_PREFIXES):
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        for idx, line in enumerate(text.splitlines(), start=1):
            if DRIVE_PATH_ALLOW_MARKER in line:
                continue
            m = DRIVE_PATH_RE.search(line)
            if m:
                violations.append({"file": rel, "line": idx, "match": m.group(0)})
    return violations


def audit_hygiene(root: Path) -> list[str]:
    errors: list[str] = []
    gi = root / ".gitignore"
    if not gi.is_file():
        errors.append("Missing .gitignore")
    else:
        gi_text = gi.read_text(encoding="utf-8", errors="replace")
        for pat in ("*.iso", "*.gcm", "*.dol", "*bios*", "saves/"):
            if pat not in gi_text:
                errors.append(f".gitignore missing pattern: {pat}")

    for path in list_checked_files(root):
        if not path.exists():
            continue
        rel = path.relative_to(root).as_posix()
        if path.suffix.lower() in FORBIDDEN_EXTS or FORBIDDEN_NAMES_RE.search(path.name):
            errors.append(f"Forbidden disc/firmware/game asset present or tracked: {rel}")
        if rel.startswith("config/") and path.suffix.lower() == ".json" and path.is_file():
            try:
                raw = path.read_text(encoding="utf-8")
                cfg = json.loads(raw)
                if cfg.get("iso_path", "") != "":
                    errors.append(f"{rel}: iso_path must be empty string")
            except Exception as exc:
                errors.append(f"{rel}: invalid JSON ({exc})")

    for hit in audit_drive_paths(root):
        errors.append(
            f"{hit['file']}:{hit['line']}: contains hardcoded local drive path ({hit['match']})"
        )
    return errors


def audit_hle_entries(root: Path, text_lo: int, text_hi: int) -> dict:
    sym_files = sorted((root / "re_data").glob("*symbols*.json")) if (root / "re_data").is_dir() else []
    if not sym_files:
        return {
            "status": "skipped_no_symbols_yet",
            "text_lo": hex(text_lo),
            "text_hi": hex(text_hi),
            "violations": [],
        }
    data = json.loads(sym_files[0].read_text(encoding="utf-8"))
    entries = {s["address"] for s in data.get("symbols", []) if s.get("section") == ".text"}
    violations: list[dict] = []
    runtime_dir = root / "src" / "runtime"
    if runtime_dir.is_dir():
        for cpp in sorted(runtime_dir.glob("*.cpp")):
            txt = cpp.read_text(encoding="utf-8", errors="replace")
            bad = [
                hex(int(m, 16))
                for m in CASE_RE.findall(txt)
                if text_lo <= int(m, 16) < text_hi and int(m, 16) not in entries
            ]
            if bad:
                violations.append({"file": cpp.relative_to(root).as_posix(), "non_entry_cases": bad})
    return {
        "status": "checked" if not violations else "failed",
        "symbol_file": sym_files[0].name,
        "text_lo": hex(text_lo),
        "text_hi": hex(text_hi),
        "entry_count": len(entries),
        "violations": violations,
    }


def audit_launcher_static(root: Path) -> list[dict]:
    """DEC-004 zero-motion audit: forbids timer/animation Win32 APIs in src/launcher/."""
    violations: list[dict] = []
    launcher_dir = root / "src" / "launcher"
    if not launcher_dir.is_dir():
        return violations
    for path in sorted(launcher_dir.rglob("*")):
        if not path.is_file() or path.suffix.lower() not in CPP_EXTS:
            continue
        rel = path.relative_to(root).as_posix()
        for idx, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), start=1):
            for m in LAUNCHER_MOTION_RE.finditer(line):
                violations.append({"file": rel, "line": idx, "symbol": m.group(1)})
    return violations


def _collect_verified_phase4_fn_addrs(doc: dict) -> list[tuple[str, int]]:
    out: list[tuple[str, int]] = []

    def add_if_hex(context: str, raw: object) -> None:
        if isinstance(raw, str) and HEX_ADDR_RE.match(raw.strip()):
            out.append((context, int(raw.strip(), 16)))

    pipeline = doc.get("main_loop_pipeline")
    if isinstance(pipeline, dict):
        add_if_hex("main_loop_pipeline.entry_addr", pipeline.get("entry_addr"))
        for idx, item in enumerate(pipeline.get("init_sequence", [])):
            if isinstance(item, dict) and item.get("confidence") == "Verified":
                add_if_hex(f"main_loop_pipeline.init_sequence[{idx}].addr", item.get("addr"))
        for idx, item in enumerate(pipeline.get("per_frame_tick_order", [])):
            if isinstance(item, dict) and item.get("confidence") == "Verified":
                add_if_hex(f"main_loop_pipeline.per_frame_tick_order[{idx}].addr", item.get("addr"))
        soft_reset = pipeline.get("soft_reset_check")
        if isinstance(soft_reset, dict) and soft_reset.get("confidence") == "Verified":
            add_if_hex("main_loop_pipeline.soft_reset_check.cleanup_func", soft_reset.get("cleanup_func"))

    for idx, tr in enumerate(doc.get("state_machine_transitions", [])):
        if isinstance(tr, dict) and tr.get("confidence") == "Verified":
            add_if_hex(f"state_machine_transitions[{idx}].handler_addr", tr.get("handler_addr"))

    for section_key in ("g_sys_verified_offsets", "g_title_ctx_verified_offsets"):
        for idx, item in enumerate(doc.get(section_key, [])):
            if not isinstance(item, dict) or item.get("confidence") != "Verified":
                continue
            for j, obs in enumerate(item.get("observed_in", [])):
                add_if_hex(f"{section_key}[{idx}].observed_in[{j}]", obs)

    return out


def audit_phase4_anchors(root: Path) -> dict:
    """Checks that all Verified function entry addresses in re_anchors_phase4_gameplay.json exist in .text symbols."""
    re_dir = root / "re_data"
    anchor_path = re_dir / "re_anchors_phase4_gameplay.json"
    sym_files = sorted(re_dir.glob("*symbols*.json")) if re_dir.is_dir() else []
    if not anchor_path.is_file() or not sym_files:
        return {
            "status": "skipped_missing_files",
            "checked_count": 0,
            "violations": [],
        }

    sym_data = json.loads(sym_files[0].read_text(encoding="utf-8"))
    entries = {s["address"] for s in sym_data.get("symbols", []) if s.get("section") == ".text"}
    anchor_doc = json.loads(anchor_path.read_text(encoding="utf-8"))
    addrs = _collect_verified_phase4_fn_addrs(anchor_doc)

    violations: list[dict] = []
    for ctx, addr in addrs:
        if addr not in entries:
            violations.append({"context": ctx, "address": f"0x{addr:08X}"})

    return {
        "status": "checked" if not violations else "failed",
        "anchor_file": anchor_path.name,
        "symbol_file": sym_files[0].name,
        "checked_count": len(addrs),
        "violations": violations,
    }


def audit_todos(root: Path) -> list[dict]:
    violations: list[dict] = []
    for path in list_checked_files(root):
        if not path.is_file() or path.suffix.lower() not in SOURCE_EXTS:
            continue
        rel = path.relative_to(root).as_posix()
        if not (rel.startswith("src/") or rel.startswith("include/") or rel.startswith("tests/")):
            continue
        for idx, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), start=1):
            m = TODO_RE.search(line)
            if m:
                violations.append({"file": rel, "line": idx, "marker": m.group(1)})
    return violations


def main() -> int:
    ap = argparse.ArgumentParser(description="NGC WinPort template hygiene & HLE audit")
    ap.add_argument("repo", nargs="?", default=".")
    ap.add_argument("--text-lo", type=lambda s: int(s, 0), default=None)
    ap.add_argument("--text-hi", type=lambda s: int(s, 0), default=None)
    ap.add_argument("--dol-layout", default=None, help="Optional path to vj_dol_layout.json")
    ap.add_argument(
        "--check-todos",
        action="store_true",
        help="Fail if TODO/FIXME/XXX markers exist in tracked src/include/tests",
    )
    ap.add_argument(
        "--check-launcher-static",
        action="store_true",
        help="Fail if DEC-004 forbidden motion/timer APIs (SetTimer/AlphaBlend/AnimateWindow) appear in src/launcher/",
    )
    args = ap.parse_args()
    root = Path(args.repo).resolve()

    text_lo, text_hi, range_source = resolve_text_range(root, args.text_lo, args.text_hi, args.dol_layout)
    hygiene_errors = audit_hygiene(root)
    drive_path_violations = audit_drive_paths(root)
    hle_result = audit_hle_entries(root, text_lo, text_hi)
    phase4_anchor_result = audit_phase4_anchors(root)
    todo_violations = audit_todos(root) if args.check_todos else []
    launcher_static_violations = audit_launcher_static(root) if args.check_launcher_static else []

    ok = (
        len(hygiene_errors) == 0
        and len(drive_path_violations) == 0
        and len(hle_result["violations"]) == 0
        and len(phase4_anchor_result["violations"]) == 0
        and len(todo_violations) == 0
        and len(launcher_static_violations) == 0
    )
    payload = {
        "repo": str(root),
        "passed": ok,
        "text_range_source": range_source,
        "hygiene_errors": hygiene_errors,
        "drive_path_violations": drive_path_violations,
        "hle_audit": hle_result,
        "phase4_anchor_audit": phase4_anchor_result,
    }
    if args.check_todos:
        payload["todo_violations"] = todo_violations
    if args.check_launcher_static:
        payload["launcher_static_violations"] = launcher_static_violations
    print(json.dumps(payload, ensure_ascii=False, indent=2))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
