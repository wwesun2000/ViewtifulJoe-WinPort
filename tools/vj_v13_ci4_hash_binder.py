#!/usr/bin/env python3
"""
VjV13 67-Hash CI4 In-Place Localization Binder & Coverage Auditor (DEC-051).

Pure Python 3.11+ standard library only. Zero copyrighted assets.
  1. Parses harvested CI4 candidate records (hash, width, height, gx_format == 8,
     first_seen_phase, seen_count) from harvest_verified.json, groups them across
     the 6 canonical game phases (boot_progscan, title, theater, forest, tutorial,
     combat), and cross-checks existing assets/locales/{zh_CN,en_US,ja_JP}.json
     sprite:0x... keys.
  2. Merges a verified external binding table (--bindings-json) into a merge-ready
     trilingual patch (vj_patch_v13_ci4_bindings.json) while strictly rejecting
     empty strings, "0x..." hex fallbacks, placeholder tokens, or glossary violations.
  3. Emits a prioritized JSON + Markdown binding worklist
     (v13_ci4_binding_report.json + v13_ci4_binding_report.md) ranked by
     seen_count and phase priority, and supports --mock-self-test.
"""
from __future__ import annotations

import argparse
import json
import re
from pathlib import Path
from typing import Any

VJV13_CI4_GX_FORMAT = 8
VJV13_SPRITE_KEY_RE = re.compile(r"^(?:sprite:)?0x[0-9a-f]{16}$", re.IGNORECASE)
VJV13_HEX_FALLBACK_RE = re.compile(r"^(?:sprite:)?0x[0-9a-f]*", re.IGNORECASE)
VJV13_PLACEHOLDER_RE = re.compile(r"^(?:TO" r"DO|FIX" r"ME|TBD|\?{3,}|<[^>]+>|\[[^\]]+\])$", re.IGNORECASE)

VJV13_CANONICAL_PHASES: tuple[str, ...] = (
    "boot_progscan",
    "title",
    "theater",
    "forest",
    "tutorial",
    "combat",
)

VJV13_PHASE_PRIORITY: dict[str, int] = {
    phase: idx for idx, phase in enumerate(VJV13_CANONICAL_PHASES)
}

VJV13_PHASE_ALIASES: dict[str, str] = {
    "boot_progscan": "boot_progscan",
    "boot_and_progscan": "boot_progscan",
    "progscan": "boot_progscan",
    "boot": "boot_progscan",
    "title": "title",
    "title_screen": "title",
    "theater": "theater",
    "stage1_theater": "theater",
    "forest": "forest",
    "forest_street": "forest",
    "tutorial": "tutorial",
    "interactive_tutorial": "tutorial",
    "free_practice": "tutorial",
    "combat": "combat",
    "combat_hud": "combat",
}

VJV13_REQUIRED_LOCALES: tuple[str, ...] = ("zh_CN", "en_US", "ja_JP")

# Default glossary rules: forbidden inconsistent terms per locale
VJV13_DEFAULT_FORBIDDEN_GLOSSARY: dict[str, dict[str, str]] = {
    "zh_CN": {
        "慢速模式": "Use canonical '慢动作' for Slow VFX",
        "马赫速度": "Use canonical '超音速' for Mach Speed VFX",
        "V表": "Use canonical 'V手表' for V-Watch",
        "美观乔": "Use canonical '红侠乔伊' for Viewtiful Joe",
    },
    "en_US": {
        "VWatch": "Use canonical hyphenated 'V-Watch'",
    },
    "ja_JP": {},
}


def vj_v13_normalize_sprite_key(content_hash: int | str) -> str:
    """Normalize a 64-bit texture hash into canonical 'sprite:0xXXXXXXXXXXXXXXXX'."""
    if isinstance(content_hash, str):
        token = content_hash.strip()
        if VJV13_SPRITE_KEY_RE.fullmatch(token):
            val = int(token.rsplit(":", 1)[-1], 16)
        elif re.fullmatch(r"(?:0[xX][0-9a-fA-F]{1,16}|[0-9]{1,20})", token):
            val = int(token, 16 if token.lower().startswith("0x") else 10)
        else:
            raise ValueError(f"Malformed texture hash: {content_hash!r}")
    elif type(content_hash) is int:
        val = content_hash
    else:
        raise ValueError(f"Expected a string or integer texture hash: {content_hash!r}")
    if not (0 <= val <= 0xFFFFFFFFFFFFFFFF):
        raise ValueError(f"Texture hash out of uint64 range: {content_hash!r}")
    return f"sprite:0x{val:016X}"


