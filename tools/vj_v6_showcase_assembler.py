#!/usr/bin/env python3
"""Playable Showcase Comparison & SVG Diagram Assembler (v6).

100% pure Python 3.11+ stdlib (zero PIL/Pillow):
  - Parse & validate media/showcase/MANIFEST.md
  - Decode & encode 24-bit RGB / 32-bit RGBA PNG files via zlib + struct
  - Stitch side-by-side split comparison PNGs with crisp divider line
  - Emit comic-styled SVG architecture & playable-milestone progress diagram
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import struct
import sys
import zlib
from typing import Any, Dict, List, Sequence, Tuple

PNG_SIG = b"\x89PNG\r\n\x1a\n"


def _paeth_predictor(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def decode_png(data: bytes) -> Tuple[int, int, int, bytes]:
    """Decode an 8-bit RGB (type 2) or RGBA (type 6) PNG into raw bytes."""
    if not data.startswith(PNG_SIG):
        raise ValueError("Invalid PNG signature")
    pos = 8
    width = height = bit_depth = color_type = 0
    idat_chunks: List[bytes] = []
    while pos + 8 <= len(data):
        length, ctype = struct.unpack(">I4s", data[pos:pos + 8])
        pos += 8
        payload = data[pos:pos + length]
        pos += length + 4
        if ctype == b"IHDR":
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", payload)
            if bit_depth != 8 or color_type not in (2, 6) or comp != 0 or filt != 0 or interlace != 0:
                raise ValueError(f"Unsupported PNG format: depth={bit_depth}, type={color_type}, interlace={interlace}")
        elif ctype == b"IDAT":
            idat_chunks.append(payload)
        elif ctype == b"IEND":
            break
    if width <= 0 or height <= 0:
        raise ValueError("Missing IHDR")

    bpp = 3 if color_type == 2 else 4
    stride = width * bpp
    raw = zlib.decompress(b"".join(idat_chunks))
    out = bytearray(height * stride)
    src = 0
    for y in range(height):
        ftype = raw[src]
        src += 1
        row_start = y * stride
        prev_start = (y - 1) * stride
        for x in range(stride):
            val = raw[src]
            src += 1
            a = out[row_start + x - bpp] if x >= bpp else 0
            b = out[prev_start + x] if y > 0 else 0
            c = out[prev_start + x - bpp] if (y > 0 and x >= bpp) else 0
            if ftype == 0:
                recon = val
            elif ftype == 1:
                recon = (val + a) & 0xFF
            elif ftype == 2:
                recon = (val + b) & 0xFF
            elif ftype == 3:
                recon = (val + ((a + b) >> 1)) & 0xFF
            elif ftype == 4:
                recon = (val + _paeth_predictor(a, b, c)) & 0xFF
            else:
                raise ValueError(f"Unsupported PNG filter type: {ftype}")
            out[row_start + x] = recon
    return width, height, bpp, bytes(out)


def _png_chunk(ctype: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(ctype + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + ctype + payload + struct.pack(">I", crc)


def encode_png(width: int, height: int, bpp: int, pixels: bytes) -> bytes:
    """Encode raw 8-bit RGB (bpp=3) or RGBA (bpp=4) pixels into a valid PNG byte stream."""
    if bpp not in (3, 4):
        raise ValueError("bpp must be 3 (RGB) or 4 (RGBA)")
    stride = width * bpp
    if len(pixels) != height * stride:
        raise ValueError("Pixel buffer size mismatch")
    color_type = 2 if bpp == 3 else 6
    ihdr = struct.pack(">IIBBBBB", width, height, 8, color_type, 0, 0, 0)
    scanlines = bytearray()
    for y in range(height):
        scanlines.append(0)
        scanlines.extend(pixels[y * stride:(y + 1) * stride])
    idat = zlib.compress(bytes(scanlines), level=6)
    return PNG_SIG + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", idat) + _png_chunk(b"IEND", b"")


def _to_rgba(width: int, height: int, bpp: int, pixels: bytes) -> bytes:
    if bpp == 4:
        return pixels
    out = bytearray(width * height * 4)
    si = 0
    di = 0
    for _ in range(width * height):
        out[di] = pixels[si]
        out[di + 1] = pixels[si + 1]
        out[di + 2] = pixels[si + 2]
        out[di + 3] = 255
        si += 3
        di += 4
    return bytes(out)


def stitch_split_png(
    left_png_path: pathlib.Path,
    right_png_path: pathlib.Path,
    out_png_path: pathlib.Path,
    divider_width: int = 4,
    divider_rgba: Tuple[int, int, int, int] = (255, 210, 30, 255),
) -> Dict[str, Any]:
    """Stitch left half of left_png and right half of right_png with a crisp divider line."""
    lw, lh, lbpp, lpix = decode_png(left_png_path.read_bytes())
    rw, rh, rbpp, rpix = decode_png(right_png_path.read_bytes())
    lrgba = _to_rgba(lw, lh, lbpp, lpix)
    rrgba = _to_rgba(rw, rh, rbpp, rpix)

    out_w = min(lw, rw)
    out_h = min(lh, rh)
    mid = out_w // 2
    half_div = max(1, divider_width // 2)
    div_lo = max(0, mid - half_div)
    div_hi = min(out_w, mid + (divider_width - half_div))

    out = bytearray(out_w * out_h * 4)
    for y in range(out_h):
        for x in range(out_w):
            di = (y * out_w + x) * 4
            if div_lo <= x < div_hi:
                out[di:di + 4] = bytes(divider_rgba)
            elif x < div_lo:
                si = (y * lw + x) * 4
                out[di:di + 4] = lrgba[si:si + 4]
            else:
                si = (y * rw + x) * 4
                out[di:di + 4] = rrgba[si:si + 4]

    encoded = encode_png(out_w, out_h, 4, bytes(out))
    out_png_path.parent.mkdir(parents=True, exist_ok=True)
    out_png_path.write_bytes(encoded)
    return {"width": out_w, "height": out_h, "divider_width": divider_width, "output": str(out_png_path)}


def parse_showcase_manifest(manifest_path: pathlib.Path) -> Dict[str, Any]:
    """Parse media/showcase/MANIFEST.md and report Captured vs Pending counts and missing files."""
    text = manifest_path.read_text(encoding="utf-8")
    base_dir = manifest_path.parent
    captured = 0
    pending = 0
    missing_files: List[str] = []
    entries: List[Dict[str, Any]] = []

    png_re = re.compile(r"([A-Za-z0-9_./-]+\.png)")
    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or line.startswith("|---") or line.startswith("| :---"):
            continue
        is_captured = ("[x]" in line.lower()) or ("captured" in line.lower())
        is_pending = ("[ ]" in line.lower()) or ("pending" in line.lower())
        if not (is_captured or is_pending):
            continue
        m = png_re.search(line)
        fname = m.group(1) if m else ""
        exists = (base_dir / fname).exists() if fname else False
        if is_captured:
            captured += 1
            if fname and not exists:
                missing_files.append(fname)
        else:
            pending += 1
        entries.append({"file": fname, "status": "Captured" if is_captured else "Pending", "exists": exists})

    return {
        "manifest": str(manifest_path),
        "captured_count": captured,
        "pending_count": pending,
        "missing_captured_files": missing_files,
        "valid": len(missing_files) == 0,
        "entries": entries,
    }


def generate_architecture_svg(out_svg_path: pathlib.Path, title: str = "Viewtiful Joe HD Recomp - Playable Architecture") -> str:
    """Generate a clean comic-styled SVG architecture & playable-milestone diagram."""
    svg = f"""<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 960 540" width="960" height="540">
  <defs>
    <linearGradient id="bgGrad" x1="0%" y1="0%" x2="100%" y2="100%">
      <stop offset="0%" stop-color="#10131F"/>
      <stop offset="100%" stop-color="#1D1228"/>
    </linearGradient>
    <filter id="comicShadow" x="-4%" y="-4%" width="108%" height="108%">
      <feDropShadow dx="4" dy="4" stdDeviation="0" flood-color="#000000" flood-opacity="0.85"/>
    </filter>
  </defs>
  <rect width="960" height="540" fill="url(#bgGrad)"/>
  <rect x="20" y="18" width="920" height="58" rx="6" fill="#E62117" stroke="#101014" stroke-width="4" filter="url(#comicShadow)"/>
  <text x="480" y="55" fill="#FFFDF8" font-family="Impact, Arial Black, sans-serif" font-size="24" text-anchor="middle" letter-spacing="1">{title}</text>

  <rect x="30" y="100" width="280" height="170" rx="8" fill="#1B263B" stroke="#FFD21E" stroke-width="3" filter="url(#comicShadow)"/>
  <text x="170" y="128" fill="#FFD21E" font-family="Arial, sans-serif" font-weight="bold" font-size="16" text-anchor="middle">GVFJ08 Runtime &amp; Watchdog</text>
  <text x="46" y="156" fill="#FFFDF8" font-family="Consolas, monospace" font-size="12">- Static PPC .text 0x80003100..0x801F6760</text>
  <text x="46" y="178" fill="#FFFDF8" font-family="Consolas, monospace" font-size="12">- VjV6LiveHostBridge (Shadow Default)</text>
  <text x="46" y="200" fill="#FFFDF8" font-family="Consolas, monospace" font-size="12">- VjV6FiberDvdWatchdog (DEC-024 Guard)</text>
  <text x="46" y="222" fill="#4CE8FF" font-family="Consolas, monospace" font-size="12">- VjV6DesktopInputProfiles (Zero-Motion)</text>
  <text x="46" y="244" fill="#FFE94A" font-family="Consolas, monospace" font-size="12">- AX Soft Limiter + Dodge Axis Filter</text>

  <rect x="340" y="100" width="280" height="170" rx="8" fill="#1B263B" stroke="#4CE8FF" stroke-width="3" filter="url(#comicShadow)"/>
  <text x="480" y="128" fill="#4CE8FF" font-family="Arial, sans-serif" font-weight="bold" font-size="16" text-anchor="middle">Vulkan 1.3 &amp; D3D11 Parity</text>
  <text x="356" y="156" fill="#FFFDF8" font-family="Consolas, monospace" font-size="12">- VjV6WidescreenCameraGuard (Hor+ 16:9/21:9)</text>
  <text x="356" y="178" fill="#FFFDF8" font-family="Consolas, monospace" font-size="12">- Rule 3: 3D Wide + Centered 4:3 HUD</text>
  <text x="356" y="200" fill="#FFFDF8" font-family="Consolas, monospace" font-size="12">- VjV6ActiveVfxCompositor (Slow/Mach/Zoom)</text>
  <text x="356" y="222" fill="#FFD21E" font-family="Consolas, monospace" font-size="12">- VjV6ToonRampParityVerifier (SRTG/env0)</text>
  <text x="356" y="244" fill="#FFE94A" font-family="Consolas, monospace" font-size="12">- Zero Pillar Seam Ortho Classification</text>

  <rect x="650" y="100" width="280" height="170" rx="8" fill="#1B263B" stroke="#E62117" stroke-width="3" filter="url(#comicShadow)"/>
  <text x="790" y="128" fill="#FFE94A" font-family="Arial, sans-serif" font-weight="bold" font-size="16" text-anchor="middle">Trilingual L10n &amp; CI Gate</text>
  <text x="666" y="156" fill="#FFFDF8" font-family="Consolas, monospace" font-size="12">- zh_CN / en_US / ja_JP Symmetric Dict</text>
  <text x="666" y="178" fill="#FFFDF8" font-family="Consolas, monospace" font-size="12">- Stage 1-7 Bosses, Shop &amp; Modes (+160)</text>
  <text x="666" y="200" fill="#FFFDF8" font-family="Consolas, monospace" font-size="12">- VjV6 Campaign Soak (--mcp-stdio)</text>
  <text x="666" y="222" fill="#4CE8FF" font-family="Consolas, monospace" font-size="12">- 6-Pillar Playable Readiness Evidence</text>
  <text x="666" y="244" fill="#FFD21E" font-family="Consolas, monospace" font-size="12">- Showcase Split-PNG &amp; SVG Assembler</text>

  <line x1="310" y1="185" x2="340" y2="185" stroke="#FFD21E" stroke-width="4"/>
  <line x1="620" y1="185" x2="650" y2="185" stroke="#4CE8FF" stroke-width="4"/>

  <rect x="30" y="310" width="900" height="195" rx="8" fill="#141926" stroke="#FFFDF8" stroke-width="3" filter="url(#comicShadow)"/>
  <text x="480" y="342" fill="#FFD21E" font-family="Impact, Arial Black, sans-serif" font-size="20" text-anchor="middle">STAGE 1-7 PLAYABLE READINESS PILLARS</text>

  <rect x="55" y="365" width="130" height="110" rx="6" fill="#23395B" stroke="#4CE8FF" stroke-width="2"/>
  <text x="120" y="405" fill="#4CE8FF" font-family="Arial, sans-serif" font-weight="bold" font-size="13" text-anchor="middle">1. Live Host</text>
  <text x="120" y="428" fill="#FFFDF8" font-family="Arial, sans-serif" font-size="11" text-anchor="middle">Shadow Bridge</text>
  <text x="120" y="452" fill="#FFD21E" font-family="Consolas, monospace" font-size="11" text-anchor="middle">READY</text>

  <rect x="199" y="365" width="130" height="110" rx="6" fill="#23395B" stroke="#4CE8FF" stroke-width="2"/>
  <text x="264" y="405" fill="#4CE8FF" font-family="Arial, sans-serif" font-weight="bold" font-size="13" text-anchor="middle">2. Widescreen</text>
  <text x="264" y="428" fill="#FFFDF8" font-family="Arial, sans-serif" font-size="11" text-anchor="middle">Hor+ 16:9/21:9</text>
  <text x="264" y="452" fill="#FFD21E" font-family="Consolas, monospace" font-size="11" text-anchor="middle">READY</text>

  <rect x="343" y="365" width="130" height="110" rx="6" fill="#23395B" stroke="#4CE8FF" stroke-width="2"/>
  <text x="408" y="405" fill="#4CE8FF" font-family="Arial, sans-serif" font-weight="bold" font-size="13" text-anchor="middle">3. Active VFX</text>
  <text x="408" y="428" fill="#FFFDF8" font-family="Arial, sans-serif" font-size="11" text-anchor="middle">Slow/Mach/Zoom</text>
  <text x="408" y="452" fill="#FFD21E" font-family="Consolas, monospace" font-size="11" text-anchor="middle">READY</text>

  <rect x="487" y="365" width="130" height="110" rx="6" fill="#23395B" stroke="#4CE8FF" stroke-width="2"/>
  <text x="552" y="405" fill="#4CE8FF" font-family="Arial, sans-serif" font-weight="bold" font-size="13" text-anchor="middle">4. Cel Parity</text>
  <text x="552" y="428" fill="#FFFDF8" font-family="Arial, sans-serif" font-size="11" text-anchor="middle">VK 1.3 = D3D11</text>
  <text x="552" y="452" fill="#FFD21E" font-family="Consolas, monospace" font-size="11" text-anchor="middle">READY</text>

  <rect x="631" y="365" width="130" height="110" rx="6" fill="#23395B" stroke="#4CE8FF" stroke-width="2"/>
  <text x="696" y="405" fill="#4CE8FF" font-family="Arial, sans-serif" font-weight="bold" font-size="13" text-anchor="middle">5. Trilingual</text>
  <text x="696" y="428" fill="#FFFDF8" font-family="Arial, sans-serif" font-size="11" text-anchor="middle">zh/en/ja +160</text>
  <text x="696" y="452" fill="#FFD21E" font-family="Consolas, monospace" font-size="11" text-anchor="middle">READY</text>

  <rect x="775" y="365" width="130" height="110" rx="6" fill="#23395B" stroke="#4CE8FF" stroke-width="2"/>
  <text x="840" y="405" fill="#4CE8FF" font-family="Arial, sans-serif" font-weight="bold" font-size="13" text-anchor="middle">6. Soak Gate</text>
  <text x="840" y="428" fill="#FFFDF8" font-family="Arial, sans-serif" font-size="11" text-anchor="middle">Stage 1-7 MCP</text>
  <text x="840" y="452" fill="#FFD21E" font-family="Consolas, monospace" font-size="11" text-anchor="middle">READY</text>
