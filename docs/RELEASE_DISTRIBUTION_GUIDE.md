# Viewtiful Joe WinPort (`v1.0.0`) — Distribution & Setup Guide / 便携版分发与使用指南

> **Zero Copyrighted Assets Notice / 零版权资产声明**  
> This portable package contains **only** clean-room native Windows x64 binaries, localization dictionaries, and documentation. No GameCube disc images, ROMs, firmware, or copyrighted assets are included. You must supply your own legally owned `GVFJ08` (NTSC-J Revival), `GVFE08` (NTSC-U), or `GVFP08` (PAL) disc image.  
> 本便携压缩包**仅包含**净室原生 Windows x64 可执行程序、多语种词典与说明文档，不含任何游戏镜像、固件或版权素材。请使用您本人合法拥有的 `GVFJ08`（日版 Revival）、`GVFE08`（美版）或 `GVFP08`（欧版）原版光盘镜像。

---

## English Guide

### 1. Verify & Extract the Portable Release
1. Download `ViewtifulJoe_WinPort_v1.0.0_win64.zip` and `SHA256SUMS.txt` from the GitHub Releases page.
2. Verify the archive checksum in PowerShell:
   ```powershell
   Get-FileHash .\ViewtifulJoe_WinPort_v1.0.0_win64.zip -Algorithm SHA256
   ```
   Confirm the hash matches `SHA256SUMS.txt`, then extract the ZIP to any writable folder (avoid read-only `Program Files` so `saves/` and `logs/` can be written cleanly).

### 2. Supply Your Legal GameCube ISO
1. Launch `vj_port.exe` (or `vj_port.exe --launcher`) to open the **DEC-004 Zero-Motion Static Comic Launcher**.
2. Click **Browse ISO** (or drag and drop your legal `.iso`/`.gcm` file onto the launcher window).
3. The launcher automatically probes the disc header and displays the region badge (`GVFJ08` Sweet Mode / `GVFE08` / `GVFP08`). Your local path is saved only to your local `config/game_settings.json` (never modifying `config/game_settings.template.json`).

### 3. Configure Graphics, Aspect Ratio & Comic Localization
- **Graphics Backend**: Choose **Vulkan 1.3** (recommended default) or **Direct3D 11** (`--backend vulkan` / `--backend d3d11`).
- **Aspect Ratio**: Select **16:9 Widescreen** (default), **21:9 Ultrawide**, or **4:3 Classic** (`--aspect 16:9` / `21:9` / `4:3`).
- **Internal Scale**: Set `1x` (native 480p EFB) up to `6x` (4K+ with scale-compensated Sobel cel-outlines).
- **Trilingual Comic Overlay**: Pick Simplified Chinese (`zh_CN`), English (`en_US`), or Japanese (`ja_JP`). Original stylized 3D/logo title art (`NEW GAME`, `PRESS START`, `VIEWTIFUL JOE`) is preserved untouched per `DEC-022`.

### 4. Self-Diagnostics & Troubleshooting
- **Headless Smoke Test**: Run `vj_port.exe --smoke-test --headless --backend vulkan --aspect 16:9` to verify GPU/audio/runtime initialization without opening a window.
- **Launcher Snapshot**: Run `vj_port.exe --dump-launcher` to verify static GDI rendering.
- **MCP Diagnostics**: Run `vj_port.exe --mcp-stdio` for automated JSON-RPC 2.0 inspection.
- **Logs & Saves**: Crash reports are written to `logs/` (sanitized, zero personal paths); virtual Memory Card saves are stored in `saves/` with automatic `.bak` CRC32 rollback protection.

---

## 简体中文指南

### 1. 校验并解压便携版压缩包
1. 从 GitHub Releases 下载 `ViewtifulJoe_WinPort_v1.0.0_win64.zip` 与 `SHA256SUMS.txt`。
2. 在 PowerShell 中核对 SHA-256 校验值：
   ```powershell
   Get-FileHash .\ViewtifulJoe_WinPort_v1.0.0_win64.zip -Algorithm SHA256
   ```
   确认与 `SHA256SUMS.txt` 一致后，解压至任意具备写入权限的目录（请避免解压到只读系统目录，以便正常读写 `saves/` 与 `logs/`）。

### 2. 指定合法拥有的原版游戏镜像
1. 双击运行 `vj_port.exe`（或通过命令行 `vj_port.exe --launcher`）打开 **DEC-004 零动效静态漫画启动器**。
2. 点击 **浏览 ISO**，或直接将您合法拥有的 `GVFJ08` / `GVFE08` / `GVFP08` 镜像文件拖入启动器窗口。
3. 启动器会自动识别区域并显示对应徽章（`GVFJ08` 复活版自动标识 Sweet Mode），路径仅保存在您本地的 `config/game_settings.json` 中，不会污染 `config/game_settings.template.json`。

### 3. 配置渲染后端、宽屏画幅与中文漫画字幕
- **图形后端**：默认推荐 **Vulkan 1.3**，亦可在启动器或命令行切换为 **Direct3D 11**（`--backend vulkan` / `--backend d3d11`）。
- **画幅比例**：支持 **16:9 宽银幕**（默认）、**21:9 超宽影院**与 **4:3 经典胶片**（`--aspect 16:9` / `21:9` / `4:3`）。
- **内部分辨率缩放**：支持 `1x`（原生 480p）至 `6x` 超采样，并自动同步赛璐珞描边线宽补偿。
- **中文高清漫画覆盖层**：选择简体中文（`zh_CN`）并启用高清中文字体图集；依据 `DEC-022` 规范，标题艺术字（`NEW GAME`、`PRESS START`、`VIEWTIFUL JOE` 等）将完整保留原版美术质感。

### 4. 自检诊断与常见问题排查
- **无头烟雾自检**：运行 `vj_port.exe --smoke-test --headless --backend vulkan --aspect 16:9`，可快速验证渲染、音频与运行时核心是否就绪。
- **启动器离线截图**：运行 `vj_port.exe --dump-launcher` 生成静态启动器画面以排查高分屏显示问题。
- **MCP 自动化诊断**：运行 `vj_port.exe --mcp-stdio` 可接入 JSON-RPC 2.0 调试客户端进行帧推进、内存监视与 GX 诊断。
- **存档与日志位置**：虚拟记忆卡存档保存在 `saves/`（支持 CRC32 校验与 `.bak` 自动回滚），脱敏诊断日志保存在 `logs/`。