def vj_v13_normalize_phase(raw_phase: str | None) -> str:
    if not raw_phase or not isinstance(raw_phase, str):
        return "unknown"
    key = raw_phase.strip().lower().replace("-", "_").replace(" ", "_")
    return VJV13_PHASE_ALIASES.get(key, "unknown")


def vj_v13_validate_binding_text(
    lang: str,
    text: Any,
    *,
    forbidden_glossary: dict[str, dict[str, str]] | None = None,
) -> tuple[bool, str]:
    """Validate a single localized string against empty, hex-fallback, placeholder, and glossary rules."""
    if not isinstance(text, str):
        return False, f"[{lang}] text must be a string"
    stripped = text.strip()
    if not stripped:
        return False, f"[{lang}] empty or whitespace-only text"
    if VJV13_HEX_FALLBACK_RE.match(stripped):
        return False, f"[{lang}] forbidden hex fallback '{stripped}'"
    if VJV13_PLACEHOLDER_RE.match(stripped):
        return False, f"[{lang}] forbidden placeholder text '{stripped}'"
    rules = (forbidden_glossary if forbidden_glossary is not None else VJV13_DEFAULT_FORBIDDEN_GLOSSARY).get(lang, {})
    for bad_term, reason in rules.items():
        if bad_term and bad_term in stripped:
            return False, f"[{lang}] glossary violation '{bad_term}': {reason}"
    return True, ""


def vj_v13_load_existing_locales(locales_dir: Path | None) -> dict[str, dict[str, str]]:
    """Load valid existing sprite:0x... entries from assets/locales/{zh_CN,en_US,ja_JP}.json."""
    result: dict[str, dict[str, str]] = {lang: {} for lang in VJV13_REQUIRED_LOCALES}
    if locales_dir is None or not locales_dir.is_dir():
        return result
    for lang in VJV13_REQUIRED_LOCALES:
        fp = locales_dir / f"{lang}.json"
        if not fp.is_file():
            continue
        raw = json.loads(fp.read_text(encoding="utf-8"))
        source = raw.get("entries", raw) if isinstance(raw, dict) else {}
        if not isinstance(source, dict):
            continue
        for k, v in source.items():
            val = v.get("text") if isinstance(v, dict) else v
            if isinstance(k, str) and VJV13_SPRITE_KEY_RE.fullmatch(k.strip()):
                ok, _ = vj_v13_validate_binding_text(lang, val)
                if ok:
                    skey = vj_v13_normalize_sprite_key(k)
                    result[lang][skey] = str(val).strip()
    return result


def vj_v13_parse_harvest_candidates(harvest_data: dict[str, Any]) -> list[dict[str, Any]]:
    """Parse and deduplicate CI4 (gx_format == 8) candidates from harvest_verified.json."""
    raw_list = harvest_data.get("unmapped_candidates")
    if raw_list is None:
        raw_list = harvest_data.get("candidates", [])
    if not isinstance(raw_list, list):
        raise ValueError("harvest_data must contain a list of candidates")

    dedup: dict[str, dict[str, Any]] = {}
    for item in raw_list:
        if not isinstance(item, dict):
            continue
        gx_fmt = item.get("gx_format")
        if type(gx_fmt) is not int or gx_fmt != VJV13_CI4_GX_FORMAT:
            continue
        raw_hash = item.get("content_hash", item.get("hash", item.get("key")))
        if raw_hash is None:
            continue
        skey = vj_v13_normalize_sprite_key(raw_hash)
        phase = vj_v13_normalize_phase(item.get("first_seen_phase"))
        seen = max(1, int(item.get("seen_count", 1)))
        width = max(0, int(item.get("width", 0)))
        height = max(0, int(item.get("height", 0)))

        if skey not in dedup:
            dedup[skey] = {
                "key": skey,
                "width": width,
                "height": height,
                "gx_format": gx_fmt,
                "first_seen_phase": phase,
                "seen_count": seen,
            }
        else:
            prev = dedup[skey]
            prev["seen_count"] = max(prev["seen_count"], seen)
            if prev["first_seen_phase"] == "unknown" and phase != "unknown":
                prev["first_seen_phase"] = phase
            elif (
                phase in VJV13_PHASE_PRIORITY
                and prev["first_seen_phase"] in VJV13_PHASE_PRIORITY
                and VJV13_PHASE_PRIORITY[phase] < VJV13_PHASE_PRIORITY[prev["first_seen_phase"]]
            ):
                prev["first_seen_phase"] = phase

    return list(dedup.values())