</svg>
"""
    out_svg_path.parent.mkdir(parents=True, exist_ok=True)
    out_svg_path.write_text(svg, encoding="utf-8")
    return svg


def parse_args(argv: Sequence[str] | None = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Viewtiful Joe Showcase Comparison & SVG Diagram Assembler")
    p.add_argument("--manifest", default="", help="Path to media/showcase/MANIFEST.md to validate")
    p.add_argument("--stitch-left", default="", help="Left PNG path for split comparison")
    p.add_argument("--stitch-right", default="", help="Right PNG path for split comparison")
    p.add_argument("--stitch-out", default="", help="Output PNG path for split comparison")
    p.add_argument("--emit-svg", default="", help="Output path for comic-styled SVG architecture diagram")
    return p.parse_args(argv)


def main(argv: Sequence[str] | None = None) -> int:
    args = parse_args(argv)
    summary: Dict[str, Any] = {"ok": True}
    if args.manifest:
        mres = parse_showcase_manifest(pathlib.Path(args.manifest))
        summary["manifest"] = mres
        if not mres["valid"]:
            summary["ok"] = False
    if args.stitch_left and args.stitch_right and args.stitch_out:
        summary["stitch"] = stitch_split_png(
            pathlib.Path(args.stitch_left),
            pathlib.Path(args.stitch_right),
            pathlib.Path(args.stitch_out),
        )
    if args.emit_svg:
        generate_architecture_svg(pathlib.Path(args.emit_svg))
        summary["svg"] = args.emit_svg
    print(json.dumps(summary, indent=2))
    return 0 if summary["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
