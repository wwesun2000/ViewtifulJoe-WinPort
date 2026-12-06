#!/usr/bin/env python3
"""
Live MCP *mes.eff Texture Hash Harvester & Locale Mapping Generator (VjV11).

Pure Python 3.11+ standard library only.
  - Supports --mock-self-test (offline CI without ISO) and live --port-exe / --iso --mcp-stdio mode.
  - Scans FST /core/*mes.eff metadata and unmapped texture hash candidates.
  - Emits sanitized, zero-copyright sprite:0x<16HEX> mapping templates for assets/locales/zh_CN.json.
  - Strictly validates that every generated entry has non-empty translated text differing from its hex key.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any

VJV11_SPRITE_KEY_RE = re.compile(r"^sprite:0x[0-9A-F]{16}$")
VJV11_HEX_TEXT_RE = re.compile(r"^(?:sprite:)?0[xX][0-9A-Fa-f]+$")


def vj_v11_format_sprite_key(content_hash: int | str) -> str:
    if isinstance(content_hash, str):
        s = content_hash.strip()
        if s.lower().startswith("sprite:"):
            s = s[7:]
        val = int(s, 16) if s.lower().startswith("0x") else int(s, 10)
    else:
        val = int(content_hash)
    return f"sprite:0x{val & 0xFFFFFFFFFFFFFFFF:016X}"


def vj_v11_validate_mapping_entries(mapping: dict[str, str]) -> tuple[bool, list[str]]:
    errors: list[str] = []
    for key, val in mapping.items():
        if not VJV11_SPRITE_KEY_RE.match(key):
            errors.append(f"Invalid sprite key format: '{key}'")
            continue
        if not isinstance(val, str) or not val.strip():
            errors.append(f"Empty translation for '{key}'")
            continue
        if val.strip() == key or VJV11_HEX_TEXT_RE.match(val.strip()):
            errors.append(f"Forbidden hex-key fallback text '{val}' for '{key}'")
    return (len(errors) == 0), errors


def vj_v11_build_locale_template(
    fst_entries: list[str],
    candidates: list[dict[str, Any]],
    existing_translations: dict[str, str] | None = None,
) -> dict[str, Any]:
    existing = existing_translations or {}
    mes_files = sorted({p for p in fst_entries if "mes.eff" in p.lower()})

    entries: dict[str, str] = {}
    untranslated_keys: list[str] = []
    metadata: list[dict[str, Any]] = []
    for c in candidates:
        skey = vj_v11_format_sprite_key(c["content_hash"])
        w = int(c.get("width", 0))
        h = int(c.get("height", 0))
        fmt = int(c.get("gx_format", 0))
        label = str(c.get("translated_text") or existing.get(skey) or "").strip()
        metadata.append({"key": skey, "width": w, "height": h, "gx_format": fmt})
        if label and not VJV11_HEX_TEXT_RE.match(label) and label != skey:
            entries[skey] = label
        else:
            untranslated_keys.append(skey)

    valid, errs = vj_v11_validate_mapping_entries(entries)
    return {
        "schema_version": "11.0",
        "mes_eff_files": mes_files,
        "validated_entries_ok": valid,
        "validation_errors": errs,
        "entries": entries,
        "untranslated_candidates": sorted(set(untranslated_keys)),
        "candidate_metadata": metadata,
    }


def _mcp_query_live(port_exe: Path, iso_path: Path | None) -> tuple[list[str], list[dict[str, Any]]]:
    proc = subprocess.Popen(
        [str(port_exe), "--mcp-stdio"],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
        bufsize=1,
    )
    req_id = 1

    def req(method: str, params: dict[str, Any]) -> dict[str, Any]:
        nonlocal req_id
        assert proc.stdin is not None and proc.stdout is not None
        payload = {"jsonrpc": "2.0", "id": req_id, "method": method, "params": params}
        req_id += 1
        proc.stdin.write(json.dumps(payload) + "\n")
        proc.stdin.flush()
        line = proc.stdout.readline()
        return json.loads(line) if line else {}

    try:
        req("initialize", {"protocolVersion": "2024-11-05", "capabilities": {}, "clientInfo": {"name": "vj_v11_mes_harvester", "version": "11.0"}})
        boot_args: dict[str, Any] = {}
        if iso_path is not None:
            boot_args["iso_path"] = str(iso_path)
        req("tools/call", {"name": "boot", "arguments": boot_args})
        fst_resp = req("tools/call", {"name": "fst_list", "arguments": {"prefix": "/core/"}})
        l10n_resp = req("tools/call", {"name": "l10n_diag", "arguments": {}})
        fst_text = fst_resp.get("result", {}).get("content", [{}])[0].get("text", "{}")
        l10n_text = l10n_resp.get("result", {}).get("content", [{}])[0].get("text", "{}")
        fst_data = json.loads(fst_text) if fst_text.strip().startswith("{") else {}
        l10n_data = json.loads(l10n_text) if l10n_text.strip().startswith("{") else {}
        return list(fst_data.get("files", [])), list(l10n_data.get("unmapped_candidates", []))
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=3)
        except Exception:
            proc.kill()


def vj_v11_run_mock_self_test() -> int:
    fst = ["/core/jp_mes.eff", "/core/tut_mes.eff", "/core/bgm.adx"]
    cands = [
        {"content_hash": 0x0123456789ABCDEF, "width": 128, "height": 24, "gx_format": 8, "translated_text": "按 START 键开始"},
        {"content_hash": "0xFEDCBA9876543210", "width": 96, "height": 24, "gx_format": 8, "translated_text": "0xFEDCBA9876543210"},
    ]
    res = vj_v11_build_locale_template(fst, cands)
    if not res["validated_entries_ok"] or len(res["mes_eff_files"]) != 2:
        print(f"[FAIL] Unexpected harvester result: {res}", file=sys.stderr)
        return 1
    if "sprite:0x0123456789ABCDEF" not in res["entries"]:
        print("[FAIL] Valid translated entry missing", file=sys.stderr)
        return 1
    if "sprite:0xFEDCBA9876543210" in res["entries"] or "sprite:0xFEDCBA9876543210" not in res["untranslated_candidates"]:
        print("[FAIL] Hex-key fallback was not rejected into untranslated_candidates", file=sys.stderr)
        return 1
    print("[PASS] vj_v11_mes_hash_harvester --mock-self-test (FST scan + hex-fallback guard OK)")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="VjV11 Live MCP *mes.eff Texture Hash Harvester")
    parser.add_argument("--candidates-json", type=Path, default=None)
    parser.add_argument("--port-exe", type=Path, default=None)
    parser.add_argument("--iso", type=Path, default=None)
    parser.add_argument("--out", type=Path, default=None)
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        return vj_v11_run_mock_self_test()

    fst_entries: list[str] = []
    candidates: list[dict[str, Any]] = []
    if args.candidates_json and args.candidates_json.is_file():
        data = json.loads(args.candidates_json.read_text(encoding="utf-8"))
        fst_entries = list(data.get("fst_entries", []))
        candidates = list(data.get("candidates", []))
    elif args.port_exe is not None:
        fst_entries, candidates = _mcp_query_live(args.port_exe, args.iso)

    result = vj_v11_build_locale_template(fst_entries, candidates)
    payload = json.dumps(result, indent=2, ensure_ascii=False) + "\n"
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(payload, encoding="utf-8")
    print(payload)
    return 0 if result["validated_entries_ok"] else 2


if __name__ == "__main__":
    raise SystemExit(main())