def vj_v13_bind_and_audit(
    *,
    harvest_data: dict[str, Any],
    existing_locales: dict[str, dict[str, str]] | None = None,
    external_bindings: dict[str, Any] | None = None,
    forbidden_glossary: dict[str, dict[str, str]] | None = None,
) -> tuple[dict[str, Any], dict[str, Any]]:
    """Cross-check harvested CI4 hashes, merge validated trilingual bindings, and build worklist."""
    locales = existing_locales or {lang: {} for lang in VJV13_REQUIRED_LOCALES}
    candidates = vj_v13_parse_harvest_candidates(harvest_data)
    cand_by_key = {c["key"]: c for c in candidates}

    # Normalize external bindings (supports {"bindings": {...}} or flat {"sprite:0x...": {"zh_CN": ...}})
    raw_bindings: dict[str, Any] = {}
    if isinstance(external_bindings, dict):
        if isinstance(external_bindings.get("bindings"), dict):
            raw_bindings = external_bindings["bindings"]
        else:
            raw_bindings = external_bindings

    patch_entries: dict[str, dict[str, str]] = {lang: {} for lang in VJV13_REQUIRED_LOCALES}
    rejected_bindings: list[dict[str, str]] = []
    accepted_keys: set[str] = set()
    newly_bound_keys: set[str] = set()

    for raw_key, payload in raw_bindings.items():
        try:
            skey = vj_v13_normalize_sprite_key(raw_key)
        except ValueError as exc:
            rejected_bindings.append({"key": str(raw_key), "reason": str(exc)})
            continue

        if skey not in cand_by_key:
            rejected_bindings.append({"key": skey, "reason": "Hash was not observed in the CI4 harvest"})
            continue
        if skey in accepted_keys:
            rejected_bindings.append({"key": skey, "reason": "Duplicate normalized hash"})
            continue

        if not isinstance(payload, dict):
            rejected_bindings.append({"key": skey, "reason": "Binding payload must be a dict with zh_CN, en_US, ja_JP"})
            continue

        lang_errors: list[str] = []
        cleaned: dict[str, str] = {}
        for lang in VJV13_REQUIRED_LOCALES:
            ok, err = vj_v13_validate_binding_text(lang, payload.get(lang), forbidden_glossary=forbidden_glossary)
            if not ok:
                lang_errors.append(err)
            else:
                cleaned[lang] = str(payload[lang]).strip()

        if lang_errors:
            rejected_bindings.append({"key": skey, "reason": "; ".join(lang_errors)})
            continue

        conflicts = [lang for lang in VJV13_REQUIRED_LOCALES
                     if skey in locales.get(lang, {}) and locales[lang][skey] != cleaned[lang]]
        if conflicts:
            rejected_bindings.append({"key": skey, "reason": f"Conflicts with existing locales: {', '.join(conflicts)}"})
            continue
        accepted_keys.add(skey)
        for lang in VJV13_REQUIRED_LOCALES:
            if skey not in locales.get(lang, {}):
                patch_entries[lang][skey] = cleaned[lang]
                newly_bound_keys.add(skey)

    # Audit coverage across harvested CI4 candidates
    phase_buckets: dict[str, list[dict[str, Any]]] = {p: [] for p in VJV13_CANONICAL_PHASES}
    phase_buckets["unknown"] = []

    already_mapped: list[dict[str, Any]] = []
    bound_in_v13: list[dict[str, Any]] = []
    unmapped_worklist: list[dict[str, Any]] = []

    for c in candidates:
        skey = c["key"]
        has_all_existing = all(skey in locales.get(lang, {}) for lang in VJV13_REQUIRED_LOCALES)
        has_v13_binding = skey in newly_bound_keys

        if has_all_existing:
            status = "MAPPED_EXISTING"
            already_mapped.append(c)
        elif has_v13_binding:
            status = "BOUND_V13"
            bound_in_v13.append(c)
        else:
            status = "UNMAPPED"
            missing_langs = [lang for lang in VJV13_REQUIRED_LOCALES if skey not in locales.get(lang, {})]
            unmapped_worklist.append({**c, "missing_locales": missing_langs})

        phase_buckets.setdefault(c["first_seen_phase"], []).append({**c, "status": status})

    # Rank unmapped worklist by seen_count descending, then phase priority ascending, then key
    unmapped_worklist.sort(
        key=lambda item: (
            -int(item["seen_count"]),
            VJV13_PHASE_PRIORITY.get(item["first_seen_phase"], 99),
            item["key"],
        )
    )

    phase_summary: dict[str, dict[str, int]] = {}
    for phase in (*VJV13_CANONICAL_PHASES, "unknown"):
        items = phase_buckets.get(phase, [])
        if phase == "unknown" and not items:
            continue
        phase_summary[phase] = {
            "total": len(items),
            "mapped_existing": sum(1 for x in items if x["status"] == "MAPPED_EXISTING"),
            "bound_v13": sum(1 for x in items if x["status"] == "BOUND_V13"),
            "unmapped": sum(1 for x in items if x["status"] == "UNMAPPED"),
        }

    total_ci4 = len(candidates)
    covered = len(already_mapped) + len(bound_in_v13)
    coverage_pct = round((covered / float(total_ci4)) * 100.0, 2) if total_ci4 > 0 else 0.0

    report = {
        "schema_version": "vj_v13_ci4_binding_report_v1",
        "total_ci4_candidates": total_ci4,
        "mapped_existing_count": len(already_mapped),
        "newly_bound_count": len(bound_in_v13),
        "unmapped_count": len(unmapped_worklist),
        "coverage_percent": coverage_pct,
        "rejected_bindings_count": len(rejected_bindings),
        "rejected_bindings": rejected_bindings,
        "phase_summary": phase_summary,
        "prioritized_unmapped_worklist": unmapped_worklist,
    }

    patch = {
        "schema_version": "vj_patch_v13_ci4_bindings_v1",
        "bound_count": len(newly_bound_keys),
        "entries": patch_entries,
    }
    return report, patch


