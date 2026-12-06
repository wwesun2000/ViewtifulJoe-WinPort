# Viewtiful Joe Desktop HD Port — Release Notes & Bilingual Play Guide
# 《红侠乔伊》桌面高清移植版 — 发布说明与双语游玩指南

## Quick Start / 快速上手

- **Legal Disc Image Required / 需自备合法光盘镜像**: This clean-room open-source port ships with zero copyrighted game data, BIOS, or ROM/ISO files. Supply your own legally dumped `GVFJ08` (Revival NTSC-J), `GVFE08` (NTSC-U), or `GVFP08` (PAL) `.iso` image via the desktop launcher or `--iso <path>`.
- **Clean Default Configuration / 洁净默认配置**: `config/game_settings.template.json` ships with `"iso_path": ""` so no personal paths are ever committed.

## Desktop Controls Cheat-Sheet / 桌面键位与手柄速查表

| Action / 操作 | Keyboard (WASD) / 键盘 | Modern Gamepad / 手柄 |
| :--- | :--- | :--- |
| Move Left / Right (左右移动) | `A` / `D` | Left Stick |
| Dodge Up / Down (上闪 / 下蹲闪避) | `W` / `S` | Left Stick Up / Down |
| Punch / Kick (拳击 / 踢击) | `J` / `K` | `X` / `Y` (or `B` / `X`) |
| Jump / Ukemi (跳跃 / 受身) | `Space` | `A` |
| Slow VFX (慢放) | `L` / `Left Shift` | `LT` (`L`) |
| Mach Speed VFX (加速) | `R` / `Right Shift` | `RT` (`R`) |
| Zoom-In / Cutscene Skip (特写缩放 / 跳过剧情) | `Z` / `E` | `RB` (`Z`) |
| Quick Save / Quick Load (即时存读档) | `F5` / `F9` | Pause Quick-Menu |
| Pause Quick-Menu (快捷暂停菜单) | `Esc` / `Enter` | `Start` |

## Graphics & Widescreen Tips / 图形后端与宽屏建议

- **Dual-Backend Parity / 双后端一致**: Supports both **Vulkan 1.3** (`--backend vulkan`) and **Direct3D 11** (`--backend d3d11`) with matching Hor+ 3D frustum expansion and centered 4:3 2D HUD safe zones (`16:9` and `21:9`).
- **Zero-Motion UI / 零动画界面**: Both the launcher and in-game pause quick-menu use instant static rendering with zero animation delay.
- **Audio Resiliency / 音频保护**: 32kHz AX DSP audio is resampled to 48kHz WASAPI through a lock-free SPSC ring buffer with a `-1.5 dBFS` soft-knee limiter.

## Verification Status / 验证状态说明

- Automated unit tests, C++20 `/W4` compilation checks, and zero-copyright hygiene audits are tracked via `tools/ci_local_verify.py` and `tools/vj_v9_release_gate_auditor.py`.
- Full Phase 5 Git release remains strictly locked until all 6 live `--mcp-stdio` pillars pass on both Vulkan 1.3 and Direct3D 11 with a user-supplied disc image.
