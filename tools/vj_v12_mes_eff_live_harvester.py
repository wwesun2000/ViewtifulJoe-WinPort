#!/usr/bin/env python3
"""
VjV12 Multi-Phase /core/*mes.eff CI4 TPL Hash Harvester & Binding Generator.

Pure Python 3.11+ standard library only. Zero copyrighted assets.
  - Drives --mcp-stdio across 6 game phases (Boot/ProgScan, Title, Stage 1
    Theater, Forest Street, Interactive Tutorial, Combat HUD), polling l10n_diag
    after each phase to accumulate all unmapped_candidates (content_hash, width,
    height, gx_format, seen_count, first_seen_phase).
  - Cross-references harvested candidates against existing assets/locales/
    {zh_CN,en_US,ja_JP}.json sprite entries.
  - Emits a clean, zero-copyright patch template
    (vj_patch_v12_mes_harvest_template.json) + coverage stats
    (mapped_count, unmapped_count, mes_eff_files_count).
  - Strictly rejects any "0x..." / "sprite:0x..." fallback text.
"""
from __future__ import annotations

import argparse
import json
import re
import tempfile
from pathlib import Path
from typing import Any

from vj_mcp_regression import McpStdioClient
from vj_v12_vwatch_unlock_driver import (
    VjV12McpClientProtocol,
    _VjV12MockMcpClient,
    vj_v12_boot,
    vj_v12_enter_stage1,
    vj_v12_step,
)

VJV12_SPRITE_KEY_RE = re.compile(r"^(?:sprite:)?0x[0-9a-f]{16}$", re.IGNORECASE)
VJV12_HEX_FALLBACK_RE = re.compile(r"^(?:sprite:)?0x", re.IGNORECASE)
# GVFJ08 revision 0 FST. The previous 34 count came from a truncated listing.
VJV12_EXPECTED_MES_EFF_COUNT = 128

VJV12_HARVEST_PHASES = {
    "boot_and_progscan", "title_screen", "stage1_theater",
    "forest_street", "interactive_tutorial", "combat_hud",
}


def vj_v12_format_sprite_key(content_hash: int | str) -> str:
    if isinstance(content_hash, str):
        s = content_hash.strip()
        if s.lower().startswith("sprite:"):
            s = s[7:]
        val = int(s, 16) if s.lower().startswith("0x") else int(s, 10)
    else:
        val = int(content_hash)
    if not 0 <= val <= 0xFFFFFFFFFFFFFFFF:
        raise ValueError(f"Texture hash out of uint64 range: {content_hash!r}")
    return f"sprite:0x{val:016X}"


def vj_v12_is_forbidden_hex_text(text: str) -> bool:
    s = text.strip()
    return (not s) or bool(VJV12_HEX_FALLBACK_RE.match(s))


def vj_v12_load_existing_locales(locales_dir: Path | None) -> dict[str, dict[str, str]]:
    result: dict[str, dict[str, str]] = {"zh_CN": {}, "en_US": {}, "ja_JP": {}}
    if locales_dir is None or not locales_dir.is_dir():
        return result
    for lang in ("zh_CN", "en_US", "ja_JP"):
        fp = locales_dir / f"{lang}.json"
        if not fp.is_file():
            continue
        raw = json.loads(fp.read_text(encoding="utf-8"))
        source = raw.get("entries", raw) if isinstance(raw, dict) else {}
        if isinstance(source, dict):
            for k, v in source.items():
                value = v.get("text") if isinstance(v, dict) else v
                if (isinstance(k, str) and VJV12_SPRITE_KEY_RE.fullmatch(k)
                        and isinstance(value, str) and not vj_v12_is_forbidden_hex_text(value)):
                    key = vj_v12_format_sprite_key(k)
                    if key not in result[lang] or k.lower().startswith("0x"):
                        result[lang][key] = value.strip()
    return result


def vj_v12_harvest_multiphase_live(
    client: VjV12McpClientProtocol,
    *,
    iso_path: Path | None = None,
    observed_phases: list[str] | None = None,
) -> tuple[list[str], list[dict[str, Any]]]:
    vj_v12_boot(client, iso_path)
    fst_data = client.call_tool("fst_list", {"filter": "mes.eff", "limit": 512})
    fst_files = fst_data["files"]

    accumulated: dict[str, dict[str, Any]] = {}
    def observe(phase_name: str) -> None:
        l10n = client.call_tool("l10n_diag")
        if observed_phases is not None:
            observed_phases.append(phase_name)
        for cand in l10n["unmapped_candidates"]:
            if cand["gx_format"] != 8:
                continue
            skey = vj_v12_format_sprite_key(cand["content_hash"])
            seen = int(cand["seen_count"])
            if skey not in accumulated:
                accumulated[skey] = {**cand, "content_hash": skey, "first_seen_phase": phase_name}
            else:
                # MCP snapshots are cumulative since boot.
                accumulated[skey]["seen_count"] = max(accumulated[skey]["seen_count"], seen)

    vj_v12_step(client, 12, 300_000)
    observe("boot_and_progscan")
    vj_v12_enter_stage1(client, observe)
    return fst_files, list(accumulated.values())