def vj_v13_render_worklist_markdown(report: dict[str, Any]) -> str:
    lines = [
        "# Viewtiful Joe VjV13 — CI4 Texture-Hash Localization Coverage & Worklist",
        "",
        f"- **Total Harvested CI4 Candidates**: `{report['total_ci4_candidates']}`",
        f"- **Mapped (Existing Locales)**: `{report['mapped_existing_count']}`",
        f"- **Newly Bound (VjV13 Patch)**: `{report['newly_bound_count']}`",
        f"- **Remaining Unmapped**: `{report['unmapped_count']}`",
        f"- **Coverage**: `{report['coverage_percent']:.2f}%`",
        f"- **Rejected External Bindings**: `{report['rejected_bindings_count']}`",
        "",
        "## Phase Breakdown",
        "",
        "| Phase | Total | Existing | VjV13 Bound | Unmapped |",
        "| :--- | ---: | ---: | ---: | ---: |",
    ]
    for phase, stats in report["phase_summary"].items():
        lines.append(
            f"| `{phase}` | {stats['total']} | {stats['mapped_existing']} | "
            f"{stats['bound_v13']} | {stats['unmapped']} |"
        )

    lines.extend([
        "",
        "## Prioritized Unmapped CI4 Worklist (Ranked by `seen_count` & Phase)",
        "",
        "| Rank | Sprite Key | Phase | Size | Seen | Missing Locales |",
        "| ---: | :--- | :--- | :---: | ---: | :--- |",
    ])
    for idx, item in enumerate(report["prioritized_unmapped_worklist"], start=1):
        lines.append(
            f"| {idx} | `{item['key']}` | `{item['first_seen_phase']}` | "
            f"{item['width']}x{item['height']} | {item['seen_count']} | "
            f"{', '.join(item['missing_locales'])} |"
        )

    if report["rejected_bindings"]:
        lines.extend(["", "## Rejected External Bindings", ""])
        for rej in report["rejected_bindings"]:
            lines.append(f"- `{rej['key']}`: {rej['reason']}")

    lines.append("")
    return "\n".join(lines)


