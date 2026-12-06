# 第 1–7 关实盘通关与 `--mcp-stdio` 调试验证手册

> **语言**: [English](PLAYTHROUGH_VERIFICATION_RUNBOOK.md) · 简体中文  
> **参考文档**: [MCP 调试指南](DEV_MCP_DEBUGGING_GUIDE.md) · [GVFJ08 运行时状态映射](GVFJ08_RUNTIME_STATE_MAP.md) · [项目展示分镜脚本](SHOWCASE_SCRIPT.md)

本 QA 手册提供一套可复现的分步验证流程，用于在 **Vulkan 1.3** 与 **Direct3D 11** 双后端下，结合 `--mcp-stdio` 内嵌诊断接口，对合法自备的《红侠乔伊：重燃》（`GVFJ08`，Rev 0）光盘镜像执行从静态启动器 → 逐行扫描 → 标题画面 → 第 1–7 关 → Slow/Mach/Zoom 战斗 → Boss 车轮战 → 制作人员名单的全流程实盘验证。

## 1. 启动前检查与双后端命令行

请确保仓库模板 `config/game_settings.template.json` 中的 `"iso_path"` 保持为空字符串 `""`，仅通过命令行传入本地光盘镜像路径：

```powershell
# 1. 静态启动器离屏快照（DEC-004 零动效验证）
.\vj_port.exe --dump-launcher

# 2. Vulkan 1.3 无头 MCP 诊断会话（16:9 真宽屏）
.\vj_port.exe --mcp-stdio --headless --backend vulkan --aspect 16:9 --iso path/to/your_gvfj08.iso

# 3. Direct3D 11 无头 MCP 诊断会话（双后端对等复测）
.\vj_port.exe --mcp-stdio --headless --backend d3d11 --aspect 16:9 --iso path/to/your_gvfj08.iso
```

握手验证：依次发送 JSON-RPC 2.0 请求 `initialize` -> `ping` -> `tools/list`，确认全部 **22 个工具**（16 个核心工具 + 6 个扩展工具）正常注册。

## 2. 全流程分阶段验证矩阵（启动器 → 通关名单）

| 验证节点 | MCP 输入 / 触发方式 | 已验证观测锚点与预期状态 | 通过标准 |
| :--- | :--- | :--- | :--- |
| **1. 静态启动器（`DEC-004`）** | `--dump-launcher` | 检查 `960x600` 漫画风快照、零裁切、`GVFJ08` 与甜蜜模式识别及三语瞬切 | 零 Win32 定时器/动效，静态布局清晰完整 |
| **2. 冷启动与逐行扫描** | `vj_boot` -> `vj_step_frames(60)` -> `vj_inject_pad(A=0x0100, 4f)` -> 步进 `125f` -> `A=0x0100` | `vj_read_be_range(0x8030C9A0, 16)`：`major=0`、`sub=0..3`（`0x8019ED38` -> `0x801A5390`），加载 `data/card.dat` | `vj_l10n_diag` 正常拦截 Shift-JIS 提示并渲染简中 |
| **3. 徽标、片头 H4M 与标题** | 步进至 `major=3` -> 注入 `START=0x1000` -> 步进至 `major=5`（`0x05000000`） | `0x8030C9A0` 依次推进 `1 -> 2 -> 3 -> 4 -> 5`（`0x8019F848`）；`vj_gx_diag` 确认 `title.h4m` 为 `4:3` 遮罩 | `DEC-022` `StylizedArtSkip` 保留原版标题艺术字，无横向拉伸 |
| **4. 难度选择** | 在 `NEW GAME` 注入 `A=0x0100` -> 确认 `major=6` -> 注入 `A=0x0100` | 读取 `vj_read_be_u32(g_sys + 0xD4)` 解锁掩码（`0x01`/`0x02`）；调用 `vj_save_screenshot_bmp` 保存 `difficulty.bmp` | 标题纤程（`0x8019E9F8`）平滑切换至第 1 关 |
| **5. 第 1–7 关推进** | 依次推进第 1–7 关（`/core/st000mes.eff`..`st064mes.eff`，`/bgm/stage00.bkr`..`stage08.bkr`） | `g_sys + 0xB4` 帧计数持续递增；`vj_gx_diag` 显示 `target_aspect ≈ 1.778`；`vj_audio_diag` 维持 `32000 Hz` | 零崩溃、零 `GXCopyTex` 残影、`l10n_diag` 字幕稳定 |
| **6. Slow / Mach / Zoom 特效** | 分别注入 `L`（`0x0040` Slow）、`R`（`0x0020` Mach）、`Z`（`0x0010` Zoom）与攻击键 | `vj_read_be_u32(g_sys + 0xAB8)` VFX 掩码非零；`g_sys + 0x1B8C` 摄像机视野随 Zoom 收窄 | Vulkan 与 D3D11 胶片齿孔遮罩与音频变调完全一致 |
| **7. Boss 车轮战（第 6–7 关）** | 通关 Magnificent Five（`st051mes.eff`..`st055mes.eff`）与最终决战（`st060mes.eff`..`st064mes.eff`） | 持续监测 `vj_perf_telemetry` 的 P95/P99 帧耗时与 `vj_runtime_diag` 剩余 Arena 内存 | 60 fps 帧步调稳定、无内存泄漏、多阶段 Boss 行为正常 |
| **8. 通关名单与确定性回放** | 完成第 7 关进入 Credits 与结算 -> 执行 `vj_tas_control` + `vj_savestate_verify` | 比对 TAS 回放前后多区域 FNV-1a/CRC32 检查点 | 零 GPR/MEM1/ARAM 失步，Vulkan 与 D3D11 状态完全对等 |

## 3. 双后端一致性与验收签核

1. **关键帧截图比对**：在逐行扫描、标题界面（`major=5`）、难度选择（`major=6`）、第 1 关 Slow/Mach/Zoom 与暂停菜单（`START=0x1000`）处分别导出 Vulkan 与 D3D11 截图并核对一致。
2. **多比例纵横比复测**：在 `--aspect 4:3`、`--aspect 16:9` 与 `--aspect 21:9` 下重复校验第 1 关 VFX 与 FMV 播片，确认 `4:3` 黑边遮罩隔离与 2D 界面零拉伸（像素纵横比恒为 `1.0`）。
3. **发布前洁净核查**：签核前确认工作区未残留临时 `.bmp` 截图或本地 `.iso` 路径记录。