def vj_v12_build_harvest_report(
    fst_entries: list[str],
    candidates: list[dict[str, Any]],
    existing_locales: dict[str, dict[str, str]] | None = None,
    *,
    expected_count: int = VJV12_EXPECTED_MES_EFF_COUNT,
) -> dict[str, Any]:
    locales = existing_locales or {"zh_CN": {}, "en_US": {}, "ja_JP": {}}
    mes_files = sorted({p for p in fst_entries if p.lower().startswith("/core/") and p.lower().endswith("mes.eff")})

    dedup: dict[str, dict[str, Any]] = {}
    for c in candidates:
        if c.get("gx_format", 8) != 8:
            continue
        skey = vj_v12_format_sprite_key(c.get("content_hash", c.get("key")))
        seen = max(1, int(c.get("seen_count", 1)))
        if skey not in dedup:
            dedup[skey] = {
                "key": skey,
                "width": int(c.get("width", 0)),
                "height": int(c.get("height", 0)),
                "gx_format": int(c.get("gx_format", 8)),
                "seen_count": seen,
                "first_seen_phase": str(c.get("first_seen_phase") or "unknown"),
                "translated_text": str(c.get("translated_text") or "").strip(),
            }
        else:
            dedup[skey]["seen_count"] = max(dedup[skey]["seen_count"], seen)

    mapped_entries: dict[str, dict[str, str]] = {"zh_CN": {}, "en_US": {}, "ja_JP": {}}
    unmapped_candidates: list[dict[str, Any]] = []
    rejected_hex_fallbacks: list[str] = []

    for skey in sorted(dedup.keys()):
        meta = dedup[skey]
        zh = locales.get("zh_CN", {}).get(skey, "").strip()
        en = locales.get("en_US", {}).get(skey, "").strip()
        ja = locales.get("ja_JP", {}).get(skey, "").strip()
        candidate_text = meta["translated_text"]

        if candidate_text and vj_v12_is_forbidden_hex_text(candidate_text):
            rejected_hex_fallbacks.append(skey)
            candidate_text = ""

        if not zh and candidate_text:
            zh = candidate_text

        if zh and not vj_v12_is_forbidden_hex_text(zh):
            mapped_entries["zh_CN"][skey] = zh
            if en and not vj_v12_is_forbidden_hex_text(en):
                mapped_entries["en_US"][skey] = en
            if ja and not vj_v12_is_forbidden_hex_text(ja):
                mapped_entries["ja_JP"][skey] = ja
        else:
            unmapped_candidates.append(
                {
                    "key": skey,
                    "width": meta["width"],
                    "height": meta["height"],
                    "gx_format": meta["gx_format"],
                    "seen_count": meta["seen_count"],
                    "first_seen_phase": meta["first_seen_phase"],
                }
            )

    mapped_count = len(mapped_entries["zh_CN"])
    unmapped_count = len(unmapped_candidates)
    return {
        "schema_version": "12.0",
        "mes_eff_files_count": len(mes_files),
        "mes_eff_expected_count": expected_count,
        "mes_eff_files": mes_files,
        "mapped_count": mapped_count,
        "unmapped_count": unmapped_count,
        "rejected_hex_fallbacks": sorted(set(rejected_hex_fallbacks)),
        "entries": mapped_entries,
        "unmapped_candidates": unmapped_candidates,
        "validated_ok": len(mes_files) == expected_count,
    }