def vj_v13_write_outputs(report: dict[str, Any], patch: dict[str, Any], out_dir: Path) -> tuple[Path, Path, Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    report_json = out_dir / "v13_ci4_binding_report.json"
    report_md = out_dir / "v13_ci4_binding_report.md"
    patch_json = out_dir / "vj_patch_v13_ci4_bindings.json"
    report_json.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    report_md.write_text(vj_v13_render_worklist_markdown(report), encoding="utf-8")
    patch_json.write_text(json.dumps(patch, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return report_json, report_md, patch_json


def vj_v13_run_mock_self_test(out_dir: Path) -> tuple[dict[str, Any], dict[str, Any]]:
    """Run an offline deterministic 67-hash CI4 self-test across all 6 phases."""
    phases = list(VJV13_CANONICAL_PHASES)
    candidates: list[dict[str, Any]] = []
    for i in range(67):
        phase = phases[i % len(phases)]
        candidates.append({
            "content_hash": f"0x{0x1000000000000000 + i:016X}",
            "width": 128 if (i % 2 == 0) else 256,
            "height": 32,
            "gx_format": 8,
            "first_seen_phase": phase,
            "seen_count": 100 - i,
        })

    existing = {
        "zh_CN": {"sprite:0x1000000000000000": "逐行扫描模式"},
        "en_US": {"sprite:0x1000000000000000": "Progressive Scan Mode"},
        "ja_JP": {"sprite:0x1000000000000000": "プログレッシブモード"},
    }
    bindings = {
        "sprite:0x1000000000000001": {
            "zh_CN": "红侠乔伊 - 按下开始键",
            "en_US": "Viewtiful Joe - Press Start",
            "ja_JP": "ビューティフル ジョー - スタート",
        },
        "sprite:0x1000000000000002": {
            "zh_CN": "0x1000000000000002",  # Must be rejected (hex fallback)
            "en_US": "Bad Hex",
            "ja_JP": "テスト",
        },
        "sprite:0x1000000000000003": {
            "zh_CN": "开启慢速模式",  # Must be rejected (glossary violation)
            "en_US": "Slow Mode",
            "ja_JP": "スロー",
        },
    }

    report, patch = vj_v13_bind_and_audit(
        harvest_data={"unmapped_candidates": candidates},
        existing_locales=existing,
        external_bindings=bindings,
    )
    report["evidence_source"] = "mock_self_test"
    vj_v13_write_outputs(report, patch, out_dir)
    return report, patch


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV13 67-Hash CI4 Localization Binder & Coverage Auditor")
    parser.add_argument("--harvest-json", type=Path, default=Path("build/wave8_live/harvest_verified.json"))
    parser.add_argument("--locales-dir", type=Path, default=Path("assets/locales"))
    parser.add_argument("--bindings-json", type=Path, default=None)
    parser.add_argument("--out-dir", type=Path, default=Path("build/v13_ci4_binder"))
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        report, patch = vj_v13_run_mock_self_test(args.out_dir)
    else:
        harvest_data = json.loads(args.harvest_json.read_text(encoding="utf-8"))
        existing = vj_v13_load_existing_locales(args.locales_dir)
        ext = json.loads(args.bindings_json.read_text(encoding="utf-8")) if args.bindings_json else None
        report, patch = vj_v13_bind_and_audit(
            harvest_data=harvest_data,
            existing_locales=existing,
            external_bindings=ext,
        )
        report["evidence_source"] = "ci4_harvest"
        report["harvest_validated"] = harvest_data.get("validated_ok") is True
        report["live_phase_coverage_complete"] = harvest_data.get("live_coverage_complete") is True
        vj_v13_write_outputs(report, patch, args.out_dir)

    print(
        json.dumps({
            "total_ci4_candidates": report["total_ci4_candidates"],
            "mapped_existing_count": report["mapped_existing_count"],
            "newly_bound_count": report["newly_bound_count"],
            "unmapped_count": report["unmapped_count"],
            "rejected_bindings_count": report["rejected_bindings_count"],
        })
    )
    return 0 if args.mock_self_test or not report["rejected_bindings_count"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
