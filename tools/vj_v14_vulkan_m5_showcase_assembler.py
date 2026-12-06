#!/usr/bin/env python3
"""
VjV14 Vulkan M5 Showcase Strip Assembler & MANIFEST Finalizer (DEC-051).

Pure Python 3.11+ standard library only (zlib/struct, zero PIL/Pillow).
Zero copyrighted assets. Strictly static output (DEC-004).

Capabilities:
  1. Decodes up to 4 Vulkan 1.3 PNG or uncompressed 24/32-bit BMP captures
     (e.g. ProgScan zh-CN in-place, Stage 1 16:9 forest, 21:9 ultrawide, and
     V-Watch active VFX), validates visual quality (non-black ratio & bounds),
     and composes a clean 2x2 contact sheet or horizontal side-by-side strip
     PNG with aspect-preserving fit, dark border framing, and static 5x7
     bitmap header labels.
  2. Audits `media/showcase/MANIFEST.md` for DEC-051 Vulkan M5 coverage:
       - Verifies M1..M5 milestone coverage
       - Verifies at least one `SC-M5-*` Vulkan Verified entry exists
       - Verifies zero missing referenced files under `--repo-root`
       - Verifies zero copyrighted file extensions (.iso/.gcm/.dol/.rel/.wad/.rvz/.bin/.rom/.elf)
  3. Emits `v14_m5_showcase_report.{json,md}` and supports `--mock-self-test`.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import re
import sys
import tempfile
from pathlib import Path, PureWindowsPath
from typing import Any


if __package__:
    from .vj_showcase_capture import RgbImage, write_bmp24_rgb
    from .vj_v14_tracked_combat_vwatch_driver import (
        vj_v14_decode_bmp_rgb, vj_v14_decode_png_rgb, vj_v14_encode_rgb_png,
    )
else:
    from vj_showcase_capture import RgbImage, write_bmp24_rgb
    from vj_v14_tracked_combat_vwatch_driver import (
        vj_v14_decode_bmp_rgb, vj_v14_decode_png_rgb, vj_v14_encode_rgb_png,
    )

VJV14_MIN_NON_BLACK_RATIO = 0.004
VJV14_BLACK_LUMA_THRESHOLD = 8
VJV14_FORBIDDEN_EXTENSIONS: tuple[str, ...] = (
    ".iso",
    ".gcm",
    ".dol",
    ".rel",
    ".wad",
    ".rvz",
    ".bin",
    ".rom",
    ".elf",
)

# Compact 5x7 uppercase/digit/symbol bitmap font for static panel captions (DEC-004)
_FONT_5X7: dict[str, tuple[str, ...]] = {
    "A": ("01110", "10001", "10001", "11111", "10001", "10001", "10001"),
    "B": ("11110", "10001", "10001", "11110", "10001", "10001", "11110"),
    "C": ("01110", "10001", "10000", "10000", "10000", "10001", "01110"),
    "D": ("11110", "10001", "10001", "10001", "10001", "10001", "11110"),
    "E": ("11111", "10000", "10000", "11110", "10000", "10000", "11111"),
    "F": ("11111", "10000", "10000", "11110", "10000", "10000", "10000"),
    "G": ("01110", "10001", "10000", "10111", "10001", "10001", "01110"),
    "H": ("10001", "10001", "10001", "11111", "10001", "10001", "10001"),
    "I": ("01110", "00100", "00100", "00100", "00100", "00100", "01110"),
    "J": ("00111", "00010", "00010", "00010", "10010", "10010", "01100"),
    "K": ("10001", "10010", "10100", "11000", "10100", "10010", "10001"),
    "L": ("10000", "10000", "10000", "10000", "10000", "10000", "11111"),
    "M": ("10001", "11011", "10101", "10101", "10001", "10001", "10001"),
    "N": ("10001", "11001", "10101", "10011", "10001", "10001", "10001"),
    "O": ("01110", "10001", "10001", "10001", "10001", "10001", "01110"),
    "P": ("11110", "10001", "10001", "11110", "10000", "10000", "10000"),
    "Q": ("01110", "10001", "10001", "10001", "10101", "10010", "01101"),
    "R": ("11110", "10001", "10001", "11110", "10100", "10010", "10001"),
    "S": ("01111", "10000", "10000", "01110", "00001", "00001", "11110"),
    "T": ("11111", "00100", "00100", "00100", "00100", "00100", "00100"),
    "U": ("10001", "10001", "10001", "10001", "10001", "10001", "01110"),
    "V": ("10001", "10001", "10001", "10001", "10001", "01010", "00100"),
    "W": ("10001", "10001", "10001", "10101", "10101", "11011", "10001"),
    "X": ("10001", "10001", "01010", "00100", "01010", "10001", "10001"),
    "Y": ("10001", "10001", "01010", "00100", "00100", "00100", "00100"),
    "Z": ("11111", "00001", "00010", "00100", "01000", "10000", "11111"),
    "0": ("01110", "10001", "10011", "10101", "11001", "10001", "01110"),
    "1": ("00100", "01100", "00100", "00100", "00100", "00100", "01110"),
    "2": ("01110", "10001", "00001", "00110", "01000", "10000", "11111"),
    "3": ("11110", "00001", "00001", "01110", "00001", "00001", "11110"),
    "4": ("00010", "00110", "01010", "10010", "11111", "00010", "00010"),
    "5": ("11111", "10000", "11110", "00001", "00001", "10001", "01110"),
    "6": ("01110", "10000", "11110", "10001", "10001", "10001", "01110"),
    "7": ("11111", "00001", "00010", "00100", "01000", "01000", "01000"),
    "8": ("01110", "10001", "10001", "01110", "10001", "10001", "01110"),
    "9": ("01110", "10001", "10001", "01111", "00001", "00001", "01110"),
    ":": ("00000", "00100", "00100", "00000", "00100", "00100", "00000"),
    "-": ("00000", "00000", "00000", "11111", "00000", "00000", "00000"),
    ".": ("00000", "00000", "00000", "00000", "00000", "01100", "01100"),
    "/": ("00001", "00010", "00010", "00100", "01000", "01000", "10000"),
    " ": ("00000", "00000", "00000", "00000", "00000", "00000", "00000"),
}


@dataclasses.dataclass
class VjV14RgbImage:
    width: int
    height: int
    rgb: bytes
    label: str = ""
    source_path: str = ""

    @property
    def non_black_ratio(self) -> float:
        total = self.width * self.height
        if self.width <= 0 or self.height <= 0 or len(self.rgb) != total * 3:
            return 0.0
        non_black = 0
        rgb = self.rgb
        for i in range(0, len(rgb), 3):
            luma = (rgb[i] * 77 + rgb[i + 1] * 150 + rgb[i + 2] * 29) >> 8
            if luma > VJV14_BLACK_LUMA_THRESHOLD:
                non_black += 1
        return non_black / total


def vj_v14_write_png(path: Path, img: VjV14RgbImage) -> None:
    png = vj_v14_encode_rgb_png(img.width, img.height, img.rgb)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def _read_image_bytes(data: bytes, path: Path, label: str) -> VjV14RgbImage:
    try:
        if data.startswith(b"\x89PNG\r\n\x1a\n"):
            width, height, rgb = vj_v14_decode_png_rgb(data)
        elif data.startswith(b"BM"):
            width, height, rgb = vj_v14_decode_bmp_rgb(data)
        else:
            raise ValueError("Expected PNG or BMP")
    except ValueError as exc:
        raise ValueError(f"{path}: {exc}") from exc
    return VjV14RgbImage(width, height, rgb, label or path.stem, str(path))


def vj_v14_read_png(path: Path, label: str = "") -> VjV14RgbImage:
    width, height, rgb = vj_v14_decode_png_rgb(path.read_bytes())
    return VjV14RgbImage(width, height, rgb, label or path.stem, str(path))


def vj_v14_read_bmp(path: Path, label: str = "") -> VjV14RgbImage:
    width, height, rgb = vj_v14_decode_bmp_rgb(path.read_bytes())
    return VjV14RgbImage(width, height, rgb, label or path.stem, str(path))


def vj_v14_read_image(path: Path, label: str = "") -> VjV14RgbImage:
    return _read_image_bytes(path.read_bytes(), path, label)


def vj_v14_resize_rgb_fit(
    img: VjV14RgbImage,
    target_w: int,
    target_h: int,
    bg_rgb: tuple[int, int, int] = (14, 16, 22),
) -> VjV14RgbImage:
    """Aspect-preserving nearest-neighbor fit into target_w x target_h."""
    if target_w <= 0 or target_h <= 0:
        raise ValueError("Target dimensions must be positive")
    RgbImage(img.width, img.height, img.rgb)
    scale = min(target_w / float(img.width), target_h / float(img.height))
    fit_w = max(1, min(target_w, int(round(img.width * scale))))
    fit_h = max(1, min(target_h, int(round(img.height * scale))))
    off_x = (target_w - fit_w) // 2
    off_y = (target_h - fit_h) // 2

    canvas = bytearray(bytes(bg_rgb) * (target_w * target_h))
    src = img.rgb
    src_w = img.width
    src_h = img.height
    for dy in range(fit_h):
        sy = min(src_h - 1, (dy * src_h) // fit_h)
        dst_row_base = ((off_y + dy) * target_w + off_x) * 3
        src_row_base = sy * src_w * 3
        for dx in range(fit_w):
            sx = min(src_w - 1, (dx * src_w) // fit_w)
            s_idx = src_row_base + sx * 3
            d_idx = dst_row_base + dx * 3
            canvas[d_idx] = src[s_idx]
            canvas[d_idx + 1] = src[s_idx + 1]
            canvas[d_idx + 2] = src[s_idx + 2]
    return VjV14RgbImage(width=target_w, height=target_h, rgb=bytes(canvas), label=img.label, source_path=img.source_path)


def _draw_text_5x7(
    canvas: bytearray,
    canvas_w: int,
    canvas_h: int,
    x0: int,
    y0: int,
    text: str,
    color: tuple[int, int, int] = (245, 224, 96),
) -> None:
    cx = x0
    for ch in text.upper():
        glyph = _FONT_5X7.get(ch, _FONT_5X7[" "])
        for gy, row_bits in enumerate(glyph):
            py = y0 + gy
            if py < 0 or py >= canvas_h:
                continue
            for gx, bit in enumerate(row_bits):
                if bit == "1":
                    px = cx + gx
                    if 0 <= px < canvas_w:
                        idx = (py * canvas_w + px) * 3
                        canvas[idx] = color[0]
                        canvas[idx + 1] = color[1]
                        canvas[idx + 2] = color[2]
        cx += 6


def vj_v14_compose_contact_sheet(
    images: list[VjV14RgbImage],
    layout: str = "2x2",
    cell_width: int = 480,
    cell_height: int = 270,
    border_px: int = 8,
    header_px: int = 20,
) -> VjV14RgbImage:
    """Compose 1..4 images into a static 2x2 or horizontal strip PNG."""
    if not images or len(images) > 4:
        raise ValueError(f"Expected 1 to 4 images, got {len(images)}")
    if cell_width <= 0 or cell_height <= 0 or border_px < 0 or header_px < 0:
        raise ValueError("Invalid contact sheet panel dimensions")
    if layout not in ("2x2", "strip"):
        raise ValueError(f"Unsupported layout: {layout}")

    if layout == "2x2":
        cols = 2 if len(images) >= 2 else 1
        rows = 2 if len(images) >= 3 else 1
    else:
        cols = len(images)
        rows = 1

    panel_h = cell_height + header_px
    total_w = cols * cell_width + (cols + 1) * border_px
    total_h = rows * panel_h + (rows + 1) * border_px
    bg = (18, 20, 28)
    hdr_bg = (32, 36, 48)
    canvas = bytearray(bytes(bg) * (total_w * total_h))

    for idx, img in enumerate(images):
        r = idx // cols
        c = idx % cols
        px0 = border_px + c * (cell_width + border_px)
        py0 = border_px + r * (panel_h + border_px)

        # Draw static header bar
        for hy in range(header_px):
            row_start = ((py0 + hy) * total_w + px0) * 3
            canvas[row_start : row_start + cell_width * 3] = bytes(hdr_bg) * cell_width
        if header_px >= 7 and cell_width >= 12:
            caption = f"{img.label} {img.width}x{img.height}"[: (cell_width - 6) // 6]
            _draw_text_5x7(canvas, total_w, total_h, px0 + 6, py0 + (header_px - 7) // 2, caption)

        # Fit and blit panel image
        fitted = vj_v14_resize_rgb_fit(img, cell_width, cell_height)
        img_y0 = py0 + header_px
        row_bytes = cell_width * 3
        for y in range(cell_height):
            src_off = y * row_bytes
            dst_off = ((img_y0 + y) * total_w + px0) * 3
            canvas[dst_off : dst_off + row_bytes] = fitted.rgb[src_off : src_off + row_bytes]

    return VjV14RgbImage(width=total_w, height=total_h, rgb=bytes(canvas), label=f"m5_showcase_{layout}")


# ---------------------------------------------------------------------------
# MANIFEST.md parser & DEC-051 Vulkan M5 verifier
# ---------------------------------------------------------------------------

@dataclasses.dataclass
class VjV14ManifestEntry:
    entry_id: str
    milestone: str
    category: str
    status: str
    capture_method: str
    asset_path: str
    resolution_backend: str
    description: str

    @property
    def is_vulkan(self) -> bool:
        return bool(re.search(r"\bvulkan\s+1\.3(?![\d.])", self.resolution_backend, re.IGNORECASE))

    @property
    def is_verified(self) -> bool:
        return self.status.strip().lower() == "verified"


def _strip_md_code(text: str) -> str:
    t = text.strip()
    if t.startswith("`") and t.endswith("`") and len(t) >= 2:
        t = t[1:-1].strip()
    return t


def _link_target(text: str) -> str | None:
    match = re.search(r"\]\(([^)]+)\)", text)
    return match[1].strip().strip("<>") if match else None


def vj_v14_parse_manifest(manifest_path: Path) -> list[VjV14ManifestEntry]:
    text = manifest_path.read_text(encoding="utf-8")
    entries: list[VjV14ManifestEntry] = []
    current_milestone = "UNKNOWN"

    for raw_line in text.splitlines():
        line = raw_line.strip()
        if line.startswith("### Milestone "):
            m = re.search(r"Milestone\s+(\d+)", line)
            if m:
                current_milestone = f"M{m.group(1)}"
            continue
        if not line.startswith("|"):
            continue
        cols = [c.strip() for c in re.split(r"(?<!\\)\|", line[1:].removesuffix("|"), maxsplit=6)]
        if len(cols) < 6:
            continue
        first_id = _strip_md_code(cols[0])
        if not first_id.startswith("SC-"):
            continue

        # Determine milestone from ID prefix (SC-M1..SC-M5) or current heading
        m_id = re.match(r"SC-(M\d+)-", first_id)
        milestone = m_id.group(1) if m_id else current_milestone

        if len(cols) >= 7:
            category = _strip_md_code(cols[1])
            status = _strip_md_code(cols[2])
            method = _strip_md_code(cols[3])
            asset_path = _strip_md_code(cols[4])
            asset_path = _link_target(asset_path) or asset_path
            res_backend = _strip_md_code(cols[5])
            desc = cols[6].strip()
        else:
            # Compact 6-column table (e.g. Wave 7 GPU verification table)
            category = _strip_md_code(cols[1])
            status = _strip_md_code(cols[2])
            method = _strip_md_code(cols[3])
            res_backend = _strip_md_code(cols[4])
            desc = cols[5].strip()
            link = _link_target(desc) or ""
            if link and not link.startswith("media/showcase/") and not PureWindowsPath(link).anchor:
                asset_path = f"media/showcase/{link}"
            else:
                asset_path = link

        entries.append(
            VjV14ManifestEntry(
                entry_id=first_id,
                milestone=milestone,
                category=category,
                status=status,
                capture_method=method,
                asset_path=asset_path,
                resolution_backend=res_backend,
                description=desc,
            )
        )
    return entries


def vj_v14_verify_manifest(
    manifest_path: Path,
    repo_root: Path,
    ignore_missing_raw: bool = False,
) -> dict[str, Any]:
    entries = vj_v14_parse_manifest(manifest_path)
    missing_files: list[dict[str, str]] = []
    copyrighted_violations: list[dict[str, str]] = []
    milestone_verified_counts: dict[str, int] = {f"M{i}": 0 for i in range(1, 6)}
    m5_vulkan_verified: list[str] = []

    root = repo_root.resolve()
    invalid_paths: list[dict[str, str]] = []
    seen_ids: set[str] = set()
    duplicate_ids: set[str] = set()
    for e in entries:
        if e.entry_id in seen_ids:
            duplicate_ids.add(e.entry_id)
        seen_ids.add(e.entry_id)
        asset = e.asset_path.replace("\\", "/")
        ref = {"id": e.entry_id, "asset_path": e.asset_path}
        if asset.lower().endswith(VJV14_FORBIDDEN_EXTENSIONS):
            copyrighted_violations.append(ref)
        if not asset or asset in ("-", "?"):
            if e.is_verified:
                missing_files.append(ref)
            continue
        if PureWindowsPath(asset).anchor or any(part in ("", ".", "..") or ":" in part for part in asset.split("/")):
            invalid_paths.append(ref)
            continue
        try:
            full_path = (root / asset).resolve()
        except (OSError, RuntimeError):
            invalid_paths.append(ref)
            continue
        if not full_path.is_relative_to(root):
            invalid_paths.append(ref)
            continue
        if full_path.suffix.lower() in VJV14_FORBIDDEN_EXTENSIONS and ref not in copyrighted_violations:
            copyrighted_violations.append(ref)
        optional_raw = ignore_missing_raw and asset.startswith("media/showcase/raw/")
        if not full_path.is_file():
            if not optional_raw:
                missing_files.append(ref)
            continue

        if e.milestone in milestone_verified_counts and e.is_verified and e.is_vulkan:
            milestone_verified_counts[e.milestone] += 1
        if e.entry_id.startswith("SC-M5-") and e.is_verified and e.is_vulkan:
            m5_vulkan_verified.append(e.entry_id)

    missing_milestones = [m for m, cnt in milestone_verified_counts.items() if cnt == 0]
    blockers: list[str] = []
    if not m5_vulkan_verified:
        blockers.append("No Verified SC-M5-* entry using Vulkan 1.3 backend (DEC-051 M5 gate)")
    if missing_milestones:
        blockers.append(f"Milestones without Verified Vulkan 1.3 assets: {', '.join(missing_milestones)}")
    if missing_files:
        blockers.append(f"{len(missing_files)} referenced manifest asset file(s) missing on disk")
    if copyrighted_violations:
        blockers.append(f"{len(copyrighted_violations)} forbidden copyrighted extension(s) found in MANIFEST.md")

    if invalid_paths:
        blockers.append(f"{len(invalid_paths)} invalid or out-of-repository asset path(s)")
    if duplicate_ids:
        blockers.append(f"Duplicate showcase IDs: {', '.join(sorted(duplicate_ids))}")

    passed = len(blockers) == 0
    return {
        "passed": passed,
        "manifest_path": str(manifest_path),
        "total_entries": len(entries),
        "milestone_verified_counts": milestone_verified_counts,
        "m5_vulkan_verified_ids": m5_vulkan_verified,
        "missing_files": missing_files,
        "copyrighted_violations": copyrighted_violations,
        "invalid_asset_paths": invalid_paths,
        "blockers": blockers,
    }


def vj_v14_write_showcase_reports(report: dict[str, Any], out_dir: Path) -> tuple[Path, Path]:
    out_dir.mkdir(parents=True, exist_ok=True)
    json_path = out_dir / "v14_m5_showcase_report.json"
    md_path = out_dir / "v14_m5_showcase_report.md"
    json_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    mv = report["manifest_verification"]
    lines = [
        "# Viewtiful Joe VjV14 — Vulkan 1.3 M5 Showcase & MANIFEST Verification Report (DEC-051)",
        "",
        f"- **Overall Verdict**: `{report['verdict']}`",
        f"- **Policy**: `DEC-051 (Vulkan 1.3 Primary; D3D11 Frozen)`",
        f"- **Evidence Source**: `{report['evidence_source']}`",
        f"- **Contact Sheet**: `{report['contact_sheet']['output_png']}` "
        f"(`{report['contact_sheet']['width']}x{report['contact_sheet']['height']}`, layout=`{report['contact_sheet']['layout']}`)",
        "",
        "## Input Captures",
        "",
        "| # | Label | Resolution | Non-Black Ratio | Visual OK |",
        "| ---: | :--- | :--- | ---: | :---: |",
    ]
    for idx, cap in enumerate(report["captures"], start=1):
        lines.append(
            f"| {idx} | `{cap['label']}` | `{cap['width']}x{cap['height']}` "
            f"| `{cap['non_black_ratio']:.4f}` | {'PASS' if cap['visual_ok'] else 'FAIL'} |"
        )

    lines.extend(
        [
            "",
            "## MANIFEST.md DEC-051 Verification",
            "",
            f"- **Manifest Verdict**: `{'PASS' if mv['passed'] else 'FAIL'}`",
            f"- **Total Entries Parsed**: `{mv['total_entries']}`",
            f"- **M5 Vulkan Verified IDs**: `{', '.join(mv['m5_vulkan_verified_ids']) or 'NONE'}`",
            f"- **Missing Files**: `{len(mv['missing_files'])}`",
            f"- **Copyrighted Extension Violations**: `{len(mv['copyrighted_violations'])}`",
        ]
    )
    if report.get("blockers"):
        lines.extend(["", "## Blockers", ""])
        for b in report["blockers"]:
            lines.append(f"- {b}")

    md_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return json_path, md_path


def vj_v14_assemble_and_verify(
    input_paths: list[Path],
    labels: list[str] | None,
    manifest_path: Path,
    repo_root: Path,
    out_dir: Path,
    layout: str = "2x2",
    cell_width: int = 480,
    cell_height: int = 270,
    ignore_missing_raw: bool = False,
    evidence_source: str = "live_vulkan_showcase",
) -> dict[str, Any]:
    if not 1 <= len(input_paths) <= 4:
        raise ValueError("Expected 1 to 4 input captures")
    if labels is not None and len(labels) != len(input_paths):
        raise ValueError("Expected one label per input capture")
    sheet_png = out_dir / f"v14_vulkan_m5_contact_sheet_{layout}.png"
    outputs = (sheet_png, out_dir / "v14_m5_showcase_report.json", out_dir / "v14_m5_showcase_report.md")
    if {p.resolve() for p in outputs} & {p.resolve() for p in [*input_paths, manifest_path]}:
        raise ValueError("Output files must be distinct from capture and manifest inputs")
    loaded: list[VjV14RgbImage] = []
    capture_summaries: list[dict[str, Any]] = []
    blockers: list[str] = []

    for idx, p in enumerate(input_paths):
        lbl = labels[idx] if labels and idx < len(labels) else p.stem
        img = vj_v14_read_image(p, label=lbl)
        nbr = img.non_black_ratio
        vis_ok = nbr >= VJV14_MIN_NON_BLACK_RATIO
        if not vis_ok:
            blockers.append(f"Capture '{lbl}' failed non_black_ratio check ({nbr:.4f} < {VJV14_MIN_NON_BLACK_RATIO})")
        loaded.append(img)
        capture_summaries.append(
            {
                "label": lbl,
                "source_path": str(p),
                "width": img.width,
                "height": img.height,
                "non_black_ratio": nbr,
                "visual_ok": vis_ok,
            }
        )

    sheet = vj_v14_compose_contact_sheet(
        loaded,
        layout=layout,
        cell_width=cell_width,
        cell_height=cell_height,
    )
    manifest_res = vj_v14_verify_manifest(
        manifest_path=manifest_path,
        repo_root=repo_root,
        ignore_missing_raw=ignore_missing_raw,
    )
    vj_v14_write_png(sheet_png, sheet)
    blockers.extend(manifest_res["blockers"])
    verdict = "PASS" if (not blockers and manifest_res["passed"]) else "FAIL"

    report = {
        "schema_version": "vj_v14_m5_showcase_v1",
        "policy": "DEC-051_VULKAN_PRIMARY",
        "evidence_source": evidence_source,
        "verdict": verdict,
        "captures": capture_summaries,
        "contact_sheet": {
            "layout": layout,
            "width": sheet.width,
            "height": sheet.height,
            "output_png": str(sheet_png),
            "non_black_ratio": sheet.non_black_ratio,
        },
        "manifest_verification": manifest_res,
        "blockers": blockers,
    }
    vj_v14_write_showcase_reports(report, out_dir)
    return report


def _make_test_rgb(width: int, height: int, base: tuple[int, int, int]) -> bytes:
    r0, g0, b0 = base
    buf = bytearray(width * height * 3)
    for y in range(height):
        for x in range(width):
            i = (y * width + x) * 3
            buf[i] = (r0 + (x * 120) // max(1, width)) & 0xFF
            buf[i + 1] = (g0 + (y * 120) // max(1, height)) & 0xFF
            buf[i + 2] = (b0 + ((x + y) * 60) // max(1, width + height)) & 0xFF
    return bytes(buf)


def _write_test_bmp24(path: Path, width: int, height: int, rgb: bytes) -> None:
    write_bmp24_rgb(RgbImage(width, height, rgb), path)


def vj_v14_run_mock_self_test(out_dir: Path | None = None) -> dict[str, Any]:
    target_dir = out_dir if out_dir is not None else Path(tempfile.mkdtemp(prefix="vj_v14_m5_mock_"))
    mock_repo = target_dir / "_mock_repo"
    showcase_dir = mock_repo / "media" / "showcase"
    showcase_dir.mkdir(parents=True, exist_ok=True)

    c1 = showcase_dir / "m4_progscan_zhcn_vk.png"
    c2 = showcase_dir / "m3_stage1_16x9_vk.png"
    c3 = showcase_dir / "m5_stage1_21x9_vk.bmp"
    c4 = showcase_dir / "m5_vwatch_vfx_vk.bmp"
    vj_v14_write_png(c1, VjV14RgbImage(160, 90, _make_test_rgb(160, 90, (30, 60, 110))))
    vj_v14_write_png(c2, VjV14RgbImage(160, 90, _make_test_rgb(160, 90, (40, 120, 60))))
    _write_test_bmp24(c3, 210, 90, _make_test_rgb(210, 90, (120, 60, 40)))
    _write_test_bmp24(c4, 160, 90, _make_test_rgb(160, 90, (130, 40, 130)))

    manifest = showcase_dir / "MANIFEST.md"
    manifest.write_text(
        "\n".join(
            [
                "# Mock Showcase Manifest",
                "### Milestone 1 — Boot",
                "| ID | Category | Status | Capture Method | Asset Path | Resolution / Backend | Description |",
                "| :--- | :--- | :--- | :--- | :--- | :--- | :--- |",
                "| `SC-M1-01` | `Boot-Title` | `Verified` | `--mcp-stdio` | `media/showcase/m4_progscan_zhcn_vk.png` | `1280x720 / Vulkan 1.3` | Boot |",
                "### Milestone 2 — Title",
                "| `SC-M2-01` | `Boot-Title` | `Verified` | `--mcp-stdio` | `media/showcase/m4_progscan_zhcn_vk.png` | `1280x720 / Vulkan 1.3` | Title |",
                "### Milestone 3 — Widescreen",
                "| `SC-M3-01` | `Aspect-Compare` | `Verified` | `--mcp-stdio` | `media/showcase/m3_stage1_16x9_vk.png` | `1920x1080 / Vulkan 1.3` | 16:9 |",
                "### Milestone 4 — L10n",
                "| `SC-M4-01` | `L10n-Compare` | `Verified` | `--mcp-stdio` | `media/showcase/m4_progscan_zhcn_vk.png` | `2560x1440 / Vulkan 1.3` | ProgScan |",
                "### Milestone 5 — Vulkan Finale",
                "| `SC-M5-02` | `VFX-Gameplay` | `Verified` | `--mcp-stdio` | `media/showcase/m5_stage1_21x9_vk.bmp` | `2560x1080 / Vulkan 1.3` | 21:9 Vulkan |",
            ]
        )
        + "\n",
        encoding="utf-8",
    )

    return vj_v14_assemble_and_verify(
        input_paths=[c1, c2, c3, c4],
        labels=["PROGSCAN ZH-CN", "STAGE1 16:9 VK", "STAGE1 21:9 VK", "VWATCH VFX VK"],
        manifest_path=manifest,
        repo_root=mock_repo,
        out_dir=target_dir,
        layout="2x2",
        cell_width=240,
        cell_height=135,
        evidence_source="mock_self_test",
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="VjV14 Vulkan 1.3 M5 Showcase Contact Sheet Assembler & MANIFEST Finalizer"
    )
    parser.add_argument("--inputs", nargs="+", type=Path, default=[], help="1 to 4 PNG/BMP capture paths")
    parser.add_argument("--labels", nargs="*", default=None, help="Optional labels matching --inputs")
    parser.add_argument("--manifest", type=Path, default=None)
    parser.add_argument("--repo-root", type=Path, default=Path("."))
    parser.add_argument("--out-dir", type=Path)
    parser.add_argument("--layout", choices=("2x2", "strip"), default="2x2")
    parser.add_argument("--cell-width", type=int, default=480)
    parser.add_argument("--cell-height", type=int, default=270)
    parser.add_argument("--ignore-missing-raw", action="store_true")
    parser.add_argument("--mock-self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.mock_self_test:
        rep = vj_v14_run_mock_self_test(out_dir=args.out_dir or Path("build/v14_m5_showcase_mock"))
        print(json.dumps({"verdict": rep["verdict"], "evidence_source": rep["evidence_source"]}, indent=2))
        return 0 if rep["verdict"] == "PASS" else 1

    if not args.inputs:
        parser.error("--inputs is required unless --mock-self-test is set")

    manifest = args.manifest or args.repo_root / "media/showcase/MANIFEST.md"
    try:
        rep = vj_v14_assemble_and_verify(
            input_paths=list(args.inputs),
            labels=args.labels,
            manifest_path=manifest,
            repo_root=args.repo_root,
            out_dir=args.out_dir or Path("build/v14_m5_showcase"),
            layout=args.layout,
            cell_width=args.cell_width,
            cell_height=args.cell_height,
            ignore_missing_raw=args.ignore_missing_raw,
        )
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(json.dumps({"verdict": rep["verdict"], "blockers": rep["blockers"]}, indent=2))
    return 0 if rep["verdict"] == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