class _VjV12MockHarvesterClient(_VjV12MockMcpClient):
    def __init__(self) -> None:
        super().__init__()
        self._phase_idx = 0

    def call_tool(self, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
        if name == "fst_list":
            stems = (
                "st000", "st001", "st002", "st004", "st010", "st011", "st012",
                "st020", "st021", "st022", "st030", "st031", "st032", "st033",
                "st034", "st040", "st041", "st042", "st051", "st052", "st053",
                "st054", "st055", "st060", "st061", "st062", "st063", "st064",
                "st065", "st080", "st081", "st082", "st600", "st601",
            )
            return {"files": [f"/core/{s}mes.eff" for s in stems]}
        if name == "l10n_diag":
            self._phase_idx += 1
            if self._phase_idx == 1:
                return {
                    "unmapped_candidates": [
                        {"content_hash": 0x1122334455667788, "width": 128, "height": 24, "gx_format": 8, "seen_count": 3},
                    ]
                }
            if self._phase_idx == 4:
                return {
                    "unmapped_candidates": [
                        {"content_hash": 0x1122334455667788, "width": 128, "height": 24, "gx_format": 8, "seen_count": 5},
                        {"content_hash": "0xAABBCCDDEEFF0011", "width": 96, "height": 24, "gx_format": 8, "seen_count": 4, "translated_text": "0xAABBCCDDEEFF0011"},
                    ]
                }
            if self._phase_idx == 7:
                return {
                    "unmapped_candidates": [
                        {"content_hash": 0x9988776655443322, "width": 160, "height": 32, "gx_format": 8, "seen_count": 5, "translated_text": "变身启动！"},
                    ]
                }
            return {"unmapped_candidates": []}
        return super().call_tool(name, arguments)


def vj_v12_run_mock_self_test(out_dir: Path | None = None) -> tuple[int, dict[str, Any]]:
    client = _VjV12MockHarvesterClient()
    fst, cands = vj_v12_harvest_multiphase_live(client)
    existing = {
        "zh_CN": {"sprite:0x1122334455667788": "逐行扫描模式"},
        "en_US": {"sprite:0x1122334455667788": "Progressive Scan Mode"},
        "ja_JP": {"sprite:0x1122334455667788": "プログレッシブモード"},
    }
    report = vj_v12_build_harvest_report(fst, cands, existing_locales=existing, expected_count=34)
    ok = (
        report["validated_ok"]
        and report["mapped_count"] == 2
        and report["unmapped_count"] == 1
        and "sprite:0xAABBCCDDEEFF0011" in report["rejected_hex_fallbacks"]
    )
    tmp_ctx = tempfile.TemporaryDirectory() if out_dir is None else None
    try:
        target = Path(tmp_ctx.name) if tmp_ctx is not None else out_dir
        assert target is not None
        target.mkdir(parents=True, exist_ok=True)
        (target / "vj_patch_v12_mes_harvest_template.json").write_text(
            json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
        )
        return (0 if ok else 2), report
    finally:
        if tmp_ctx is not None:
            tmp_ctx.cleanup()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV12 Multi-Phase /core/*mes.eff CI4 TPL Hash Harvester")
    parser.add_argument("--candidates-json", type=Path, default=None)
    parser.add_argument("--port-exe", type=Path, default=None)
    parser.add_argument("--iso", type=Path, default=None)
    parser.add_argument("--locales-dir", type=Path, default=Path("assets/locales"))
    parser.add_argument("--out", type=Path, default=Path("build/vj_patch_v12_mes_harvest_template.json"))
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        rc, report = vj_v12_run_mock_self_test()
        print(json.dumps(report, indent=2, ensure_ascii=False))
        return rc

    observed_phases: list[str] = []
    live_error = None
    if args.candidates_json is not None and args.port_exe is None:
        raw = json.loads(args.candidates_json.read_text(encoding="utf-8"))
        fst_entries = list(raw.get("fst_entries", raw.get("mes_eff_files", [])))
        candidates = list(raw.get("candidates", raw.get("unmapped_candidates", [])))
    elif args.port_exe is not None and args.candidates_json is None:
        client = McpStdioClient(args.port_exe, [
            "--headless", "--backend", "d3d11", "--lang", "zh-CN", "--scale", "1",
            "--log-dir", str(args.out.parent / "harvester_logs"),
        ])
        try:
            fst_entries, candidates = vj_v12_harvest_multiphase_live(client, iso_path=args.iso, observed_phases=observed_phases)
        except (OSError, ValueError, RuntimeError, KeyError) as exc:
            fst_entries, candidates = [], []
            live_error = str(exc)
        finally:
            client.close()
    else:
        parser.error("Specify --mock-self-test, --candidates-json, or --port-exe")

    existing = vj_v12_load_existing_locales(args.locales_dir)
    report = vj_v12_build_harvest_report(fst_entries, candidates, existing_locales=existing)
    report["observed_phases"] = observed_phases
    if live_error:
        report["live_error"] = live_error
    report["missing_live_phases"] = sorted(VJV12_HARVEST_PHASES - set(observed_phases)) if args.candidates_json is None else []
    report["live_coverage_complete"] = bool(observed_phases) and not report["missing_live_phases"]
    if args.candidates_json is None:
        report["validated_ok"] &= report["live_coverage_complete"]
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2, ensure_ascii=False))
    return 0 if report["validated_ok"] else 2


if __name__ == "__main__":
    raise SystemExit(main())
