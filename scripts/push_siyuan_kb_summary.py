#!/usr/bin/env python3
"""
Non-destructive SiYuan Knowledge Base sync script for Viewtiful Joe WinPort summary.
Creates a child document under the historical NGC porting index (20261115072023-m4s9fl5)
or appends a dated link without overwriting any existing KB entries (AGENTS.md §3).
"""
from __future__ import annotations

import json
import os
import sys
import urllib.error
import urllib.request
from pathlib import Path

PARENT_BLOCK_ID = "20261115072023-m4s9fl5"
DEFAULT_API = "http://127.0.0.1:6806"
SUMMARY_MD = Path(__file__).resolve().parent.parent / "docs" / "SIYUAN_KB_VIEWTIFUL_JOE_SUMMARY.md"


def api_post(base_url: str, token: str, endpoint: str, payload: dict) -> dict:
    url = base_url.rstrip("/") + endpoint
    data = json.dumps(payload, ensure_ascii=False).encode("utf-8")
    headers = {"Content-Type": "application/json"}
    if token:
        headers["Authorization"] = f"Token {token}"
    req = urllib.request.Request(url, data=data, headers=headers, method="POST")
    with urllib.request.urlopen(req, timeout=8) as resp:
        return json.loads(resp.read().decode("utf-8"))


def main() -> int:
    base_url = os.environ.get("SIYUAN_API_URL", DEFAULT_API)
    token = os.environ.get("SIYUAN_API_TOKEN", "")
    if not SUMMARY_MD.is_file():
        print(f"ERROR: Missing summary markdown: {SUMMARY_MD}", file=sys.stderr)
        return 1

    try:
        ver = api_post(base_url, token, "/api/system/version", {})
        print(f"[siyuan] Connected to SiYuan {ver.get('data')}")
    except Exception as exc:
        print(f"[siyuan] Local SiYuan service is offline at {base_url}: {exc}", file=sys.stderr)
        print("Start SiYuan Note locally, then re-run: python scripts/push_siyuan_kb_summary.py", file=sys.stderr)
        return 2

    info = api_post(base_url, token, "/api/block/getBlockInfo", {"id": PARENT_BLOCK_ID})
    if info.get("code") != 0 or not info.get("data"):
        print(f"ERROR: Could not locate parent index block {PARENT_BLOCK_ID}: {info}", file=sys.stderr)
        return 3

    box_id = info["data"]["box"]
    parent_path = info["data"]["path"].rstrip(".sy")
    child_path = f"{parent_path}/Viewtiful Joe (GVFJ08) NGC WinPort 经验总结"
    markdown = SUMMARY_MD.read_text(encoding="utf-8")

    res = api_post(
        base_url,
        token,
        "/api/filetree/createDocWithMd",
        {
            "notebook": box_id,
            "path": child_path,
            "markdown": markdown,
        },
    )
    if res.get("code") != 0:
        print(f"ERROR: Failed to create SiYuan child doc: {res}", file=sys.stderr)
        return 4

    new_doc_id = res.get("data")
    print(f"[siyuan] SUCCESS: Created child summary doc id={new_doc_id} under parent={PARENT_BLOCK_ID}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
