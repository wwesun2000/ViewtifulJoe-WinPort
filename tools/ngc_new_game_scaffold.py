#!/usr/bin/env python3
"""
Generic NGC WinPort new-game project scaffold generator (`ngc-winport-template`).

Generates a clean, zero-copyright Windows x64 C++20 static recompilation
skeleton for any Nintendo GameCube title:
  - .gitignore (blocking all copyrighted disc/binary/save assets)
  - AGENTS.md (Swarm roles, Zero Non-Entry Hook Rule, DEC-004 static launcher rule)
  - CMakeLists.txt (C++20 /std:c++20 /utf-8 /bigobj /MP /W4)
  - include/<prefix>_game_adapter.hpp (zero fabricated addresses)
  - config/game_settings.template.json (iso_path == "")
  - DECISIONS.md (baseline DEC-001..DEC-004 log)
  - README.md (zero-copyright quickstart)
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import asdict, dataclass, field
from pathlib import Path

GAME_ID_RE = re.compile(r"^[A-Z0-9]{6}$")
PREFIX_RE = re.compile(r"^[a-z][a-z0-9_]{1,15}$")
VALID_AUDIO_DRIVERS = ("Dolphin_AX", "MusyX", "CustomStream")


@dataclass
class ScaffoldResult:
    ok: bool
    game_id: str
    prefix: str
    title: str
    out_dir: str
    created_files: list[str] = field(default_factory=list)
    errors: list[str] = field(default_factory=list)


def validate_inputs(game_id: str, prefix: str, title: str, audio_driver: str) -> None:
    if not GAME_ID_RE.match(game_id):
        raise ValueError(f"Invalid --game-id '{game_id}': must be 6 uppercase alphanumeric characters (e.g. GM4E01)")
    if not PREFIX_RE.match(prefix):
        raise ValueError(f"Invalid --prefix '{prefix}': must match ^[a-z][a-z0-9_]{{1,15}}$")
    if not title or not title.strip():
        raise ValueError("Invalid --title: must be a non-empty string")
    if audio_driver not in VALID_AUDIO_DRIVERS:
        raise ValueError(f"Invalid --audio-driver '{audio_driver}': expected one of {VALID_AUDIO_DRIVERS}")


def _render_gitignore() -> str:
    return (
        "# Zero-copyright GameCube disc images, extracted binaries & local RE scratch\n"
        "*.iso\n"
        "*.gcm\n"
        "*.ciso\n"
        "*.gcz\n"
        "*.rvz\n"
        "*.dol\n"
        "*.rel\n"
        "*.bnr\n"
        "*.eff\n"
        "*.bkr\n"
        "*.h4m\n"
        "*bios*\n"
        "saves/\n"
        "build/\n"
        "config/game_settings.json\n"
        "re_data/rea_evidence/\n"
    )


def _render_agents_md(game_id: str, prefix: str, title: str) -> str:
    return (
        f"# AGENTS.md — {title} ({game_id}) WinPort\n\n"
        "## Core Engineering Guardrails\n"
        "1. **Zero Copyrighted Assets (DEC-002)**: Never commit `.iso`, `.gcm`, `.dol`, `.rel`, game archives, BIOS dumps, or disassembled instructions.\n"
        "2. **Zero Non-Entry Hook Rule**: Never invent or hardcode unverified virtual addresses; all runtime hooks must map to verified `.text` function entry points.\n"
        "3. **MSVC `/W4` C++20 Hygiene**: Compile cleanly with `/std:c++20 /utf-8 /bigobj /W4` (0 warnings, 0 errors). Avoid `sscanf`, `strcpy`, `sprintf`, `fopen`, and reserved identifier collisions.\n"
        "4. **Zero-Motion Static Launcher (DEC-004)**: Launcher UI must remain strictly static with zero `SetTimer`/`KillTimer`/`AnimateWindow` animations.\n"
        f"5. **Adapter Source of Truth**: Populate verified hooks strictly inside `include/{prefix}_game_adapter.hpp` after local DOL symbol extraction.\n"
    )


def _render_cmakelists(prefix: str, title: str) -> str:
    proj = re.sub(r"[^A-Za-z0-9_]", "_", title).strip("_") or f"{prefix}_WinPort"
    return (
        "cmake_minimum_required(VERSION 3.20)\n"
        f"project({proj}_WinPort LANGUAGES CXX)\n\n"
        "set(CMAKE_CXX_STANDARD 20)\n"
        "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n"
        "set(CMAKE_CXX_EXTENSIONS OFF)\n\n"
        "if(MSVC)\n"
        "  add_compile_options(/std:c++20 /utf-8 /bigobj /MP /W4)\n"
        "  add_definitions(-DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN)\n"
        "endif()\n\n"
        "include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)\n\n"
        f"foreach(_{prefix}_area IN ITEMS src/mcp src/gfx src/l10n src/launcher src/runtime tests/{prefix})\n"
        f"  if(EXISTS ${{CMAKE_CURRENT_SOURCE_DIR}}/${{_{prefix}_area}}/CMakeLists.txt)\n"
        f"    add_subdirectory(${{_{prefix}_area}})\n"
        "  endif()\n"
        "endforeach()\n"
    )


def _render_game_adapter_hpp(game_id: str, prefix: str, title: str, audio_driver: str) -> str:
    safe_title = title.replace("\\", "\\\\").replace('"', '\\"')
    return (
        "#pragma once\n\n"
        '#include "ngc_game_adapter.hpp"\n\n'
        "#include <cstdint>\n"
        "#include <string_view>\n\n"
        f"namespace {prefix} {{\n\n"
        f"// Clean-room adapter scaffold for {safe_title} ({game_id}).\n"
        "// Populate verified .text bounds and entry-point anchors only after\n"
        "// local symbol extraction from a legally dumped disc image.\n"
        f"inline ngc::NgcGameAdapter make_{prefix}_adapter() {{\n"
        "    ngc::NgcGameAdapter cfg{};\n"
        f'    cfg.iso_and_input.game_id            = "{game_id}";\n'
        f'    cfg.iso_and_input.game_title         = "{safe_title}";\n'
        "    cfg.iso_and_input.text_section_start = 0u;\n"
        "    cfg.iso_and_input.text_section_end   = 0u;\n"
        "    cfg.iso_and_input.pad_data_addr      = 0u;\n"
        f"    cfg.audio.driver_kind                = ngc::AudioDriverKind::{audio_driver};\n"
        "    cfg.audio.dsp_subframe_samples       = 160u;\n"
        "    cfg.audio.immediate_end_wrap         = true;\n"
        "    return cfg;\n"
        "}\n\n"
        f"}} // namespace {prefix}\n"
    )


def _render_settings_template(game_id: str) -> str:
    payload = {
        "schema_version": 1,
        "game_id": game_id,
        "iso_path": "",
        "backend": "vulkan",
        "aspect_ratio": "16:9",
        "internal_scale_factor": 3,
        "anti_aliasing": "msaa4x",
        "locale": "zh_CN",
        "master_volume": 80,
    }
    return json.dumps(payload, ensure_ascii=False, indent=2) + "\n"


def _render_decisions_md(game_id: str, prefix: str, title: str) -> str:
    return (
        f"# Project Decisions Log — {title} ({game_id})\n\n"
        "## DEC-001: Clean-Room Static Recompilation Base\n"
        f"- **Status**: Accepted\n"
        f"- **Summary**: Bootstrapped from `ngc-winport-template` using prefix `{prefix}` and C++20 dual-backend architecture (Vulkan 1.3 + Direct3D 11).\n\n"
        "## DEC-002: Zero Copyrighted Assets\n"
        "- **Status**: Accepted\n"
        "- **Summary**: Repository stores source code, adapter configuration, external locale dictionaries, and CI scripts only; users mount their own legally dumped `.iso`/`.gcm` locally.\n\n"
        "## DEC-003: Zero Non-Entry Hook Policy\n"
        "- **Status**: Accepted\n"
        "- **Summary**: All runtime hooks must match verified `.text` entry points loaded from extracted symbol metadata; unverified addresses are strictly forbidden.\n\n"
        "## DEC-004: Zero-Motion Static Launcher UI\n"
        "- **Status**: Accepted\n"
        "- **Summary**: Native Win32 High-DPI launcher forbids timers, fades, and micro-animations for crisp accessibility and instant response.\n"
    )


def _render_readme_md(game_id: str, prefix: str, title: str) -> str:
    return (
        f"# {title} ({game_id}) — Windows Native C++20 Port\n\n"
        "> **Zero-Copyright Frontend**: This repository contains zero copyrighted game binaries, disc images, or proprietary assets. Supply your own legally dumped GameCube `.iso` or `.gcm` at runtime.\n\n"
        "## Quick Start\n"
        f"1. Complete DOL symbol extraction and populate `include/{prefix}_game_adapter.hpp`.\n"
        "2. Copy `config/game_settings.template.json` to `config/game_settings.json` locally (git-ignored) or mount your disc via the static launcher.\n"
        "3. Configure and build with Visual Studio 2022 x64 (`cmake -S . -B build -G \"Visual Studio 17 2022\" -A x64`).\n"
    )


def scaffold_project(
    game_id: str,
    prefix: str,
    title: str,
    out_dir: Path,
    audio_driver: str = "Dolphin_AX",
    force: bool = False,
) -> ScaffoldResult:
    validate_inputs(game_id, prefix, title, audio_driver)
    out_dir = out_dir.resolve()
    if out_dir.exists() and any(out_dir.iterdir()) and not force:
        raise FileExistsError(f"Output directory is not empty (pass --force to overwrite): {out_dir}")
    out_dir.mkdir(parents=True, exist_ok=True)

    files_to_write: dict[str, str] = {
        ".gitignore": _render_gitignore(),
        "AGENTS.md": _render_agents_md(game_id, prefix, title),
        "CMakeLists.txt": _render_cmakelists(prefix, title),
        f"include/{prefix}_game_adapter.hpp": _render_game_adapter_hpp(game_id, prefix, title, audio_driver),
        "config/game_settings.template.json": _render_settings_template(game_id),
        "DECISIONS.md": _render_decisions_md(game_id, prefix, title),
        "README.md": _render_readme_md(game_id, prefix, title),
    }

    created: list[str] = []
    for rel, content in files_to_write.items():
        dst = out_dir / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_text(content, encoding="utf-8")
        created.append(rel)

    return ScaffoldResult(
        ok=True,
        game_id=game_id,
        prefix=prefix,
        title=title,
        out_dir=str(out_dir),
        created_files=sorted(created),
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Scaffold a clean zero-copyright NGC WinPort project.")
    parser.add_argument("--game-id", required=True, help="6-char GameCube Game ID (e.g. GM4E01)")
    parser.add_argument("--prefix", required=True, help="Short lowercase identifier prefix (e.g. mp1)")
    parser.add_argument("--title", required=True, help="Human-readable game title")
    parser.add_argument("--out-dir", type=Path, required=True, help="Target project output directory")
    parser.add_argument(
        "--audio-driver",
        choices=VALID_AUDIO_DRIVERS,
        default="Dolphin_AX",
        help="Target GameCube audio driver kind",
    )
    parser.add_argument("--force", action="store_true", help="Allow writing into a non-empty directory")
    args = parser.parse_args(argv)

    try:
        res = scaffold_project(
            game_id=args.game_id,
            prefix=args.prefix,
            title=args.title,
            out_dir=args.out_dir,
            audio_driver=args.audio_driver,
            force=args.force,
        )
        print(json.dumps(asdict(res), ensure_ascii=False, indent=2))
        return 0
    except (ValueError, FileExistsError) as exc:
        err = ScaffoldResult(
            ok=False,
            game_id=args.game_id,
            prefix=args.prefix,
            title=args.title,
            out_dir=str(args.out_dir),
            errors=[str(exc)],
        )
        print(json.dumps(asdict(err), ensure_ascii=False, indent=2))
        return 1


if __name__ == "__main__":
    sys.exit(main())
