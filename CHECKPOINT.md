# CHECKPOINT.md — Viewtiful Joe WinPort 断点记录

> 每次额度收尾 / 里程碑完成时由 Orchestrator 更新。恢复指令见文末。


## DEC-065 launcher and Revival cheats (2026-12-05)

- Implemented the 1040×680 trilingual launcher and the four default-off VI-field cheats for the local GVFJ08 revision 0 disc. DEC-065 records the verified system fields, reward mask and stage guards.
- Replayed boot, title, theater, the forest tutorial, Stage 1 combat, pause and resume. The default-off combat image matched the pre-change capture. Both Release binaries produced identical launcher dumps. The showcase copy is `media/showcase/dec065_launcher_redesign.png`.
- Both MSVC 2022 /W4 builds passed. Default local verification passed 327/327, and the run with manifest synchronization passed 328/328. Both had zero skips. The HLE, asset, unfinished-code and static-launcher audits passed.
- Repeat the capture with `build/generated_aot/Release/vj_port.exe --dump-launcher build/dec065/launcher_redesign.bmp`. The enabled and disabled playthrough observations are in `build/dec065/enabled.json` and `disabled.json`. The earlier DEC-064 performance work remains open.

## Radeon playthrough follow-up (2026-12-05, DEC-064)

- Verified the Sylvia/Joe crop against a diagnostic feedback-free render. All four filmstrip wings stayed present in 124 consecutive fields per aspect at 16:9 and 21:9. The gallery and raw analysis are registered under DEC-064.
- Verified the complete audible opening against independently decoded disc PCM and the physical headphone endpoint on the 4K desktop. One start, 2,429 latched DMA descriptors, zero underruns, zero drops and zero introduced gaps over 2 ms. Both Release binaries and 16 AOT shards rebuilt. Local CI passed 327/327 with zero skips. The audit passed.
- Three-soldier pink crate VI 3721–3870 improved from 14.080 to 11.810 ms uncapped. Stone platforms ×04 VI 6331–6480 improved from 15.762 to 12.818 ms, with 8 to 1 fields above 16.67 ms. The ×04 counter and multiple elevations do not establish four visible enemies in the same frame. The sub-10 ms four-enemy target and paced delivery at every refresh remain open.

## 4K Radeon desktop playback (2026-12-05, DEC-063)

- Verified GVFJ08 rev 0 on the active 3840×2160, 60000/1001 Hz display. The default uses 2× internal resolution with FXAA enabled and MSAA off. Boot `copy_tex` fell from 15.41 to 0.07 ms. The surface selected FIFO_RELAXED. A dedicated presentation worker used the Radeon’s second queue.
- Full opening VI 102–4959 averaged 59.943 fields/s, with 0 WinMM underruns, 0 drops and all 2,427 DMA descriptors latched. The matched pre-change replay had 3 underruns. The opening's guest PCM was byte-identical across versions.
- Stage 1 combat VI 3630–4530 improved from 55.829 to 58.852 successful presentations/s. The complete paced route went from 115 underruns to 1, with 0 drops. Uncapped 30-field totals averaged 10.46 ms with a worst window of 12.32 ms. The remaining acceptance gap is per-field delivery at every refresh. Stage 1 p99 was 30.49 ms between VI completions and 33.49 ms between driver present returns.
- At VI 4203, a 200.37 ms driver present overlapped a 268.34 ms field and exhausted the 150 ms audio reserve. The default-preset repeat measured 59.453 presents/s, 0 route underruns and 0 drops. The limiter-on, VSync-off control measured 59.953 presents/s with 0 route underruns and 0 drops.
- Both Release executables rebuilt at MSVC /W4. Local CI passed 327/327 with zero skips. Game-asset, HLE, TODO and static-launcher audits passed. The window lifecycle and Stage 1 A/V replay passed. Raw profiles and the exact windows are in `build/dec063/measurements.json`. See DEC-063 for baseline provenance and timing definitions.

## Expanded local AOT and opening playback (2026-12-05, DEC-062 amendment)

- GVFJ08 revision 0, Vulkan 2×, 16:9. The full opening at VI 102–4959 played with **0 WinMM underruns** (previously 159), 0 drops, one playback start and 0 missing DMA subframes. All 2,427 descriptors were latched once. The 16,209 captured 5 ms PCM blocks match the filtered-build recording byte for byte, including the silent tail.
- With VSync and the frame limiter off, the same 80.998 guest seconds took **49.615 wall seconds**, previously 76.659. Average production increased from 63.33 to 97.85 VI fields/s. The largest continuous loss against the real-time schedule fell from **2.988 s to 0.390 s** in the uncapped trace. The playback underrun count comes from the separate paced desktop run.
- Both MSVC 2022 Release executables rebuilt at /W4 with zero warnings and errors. The AOT library contains 5,854 functions (previously 5,025) across 16 regenerated shards compiled with /O2 /MP /W4 /WX. All 25 matched HVQM4 video decoder entries are registered. Stage 1 reached combat with zero stale DMA frames after Title, zero repeated adjacent AC blocks and up to seven active AX voices.
- Stage 1 frames 3331–3390 matched byte for byte with AOT off and on. The Release replay compared each framebuffer and register snapshot. A second replay compared serialized CPU state, 24 MiB MEM1 and 16 MiB ARAM at 66 checkpoints, including all 60 frames. Results are in `sdk-pixels/pixel-registers.json` and `sdk-state/equivalence.json` under `build/generated_aot/`. V15 tests passed 57/57, local CI passed 327/327 with zero skips, and the copyright, HLE, TODO and static launcher audits reported zero violations.
- Local evidence under `build/generated_aot/` includes `v15_aot_pipeline_report.json`, `sdk-av/verification_movie.json`, `sdk-av/verification_stage.json` and `sdk-throughput/throughput.json`. Reproduce the library with `python tools/vj_v15_aot_build_pipeline.py --iso ViewtifulJoe_Revival.iso --include-unhooked-sdk --compile`.

## Desktop A/V baseline before SDK expansion (2026-12-05, DEC-062)

The filtered 5,025-function build passed the Stage 1 Vulkan and DMA regressions on GVFJ08 rev 0. During opening video decode its physical WinMM queue first emptied at VI 422. See `build/fix_verify/throughput/throughput.json`, `build/fix_verify/verification_movie.json`, `verification_stage.json`, `visual_comparison.json` and the capture `stage1_no_43_seam.png` in that directory.

## Wave 11 基本块 AOT 实机收口（2026-12-05，DEC-061）

- GVFJ08 rev 0 的 5,025 个函数已生成并编译为 16 个分片，457,649 条可生成指令共用 92,112 个校验点。对 16 个 MSVC 目标文件的代码重定位检查确认均无 `enter_block` 调用。链接 AOT 的 Release 从 46,174,720 字节减至 42,488,320 字节。
- Vulkan 2×、16:9、关闭垂直同步和限帧，测量帧 3331–3390。原版 AOT OFF/ON 分别为 19.01/21.26 ms，PPC 为 12.555/14.610 ms。新版分别为 18.84/14.42 ms，PPC 为 12.735/7.295 ms，有效帧率为 53.1/69.3 FPS。
- 本地 CI 327/327，V15 Python 57/57，零非入口 HLE、版权与静态启动器审计通过。66 个检查点的 CPU 全字段、24 MiB MEM1 和 16 MiB ARAM 经逐字节对照一致，覆盖全部 60 个计时帧。另一次独立回放确认这 60 帧的 BMP 和 MCP 寄存器快照逐帧相同，Stage 1/VFX 标准回归的七张 BMP 也一致。
- 校验记录位于 `build/v15-block-bench/`，介绍视频用无损帧已登记在 `media/showcase/MANIFEST.md`。原始内存对照缓冲区在校验后清理。

## Wave 11 本地收口（2026-12-04，DEC-060）

- Release 解释器版本在 `build/full/Release/vj_port.exe`，本地 AOT 版本在 `build/generated_aot/Release/vj_port.exe`。同一链接版本支持 `VJ_DISABLE_AOT=1`。
- 实镜像排除 829 个 SDK 入口，5,025 个函数编成 16 个分片；分片和注册表的磁盘 SHA-256 均与清单一致。生成库位于 `build/generated_aot/vj_aot_generated.lib`。
- V15 Python 56/56、独立 C++ 3/3、本地 CI 327/327。真实 ISO 的 Stage 1 基准与 AOT 对照七张截图全部一致，难度选择和帧计数推进检查通过。锁步样本为两个真实函数、八个用例。
- 证据见 `build/generated_aot/v15_aot_pipeline_report.json`、`build/v15-ci-verified.json`、`build/v15-lockstep/report.json` 与 `build/v15-stage1/frames/manifest.json`。没有上传或提交本地派生文件。

## 当前阶段

- **Wave 10（`VjV14`，`result0075`～`result0078`）已按 `DEC-050` 完成本地初验 → Codex CLI 深度 Debug 修复 → 实机 M5 拼图归档与门禁聚合**。
- **DEC-051 发布门禁已推进至 `6 / 7 PASS`（`LOCKED` 仅余最后 1 项）**：
  - ✅ MSVC x64 C++20 `/W4`（0 错误 0 警告）+ 离线 CI **`325 / 325 PASSED`**（0 失败 0 跳过）
  - ✅ `ngc_audit` **0 违规**（5,854 HLE 入口 + 73 Phase 4 锚点 + 零动效静态启动器 + 零版权）
  - ✅ Vulkan 1.3 窗口 60 FPS 门禁 **PASS**（p50=15.886ms / 16.001ms，0% 丢帧，112 原地简中字形）
  - ✅ M1–M5 Vulkan 1.3 展示清单 **PASS**（已归档 `media/showcase/m5_vulkan_stage1_showcase_2x2.png` 并登记 `SC-M5-02`，`vj_v14_vulkan_m5_showcase_assembler.py` 返回 `PASS`）
  - ✅ Phase 5 净室模板回流归档 **PASS**（`build/phase5_cleanroom_backport.zip`，12 源码 + 1 清单，0 拒绝，确定性 SHA-256 `602a1c9eed363f198c903b6141732ae476a8dd1583559ba2cd66161e7bd91a38`）
  - ✅ Git 洁净预检 **PASS**
  - ⏳ **唯一剩余阻塞**：`vulkan_vwatch_6pillar`（实机已突破 Stage 1 `×03` 清场并推进至 `×04` 区域 `X_world=5856.99`，尚待继续越过 `×04` 抵达 Captain Blue 获取 V-Watch 并实测 Slow/Mach/Zoom 16:9 & 21:9 激活）

## 桌面帧耗时与片头 DMA 实测（2026-12-04，DEC-058）

- 同一 GVFJ08 输入、AMD Radeon、窗口 Vulkan 1.3、2 倍内部分辨率、4× MSAA、关闭垂直同步。Stage 1 连续 30 个 MCP 步进帧平均 21.31 → 17.97 ms，P95 为 23.78 → 20.29 ms。独立追踪的 PPC 分项为 16.43 → 12.10 ms，包含嵌套客体与部分 HLE 工作。基线的 30 次 VI 等待及 30 次 GX 显示复制对应 60,035,746 次解释器分派，主线程单次步进约 70 万条指令。
- 不依赖镜像的 70 万指令混合基准用 7 组交替前后测，耗时中位数 5.5002 → 4.5727 ms，状态摘要一致。缓存与通用解码等回归共 1,661 项断言。本地 MSVC x64 C++20 /W4 构建零错误、零警告。离线 CI 325/325，零失败、零跳过，NGC 审计零违规。
- 相同片头输入到第 481 个 VI 场时，非零声道采样由 0 增至 258,197，AX 活动声部为 0，削波为 0。普通桌面窗口 28.75 秒内完成 1,153 个 VI 场，WinMM 接收 1,325,520 个立体声帧，欠载及满队列丢包均为 0。未测影片画面与扬声器输出之间的端到端偏移。
- 对照图已登记为 SC-M5-03。复测报告见 `build/astra_perf_audio_ci.json`，本地原始帧耗时、WinMM 及构建日志在 `build/astra/`。后续从同一 Stage 1 输入继续定位嵌套客体执行开销，8 ms PPC 及稳定 60 FPS 指标仍未达到。

## GX 合批与 PPC 预解码离线验收（2026-12-04）

- DEC-057 合并相邻同状态透视绘制，按原绘制边界识别正交 HUD/VFX。PPC 按原始指令字校验缓存。回归覆盖裁剪状态变化、正交绘制边界、客体别名自改写及内存重置。
- 760,000 条指令基准为 3.028 → 2.715 ms，状态摘要一致。基准记录见 `build/perf_final/timings.log`。
- MSVC C++20 /W4 直接构建零错误、零警告。离线 CI 325/325，零失败、零跳过，NGC 审计零违规。日志与报告见 `build/perf_final_build.log`、`build/perf_final_ci.json`。
- 恢复时用 DEC-051 的 Vulkan 1.3 窗口配置复测 Stage 1 同一游戏场景，记录帧耗时及 `ppc`、`flush_vk` 分项，核对 HUD/VFX 边界。

## GX FIFO 与 PPC 热路径离线验收（2026-12-04）

- DEC-056 已完成代码优化与离线验收。完整 MSVC C++20 /W4 构建为零错误、零警告，本地 CI 325/325 通过，零失败、零跳过。构建清单各 318 项对齐，NGC 审计零违规。
- 合成输入的前后输出摘要一致。1,800 个 GX 绘制批次从 42.75 ms 降至 2.35 ms，760,000 条 PPC 指令从 4.93 ms 降至 3.06 ms。窗口 Vulkan 目标（FIFO < 5 ms、PPC < 7 ms）待按原实机工作负载复测。
- 日志与报告见 build/perf_opt_build.log 和 build/perf_opt_ci.json。

## Wave 10 离线验收（2026-12-04）

- MSVC x64 C++20 `/W4` 零错误、零警告，桌面接线测试通过。本地 CI 325/325，零失败、零跳过。NGC 审计覆盖 5,854 个 HLE 入口、73 个锚点及静态启动器，零违规。三个 CLI 模拟自测与未挂载镜像的 MCP 契约烟雾测试通过。
- `build/phase5_cleanroom_backport.zip` 含 12 个源码文件和 1 份清单，零拒绝。两次生成的 SHA-256 均为 `602a1c9eed363f198c903b6141732ae476a8dd1583559ba2cd66161e7bd91a38`。报告为 `build/wave10_ci_codex.json`、`build/wave10_ngc_audit.json` 和 `build/phase5_cleanroom_backport.json`。

## Wave 9 本机验收（2026-12-04）

- MSVC x64 C++20 `/W4` 构建为零错误与零警告。本地 CI 324/324 通过，零失败与零跳过。CMake、批处理与 CI YAML 各 317 项对齐。日志与报告为 `build/wave9_msvc_final.log`、`build/wave9_ci_codex.json`。
- NGC 审计为零违规，覆盖 5,854 个入口、73 个锚点与零动效启动器。净室扫描为 12 项批准、零拒绝，含四个 Wave 9 文件，模板 `iso_path` 为空。实机原始素材、ISO 和 REA 证据留在 Git 忽略范围。
- Vulkan 窗口性能门禁通过。逐行扫描和稳态标题菜单各有 30 个有效输出，p50/p95/p99 分别为 15.886/18.131/19.765 ms 和 16.001/18.663/19.304 ms，两段丢帧率均为 0。简中逐行扫描计数为 112 个翻译字形纹素与零文字覆层。见 `build/wave9_live/perf_final/`。
- Vulkan 硬件离屏 16:9 与 21:9 均通过 4/6 支柱。每组 24 轮、1,104 个游戏内战斗帧，合计 6 次能力探针的按下和释放均保留 `0x8000`。×03 清场和 Slow/Mach/Zoom 激活尚待证实。两组接缝检查均通过，AX 每组 4,446,486 个非零采样、175,642 个软限幅采样、零削波，峰值 0.995，4,661 个运行时步进内零进程崩溃。见 `build/wave9_live/vwatch_final/`。
- 已将标题菜单、简中逐行扫描及两组森林实拍登记到 `media/showcase/MANIFEST.md`。CI4 采集中的 67 个哈希均待绑定，本轮无已绑定条目及拒绝条目。工作清单在 `build/wave9_live/binder/`。DEC-051 汇总在 `build/wave9_live/release/`。
- 本机思源服务未连接，沿用仓内移植经验文档。当前 Git 仓库无远端，GitHub Actions 远端运行待核验。

## Wave 9 (`VjV13`) 派发清单（`WAVE9_VERIFIED=6 BAD=0`）
- `work0069`：`tools/vj_v13_vulkan_60fps_gate.py` + 单测（`DEC-051` Vulkan 单主力 60 FPS 门禁，D3D11 标 `FROZEN_BY_DEC051`）
- `work0070`：`tools/vj_v13_vulkan_vwatch_driver.py` + 单测（Vulkan 16:9/21:9 Stage 1 `×03` 长程清场 + V-Watch Slow/Mach/Zoom + AX 软限幅校验）
- `work0071`：`src/runtime/vj_v13_vulkan_host_wiring.{hpp,cpp}` + 单测（统一接线 `VjV12VWatchVfxGuard` + `VjV12DesktopHudHotkeys` + 59.94Hz 帧节拍补偿 + AX 软限幅遥测）
- `work0072`：`tools/vj_v13_ci4_hash_binder.py` + 单测（67 项实机 CI4 哈希分阶段绑定与原地汉化覆盖审计器）
- `work0073`：`src/runtime/vj_v13_cleanroom_savestate_base.{hpp,cpp}` + `src/launcher/vj_v13_cleanroom_launcher_settings.{hpp,cpp}` + 单测（零 `GVFJ08`/零 `0x80xxxxxx` 净室通用模板模块，消除 3 项反哺拦截）
- `work0074`：`tools/vj_v13_vulkan_release_assembler.py` + 单测 + `docs/V13_VULKAN_RELEASE_READINESS.md`（`DEC-051` Vulkan 单主力终审发布门禁与发布手册）

## Wave 8 本机验收（2026-12-04）

- `scripts/vj_build_windows.bat` 使用本机 MSVC x64 直编路径，C++20 `/W4` 零错误、零警告。`build/wave8_ci_codex.json` 为 322/322 通过，零失败、零跳过，三端构建清单 315/315/315 对齐。
- NGC 审计通过，核验 5,854 个入口和 73 个锚点。启动器静态审计零违规，词库检查 23,718 条零错误、零警告。Wave 8 的 80 条补丁在三语合并字典中逐条匹配。
- 双端原位简中逐行扫描实拍登记在 `media/showcase/MANIFEST.md` 的 `SC-M1-03/04` 与 `SC-M4-04/05`。双端森林同帧对照登记在 `SC-M3-05/05b/06/06b`。窗口模式 D3D11 报告 DXGI 遮挡。Vulkan 开机阶段 p50 为 16.716 ms，逐行扫描确认后 p50 为 16.932 ms，高于 16.80 ms 预算。原始记录在 `build/wave8_live/perf_verified/`。
- V-Watch 四组矩阵均完成，合并通过 3/6 支柱。通过项为简中逐行扫描、Stage 1 教学退出和双端森林同帧接缝校验。四组均记录森林玩法步进 256 帧、12 次能力探针均未激活，尚未确认 ×03 清场。AX 每组记录 3,161,406 个非零采样，软限幅仍待独立验证。报告在 `build/wave8_live/vwatch_verified/`。
- 多阶段采集覆盖六个目标阶段，FST 共 128 个匹配容器，67 个未映射 CI4 哈希，零已绑定条目。独立 ISO 解析与 MCP 的 FST 集合一致。报告在 `build/wave8_live/harvest_verified.json`。
- 模板净室扫描 9 项通过、3 项拒绝。快速存档头文件及实现包含游戏专属配置，启动器设置实现包含游戏 ID。模板 `iso_path` 为空。报告在 `build/wave8_live/backport/`。
- 发布汇总在 `build/wave8_live/release/`，状态为 `LOCKED`。思源服务离线，沿用本仓历史经验文档。GitHub 托管流水线需在配置远端后验证。
- 下一步从实机森林 Combat HUD 继续采样并确认 ×03 锁区清敌与 V-Watch 能力转换。用可见且未遮挡的 D3D11 窗口重测呈现，并验证 AX 软限幅；满足证据门禁后再进入模板反哺与首次发布。

## 本轮最新完成（`DEC-048` Wave 8 `VjV12` 8 批终局解锁与 Phase 5 收尾派发）
- [x] **精准定位剩余高优先级缺口并完成 Wave 8 (`work0061`～`work0068`) 原子投递（`WAVE8_VERIFIED=8 BAD=0`）**：
  - `work0061`：`tools/vj_v12_vwatch_unlock_driver.py` + 单测（解锁剩余 3/6 支柱：兼容 `overlay_text_count == 0` 真原地汉化的 ProgScan 校验 + Stage 1 `×03` 锁区清敌 + V-Watch Slow/Mach/Zoom 双端采图）；
  - `work0062`：`tools/vj_v12_dual_backend_60fps_gate.py` + 单测（NTSC 59.94Hz `16.80ms` p50 校准 + 跳过开场全黑淡入帧 + D3D11 `DXGI_STATUS_OCCLUDED` 显式感知）；
  - `work0063`：`tools/vj_v12_mes_eff_live_harvester.py` + 单测（多阶段轮询 `l10n_diag.unmapped_candidates`，补全 34 份 `/core/*mes.eff` CI4 TPL 原地汉化哈希绑定模板）；
  - `work0064`：`src/gfx/vj_v12_vwatch_vfx_guard.{hpp,cpp}` + 单测（Slow / Mach Speed / Zoom In 16:9 & 21:9 胶片遮罩与卡通描边双端共享守护器）；
  - `work0065`：`assets/locales/patches/vj_patch_v12_vwatch_combat_ui.json` + 单测（+80 对称三语 V-Watch 觉醒/战斗/桌面 UX 漫画词库补丁）；
  - `work0066`：`src/runtime/vj_v12_desktop_hud_hotkeys.{hpp,cpp}` + 单测（零动效 F5/F9/F10/F11/F12 快捷键与静态诊断条状态机）；
  - `work0067`：`tools/vj_v12_template_backport_verifier.py` + 单测（Phase 5 `ngc-winport-template` 净室反哺校验器）；
  - `work0068`：`tools/vj_v12_final_release_assembler.py` + 单测 + `docs/V12_SKILL_EVOLUTION_AND_RELEASE_CHECKLIST.md`（终审发布门禁聚合 + `ngc-winport-kit` Skill 演进总结）。

## 本轮早前完成（`DEC-047` Wave 7 `VjV11` 合入 + Codex CLI 全仓 Debug 与 GPU 硬件加速）
- [x] **Wave 7 (`result0051`～`result0060`, 30 份文件) 零冲突合入与三端构建对齐（`313/313/313`）**：校验全部 `00_DONE_REPORT.json`（`status=DONE`, `protected_files_touched=[]`），完成 8 个 C++20 模块与单测在 `CMakeLists.txt`、`scripts/vj_build_windows.bat` 及 CI YAML 的注册与 `vj_all.rsp` 归档，并修复 `vj_ppc_runtime.hpp` 反哺地址字面量检查。
- [x] **Codex CLI (`gpt-6.2-sol` High) 全仓 Debug 与双后端 GPU 硬件加速**：
  - 解耦 `GXCopyTex` 抓帧与 `Present`，Vulkan 命令缓冲/提交失败安全恢复，双后端安全延迟 Resize；H4M/GX Present 去重严格绑定 VI 场；本地化光栅器单次注册并暴露未映射 CI4 候选；修复调色板切换/EFB 拷贝陈旧贴图复用，清零全部 MSVC `/W4` 警告（**0 错误 0 警告**）。
  - Vulkan 1.3 持久映射每帧几何/Uniform/上传缓冲动态扩容 + Fence 后描述符集回收与池水位门禁；D3D11 `WRITE_DISCARD` 几何缓冲动态扩容 + D3D11.1 常量区间流式更新；双端统一有界 LRU 纹理缓存、硬件适配器/MSAA/状态/缓存/绘制统计与全硬件混合/逻辑运算/MSAA Resolve/FXAA/Gamma/胶片特效管线。
- [x] **最终全绿验收**：`build/wave7_ci_final.json` **`320/320 PASSED`**、`tools/ngc_audit.py . --check-todos --check-launcher-static` **`passed: true`**（5,854+73 锚点 0 违规）、`tools/vj_v11_mes_hash_harvester.py` 实机采出 34 个 `/core/*mes.eff`、`build/wave7_forest_film_verification.json` 证实双端 16:9 Stage 1 接缝评分 **`0.679 -> 0.025`**（`PSNR 80.03 dB`）。

## 本轮早前完成（`DEC-046` Vulkan 1.3 真窗口 60 FPS 破局 + 根治全屏乱码）
- [x] **根治 Vulkan 1.3 窗口黑屏死机并提速至满速 60 FPS（`16.7 ms/f`）**：
  - 修复 `src/gfx/vj_vulkan_host.cpp` 中 `if (!headless_)` 内局部 `vk::VkSemaphore sig_sem` 导致的 `si.pSignalSemaphores` 悬空指针（MSVC `/O2` 窗口帧死锁元凶）；
  - 用有限超时 `vkWaitForFences` 替代 `vkQueueWaitIdle`，`WM_SIZE` 延迟到 `Idle` 态重建三缓冲 `FIFO` 交换链，窗口模式回读直读自有 `efb_resolved_img` 并申请 `HOST_VISIBLE | HOST_CACHED | HOST_COHERENT`；
  - 真窗口 MCP 实测（`--mcp-stdio --windowed --backend vulkan --aspect 16:9`）：**`boot 230ms`、`16.7 ms/f`（60.0 FPS）、零死机、零超时**。
- [x] **根治全页面 `"0x..."` 乱码与 D3D11 Post-`Present` 污染**：
  - 修复 `src/runtime/vj_runtime_host.cpp` `decode_fn` 中 `lookup_entry_text(hkey)` 未命中回退返回 `"0x..."` 导致全游戏贴图被替换成 `"0x..."` 乱码的 Bug；
  - 修复 `src/gfx/vj_d3d11_host.cpp` 窗口模式 `capture_framebuffer_rgba8()` 改读自有 `efb_resolved_tex_` + 持久化 Staging 纹理（不再读 `Present` 后的 `DISCARD` 后缓冲），移除 `present_xfb_to_gfx_backend` 每帧多余回读；
  - `run_desktop_interactive_loop()` 启用 `timeBeginPeriod(1)` + 59.94Hz VI Retrace 精准节拍。
- [x] **MCP 真窗口目视验收**：[01_boot_progscan.png](file:///C:/gemini%20projects/Viewtiful%20Joe/build/mcp_debug/vulkan/01_boot_progscan.png) 与 [02_after_progscan.png](file:///C:/gemini%20projects/Viewtiful%20Joe/build/mcp_debug/vulkan/02_after_progscan.png) 均显示清晰完整的原生原地中文（零乱码、零黑框、零日文透底）。

## 本轮早前完成（`DEC-045` MCP 闭环自调试 + 真正原地汉化 + 性能修复）
- [x] **内嵌 MCP 升级与实机闭环调试**：
  - `src/runtime/vj_main.cpp` 新增 `--windowed`（支持 `--mcp-stdio --windowed` 保持真实可见桌面窗口，每帧泵送消息队列）；
  - 通过 `--mcp-stdio` 实机控制 `vj_port.exe` 完成双端（D3D11 + Vulkan 1.3）截图与诊断闭环。
- [x] **真正原地汉化（彻底去除黑底覆盖图层）**：
  - `src/runtime/vj_dolphin_hle.{hpp,cpp}`：修正 `OSGetFontTexel` I4 瓦片跨度（`tile_stride = stride / 2` 消除字形横切），直接在原版 I4 字形缓冲内使用 `Microsoft YaHei` Bold 光栅化中文译文（并严格按原字槽数防越界），`assets/locales/zh_CN.json` 首行精简至 17 字零截断；
  - `src/runtime/vj_runtime_host.cpp`：彻底移除 `append_l10n_overlays()` 的系统字黑底覆盖框（`overlay_text_count = 0`），并在 Vulkan/D3D11 共享 `decode_fn` 接入 `*mes.eff` 贴图哈希原地替换为透明底高清中文漫画 RGBA8 纹理；
  - MCP 实拍 [01_boot_progscan.png](file:///C:/gemini%20projects/Viewtiful%20Joe/build/mcp_debug/vulkan/01_boot_progscan.png) 与 [02_after_progscan.png](file:///C:/gemini%20projects/Viewtiful%20Joe/build/mcp_debug/d3d11/02_after_progscan.png) 目视验证：零黑框、零日文透底、清晰完整原生中文。
- [x] **双后端帧率优化**：
  - `VjRuntimeHost` 改为按需延迟 GPU 回读（`fb_readback_dirty_`），`Win32VulkanHost` 复用持久化映射 `readback_buf` 消除每帧 14.7 MB `vkAllocateMemory`/`vkFreeMemory`；
  - D3D11 (`2562×1440 4x MSAA`) 达 **`15.3–17.5 ms/f` (~58–65 FPS)**，Vulkan 1.3 从 `165.7 ms/f` 提速至 **`76.9 ms/f` (>2.15×)**。

## 本轮早前完成（`DEC-044` 桌面启动修复）
- [x] **定位并修复 `vj_port.exe` 桌面无法启动的 3 处根因**：
  - `src/runtime/vj_main.cpp`：放行 `--desktop-playable` / `--input-profile` / `--playability-guard` / `--quick-savestate-dir` 参数，并在桌面启动（双击启动器点击 LAUNCH 或直接传 `--iso`/`--desktop-playable`）时进入实时交互主循环，不再步进 1 帧后秒退；
  - `src/runtime/vj_runtime_host.{hpp,cpp}`：实现 `run_desktop_interactive_loop()`（初始化真实可见 Vulkan 1.3 / D3D11 窗口、每帧轮询 XInput/WinMM 级联手柄与 WASD/JKL 键盘、`2,000,000` 指令/帧预算 + 60Hz 帧率节拍、缺 ISO 时弹出清晰提示框）；
  - `src/runtime/vj_iso_reader.cpp`：扩展 `auto_detect_iso_in_dir("")` 向上最多回溯 4 级父目录，直接双击 `build/full/Release/vj_port.exe` 也可自动挂载根目录的 `ViewtifulJoe_Revival.iso`。
- [x] **编译与验证**：`vj_port.exe` 零错误零新增警告构建完成，`--desktop-playable --smoke-test --headless` 与子目录自动挂载 ISO 均通过。

## 本轮早前完成（`DEC-043` `Wave6_V6_SurgicalFinalUnlock` `result0046`～`result0050` 一次 312/312 全绿）
- [x] **门禁预审、零冲突合入与 `vj_main.cpp` 正式接线（5 批 11 份文件，`5/5` 预审全过）**：
  - `VjV10HostCliBinder` 已接入 `src/runtime/vj_main.cpp`（绑定 `VjV9DesktopPlayabilityController`，默认 Read-Only Shadow Mode，传 `--desktop-playable` 启用桌面可玩增强）；
  - 修补 `tools/vj_v10_six_pillar_live_driver.py` 的 BMP24->PNG 自动转换与 `max_insns_per_frame` 参数名（7/7 单测全绿）；
  - 新增 18 项 v10 Python 单测与 4 个 `--mock-self-test` 全绿。
- [x] **全量构建、一次 `312/312` CI 与 Phase 5 前置资产落地**：
  - `scripts/vj_build_windows.bat` MSVC x64 C++20 Release 编译链接 0 错误零新增告警；
  - `tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v10_wave6_merged.json`：**`312 / 312 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `305/305/305`、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` `7,794` 对称、`python_unittest` `423/423 OK`）；
  - `tools/vj_v10_showcase_finalizer.py` 拼接产出 `media/showcase/m3_vk_vs_d3d11_16x9_split.png`（`3422x960`）并确认 `MANIFEST.md` `15/17` 已采图；
  - `tools/vj_v10_phase5_distiller.py` 产出零本地路径草稿 `build/siyuan_gvfj08_distill.md` 与 `build/skill_evolution_lessons.md`；
  - `tools/vj_v10_git_release_preflight.py` 确认 `gitignore_ok=true`、`settings_template_rule1_ok=true`、`ci_summary_ok=true`，诚实保持 `ready_for_first_git_push=false` 待最终实机拍板。

## 本轮早前完成（`DEC-042` `Wave5_V6_FullVWatchAndPhase5Prep` `result0036`～`result0045` 一次 311/311 全绿 + 双端 3D 零接缝实证）
- [x] **门禁预审与零冲突合入（10 批 26 份全新文件，`vj_v3_playable_readiness_gate.py` `10/10` 全过）**：
  - 5 组 C++20 模块 + 单测（10 个 `.cpp` 零告警）：`VjV9DesktopPlayabilityController`、`VjV9FinalRenderFacade`、`vj_recomp_v9_master_dispatch`（Slice #10）、`VjV9SoakTelemetryRecorder`、`VjV9PauseQuickMenu`（零动效）；
  - `+60` 三语补丁 `vj_patch_v9_desktop_ux_credits.json`（合并前后双幂等通过），主词典增至 **`7,794 / 7,794 / 7,794`**（`vj_locale_glossary_lint` `23,478` 条 0 错误 0 警告）；
  - 4 套工具与文档：`tools/vj_v9_full_vwatch_live_driver.py`、`tools/vj_v9_release_gate_auditor.py`、`tools/vj_v9_template_backport_packager.py`（`--dry-run` 检出 5 份净室模块）、`docs/V9_RELEASE_NOTES_AND_PLAY_GUIDE.md` + `tools/vj_v9_doc_release_lint.py`（0 违规）。
- [x] **全量构建、一次 `311/311` CI 与真实 ISO 双后端（Vulkan 1.3 `16:9` + D3D11 `21:9`）实机突破**：
  - 同步 4 个子目录 `CMakeLists.txt`、`tools/vj_sync_build_manifests.py --apply` 与 `scripts/vj_build_windows.bat`，MSVC x64 C++20 Release 全量编译 0 错误；
  - `tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v9_wave5_merged.json`：**`311 / 311 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `304/304/304`、`ngc_audit` 5,854+73 锚点 0 违规、`python_unittest` `405/405 OK`）；
  - 实机 `tools/vj_v9_full_vwatch_live_driver.py` + `tools/vj_v9_release_gate_auditor.py`（报告 `build/v9_release_gate_report.md`）：
    - `ci_verify_ok: true` (`311/311`)、`settings_template_rule1_ok: true`、`showcase_manifest_ok: true`；
    - **双端（Vulkan 16:9 + D3D11 21:9）同时实机 PASS**：`stage1_cutscene_and_tutorials`（`fovy_ge_45`, `tutorial_fovy_seen`, `free_practice_exited`）、`dual_backend_widescreen_seam_parity`（实机 3D 森林帧零 4:3 竖向接缝：`delta 6.09/2.62` & `7.97/2.16`）、`audio_soft_limiter_and_zero_crash_soak`（`mixed_frames=18896, clipped=0`）；
    - `phase5_and_git_release_unlocked` 诚实保持 `false`（待补齐标题瞬态判定 + 清完 `×03` 锁区获取 V-Watch 变身解锁 6/6）。

## 本轮早前完成（`DEC-041` `Wave4_V6_CalibratedLiveAndRecomp` `result0026`～`result0035` 一次 306/306 全绿）
- [x] **门禁预审与零冲突合入（10 批 28 份全新文件，`vj_v3_playable_readiness_gate.py` `10/10` 全过）**：
  - 8 组 C++20 模块 + 单测：`VjV8ShaderUniformBridge`（0 C4324）、`vj_recomp_v8_boss_enemy_ai`（Slice #7）、`vj_recomp_v8_player_vwatch_fsm`（Slice #8）、`vj_recomp_v8_pad_card_exi`（Slice #9）、`VjV8LauncherSettingsModel`（零动效）、`VjV8AudioRingResiliency`、`VjV8ComicBubbleAtlas`、`VjV8RegionIsoAdapter`；
  - 2 套纯标准库工具：`tools/vj_v8_calibrated_live_driver.py` 与 `tools/vj_v8_release_readiness_pack.py`（新增 8 项 Python 单测与双 `--mock-self-test` 全绿）。
- [x] **全量构建、一次 `306/306` CI 与真实 ISO 双后端实机驱动验证**：
  - 同步 5 个子目录 `CMakeLists.txt`、`tools/vj_sync_build_manifests.py --apply` 与 `scripts/vj_build_windows.bat`（补齐 `vj_all.lib` 归档与 8 项 `test_*v8*.exe` 链接），MSVC x64 C++20 Release 一次零错误零新增告警编译通过；
  - `tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v8_wave4_merged.json`：**`306 / 306 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `299/299/299`、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` `7,734` 对称、`python_unittest` `395/395 OK`）；
  - 真实 ISO 双后端校准驱动实测（`ViewtifulJoe_Revival.iso`）：Vulkan 1.3 `16:9`（`min_non_black_ratio=0.6308`）与 D3D11 `21:9`（`min_non_black_ratio=0.4795`）均跑通 `observed_majors=[0..6]`、`mixed_frames=4405, clipped=0`，D3D11 `21:9` 实现 **`3/6` 实机支柱 PASS**；`tools/vj_v8_release_readiness_pack.py` 校验 `settings_template_rule1_ok=true` 并产出 `build/v8_release_candidate_draft.md`，`phase5_and_git_release_unlocked` 诚实保持 `false`。

## 本轮早前完成（`DEC-040` `Wave3_V6_LiveWiringAndRecomp` `result0016`～`result0025` 一次 298/298 全绿）
- [x] **门禁预审与零冲突合入（10 批 28 份全新文件，`vj_v3_playable_readiness_gate.py` `10/10` 全过）**：
  - 8 组 C++20 模块 + 单测：`VjV7LiveRuntimeWiringPack`、`VjV7DualBackendRenderPack`、`vj_recomp_v7_stage_vfx_cam`（Slice #4）、`vj_recomp_v7_ax_dvd_stream`（Slice #5）、`vj_recomp_v7_gx_mtx_lighting`（Slice #6）、`VjV7FramePacerSync`（108,000 帧模拟压测）、`VjV7QuickSavestateMgr`、`VjV7LiveSubtitleEngine`；
  - 2 套纯标准库 QA 工具：`tools/vj_v7_live_vwatch_driver.py` 与 `tools/vj_v7_playable_qa_suite.py`（双双通过 `--mock-self-test`）。
- [x] **全量构建、一次 `298/298` CI 与真实 ISO 双后端 QA 验收**：
  - 同步 4 个子目录 `CMakeLists.txt`、`tools/vj_sync_build_manifests.py --apply` 与 `scripts/vj_build_windows.bat`（补齐 `vj_all.lib` 归档与 8 项 `test_*v7*.exe` 链接），MSVC x64 C++20 Release 一次零错误编译通过；
  - `tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v7_wave3_merged.json`：**`298 / 298 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `291/291/291`、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` `7,734` 对称、`python_unittest` `387/387 OK`）；
  - 真实 ISO 双后端 QA：`tools/vj_v7_playable_qa_suite.py --port-exe build/full/Release/vj_port.exe --iso ViewtifulJoe_Revival.iso --backends d3d11,vulkan --aspects 16:9` 产出 `build/v7_live_qa/QA_REPORT.md`：`dual_backend_widescreen_seam_parity` 实机 **PASS**（D3D11 + Vulkan 1.3 零 4:3 竖向接缝），其余 5 项实机支柱待校准驱动帧步进至 Stage 1 `×03` 锁区与 V-Watch 后解锁，`Phase 5 & Git Release Gate` 保持 **LOCKED**。

## 本轮早前完成（`DEC-039` `Wave2_V6_LivePlayable` `result0006`～`result0015` 全量合入 · `290/290` 全绿）
- [x] **全量审查与合入 10 批 v6 交付物（26 份全新零冲突文件、0 覆盖、0 `.gdoc`、0 BOM、0 版权资产）**：
  - 6 组 C++20 模块 + 单测：`VjV6LiveHostBridge`、`VjV6WidescreenCameraGuard`、`VjV6ActiveVfxCompositor`、`VjV6FiberDvdWatchdog`、`VjV6DesktopInputProfiles`（零动效）、`VjV6ToonRampParityVerifier`（修复 `test_v6_live_host_bridge.cpp` 样例正交 `512x448` 投影矩阵与平铺 UV）；
  - 2 批三语词库补丁：`vj_patch_v6_stage1_3_bosses_shop.json`（+80）与 `vj_patch_v6_stage4_7_finale_modes.json`（+80），一次零错合并至 **`7,734 / 7,734 / 7,734`** 对称词条（`vj_locale_glossary_lint --patches-dir _none` `23,298` 条 `0` 错误 `0` 警告）；
  - 2 套纯标准库工具：`tools/vj_v6_campaign_playtester.py`（`--mock-self-test` 返回 `overall_ok: true`）与 `tools/vj_v6_showcase_assembler.py`（生成 `media/showcase/vj_v6_architecture.svg`）。
- [x] **全量构建、`290/290` CI 与双后端实机 ISO 回归验收**：
  - 同步 `src/{gfx,runtime,launcher}/CMakeLists.txt`、`tools/vj_sync_build_manifests.py --apply` 与 `scripts/vj_build_windows.bat`（补齐 `vj_all.lib` 归档与 6 项 `test_v6_*.exe` 链接），MSVC x64 Release 编译链接 0 错误通过；
  - `tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v6_wave2_merged.json`：**`290 / 290 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `283/283/283`、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` 7,734 对称、`python_unittest` `383/383 OK`）；
  - 实机 ISO 验证：`tools/vj_mcp_regression.py --port-exe build/full/Release/vj_port.exe --iso ViewtifulJoe_Revival.iso --stage1-vfx --backend d3d11|vulkan --aspect 16:9` 双端均返回 `ok: true`；`tools/vj_v6_campaign_playtester.py` 实机 `--mcp-stdio` 握手通过，`tools/vj_v3_playable_readiness_gate.py` 诚实保持 `phase5_and_git_release_unlocked: false`。

## 本轮早前完成（`DEC-038` `Wave1_V3_LiveFirst` `result0001`～`result0005` 验收合入 · `284/284` 全绿）
- [x] **全量审查与合入 5 批 v3 交付物（15 份全新零冲突文件、0 覆盖、0 版权资产、0 `.gdoc`）**：
  - `result0001`：`src/gfx/vj_v3_film_grain_widescreen.{hpp,cpp}` + `tests/vj/test_v3_film_grain_widescreen.cpp`，并按 `manifest.json` 3 行委托接入 `src/gfx/vj_host_common.hpp::classify_ortho_vfx_batch`（修正第 6 步重复噪声条件，保护 `128x128 IA8` 非重复 UV 聚焦遮罩为 `ZoomSpotlightMask`）；
  - `result0002`：`tools/vj_v3_stage1_vwatch_playtester.py` + `tests/vj/test_vj_v3_stage1_vwatch_playtester.py`（`--mock-self-test` 返回 `overall_ok: true`）；
  - `result0003`：`src/l10n/vj_v3_live_combat_l10n_bridge.{hpp,cpp}` + `tests/vj/test_v3_live_combat_l10n_bridge.cpp` + `assets/locales/patches/vj_patch_v3_stage1_tutorials_combat.json` + `tests/vj/test_locale_patch_v3_stage1.py`（修正 3 处 `蓝色队长` -> `蓝队长` 并补齐 `"entries"` 映射，合并后三语对称词条达 **`7,574 / 7,574 / 7,574`**）；
  - `result0004`：`src/runtime/vj_v3_playability_input_audio_guard.{hpp,cpp}` + `tests/vj/test_v3_playability_input_audio_guard.cpp`；
  - `result0005`：`tools/vj_v3_playable_readiness_gate.py` + `tests/vj/test_vj_v3_playable_readiness_gate.py`。
- [x] **全量构建与 `284/284` CI 终验**：
  - 同步 `src/{gfx,l10n,runtime}/CMakeLists.txt`、`tools/vj_sync_build_manifests.py --apply` 与 `scripts/vj_build_windows.bat`（补齐 `vj_all.lib` 归档与 3 项 `test_v3_*` 链接），MSVC x64 Release 全量编译链接 0 错误通过；
  - `tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_v3_wave1_merged.json`：**`284 / 284 PASSED`（`0` 失败、`0` 跳过）**（`build_manifest_sync` `277/277/277`、`ngc_audit` 5,854+73 锚点 0 违规、`validate_locales` 7,574 对称词条、`vj_locale_glossary_lint --patches-dir _none` `22,818` 条 0 错误 0 警告、`python_unittest` `371/371 OK`、全部 277 个 C++20 目标全绿）。
- [x] **暂停待命**：尚未执行新一轮实机 ISO 采图（待用户发布新的网页端任务启动提示词或指示继续实机 `vj_v3_stage1_vwatch_playtester.py` 实测）。

## 本轮早前完成（`DEC-037` Stage 1 互动教学破局与森林自由战斗长跑验证）
- [x] **精准破案 `VJ01/06` / `VJ02/06` 互动闪避教学与过场跳过机制**：
  - 实测确认 `GVFJ08` 跳过实时 3D 过场按键为 **`Z` (`0x0010`)**；
  - 反汇编定位 `0x80194E58`（`VJ01/06` 卡片状态机）证实其为原版互动闪避教学：`0x80194F7C` 等待 `DOWN` (`0x00040004`) 闪避并播放 `~160` 帧收尾后切入 `VJ02/06`（需 `UP` 闪避），随后进入自由练习室（`vfx=0x00200200`）按 `Z` 退出回到森林街道；
  - 证实 `PADRead` HLE 与音频流均无故障，原版逻辑 100% 还原。
- [x] **Stage 1 森林街道真实自由战斗长跑至 `f=4740` 零崩溃**：
  - 实机 D3D11 16:9 完整验证移动/奔跑、二段跳、闪避晕眩、击碎问号宝箱、V-Film 收集、`30 VIEWTIFULS!` 连击结算、`JUST GO FOR IT!` 战斗锁区（`×03` 敌兵）与受击掉血，`gx_draws=11.96M`、`gx_tris=29.68M`、`ax_nonzero=4.48M`。
- [x] **定位下轮优先修复项（可玩性 + 画质）**：
  - 森林场景中全屏电影胶片颗粒/暗角层在 `16:9` 左右两侧仍有竖向 `4:3` 边界接缝（需在 `src/gfx/vj_host_common.hpp::classify_ortho_vfx_batch` 补全识别并在双后端全宽扩展）；
  - 下轮需在 `×03` 锁区清敌后跨越荆棘丛见到 Captain Blue 获取 V-Watch，实测变身后 **Slow (`L`) / Mach (`R`) / Zoom (`Z`)** 主动 VFX。
- [x] **本轮零源码脏改**：仅在 `.gitignore` 屏蔽的 `scratch/` 下运行探针脚本，未修改任何正式 C++/CMake/CI 文件，`281/281` CI 基线完整保留。

## 本轮早前完成（`DEC-036` 实机联调突破 + 双后端 21:9/16:9 对齐 + 281/281 CI 全绿）
- [x] **消除 `GXCopyTex` 全屏噪点、EFB 4:3 内框接缝与人物暗色/Toon 着色修复**：
  - 接线 `GXSetTexCopySrc` (`0x801EA7D4`) / `GXSetTexCopyDst` (`0x801EA8A0`) / `GXCopyTex` pre-HUD EFB 编码写回，实现 `0x08FFF8` Replace 判定、XF 法线/8 灯硬件光照与双端（D3D11 HLSL + Vulkan SPIR-V）`GX_TG_SRTG` (`uStage1Mode == 4u`) 卡通高光色阶，实测 Joe 与 Bia-ky 角色色泽与漫画描边精准还原；
  - 修正 [vj_host_common.hpp](file:///C:/gemini%20projects/Viewtiful%20Joe/src/gfx/vj_host_common.hpp) `classify_ortho_vfx_batch`：移除 `z_enable && !z_write` 整屏误判使 `LIFE`/`VFX`/`04` 图标与标题菜单在 `16:9` / `21:9` 严守 `4:3` 正圆不拉伸，同时保持 `512x448` 混合 EFB 拷贝（`>= 1.70f`）与 `ZoomSpotlightMask`（`128x128`）分类全部通过 `test_gx_widescreen_integration.exe`。
- [x] **静态漫画风启动器 & 双端 Progressive Scan 高清覆层抛光**：
  - `kDefaultHintWindowCols = 80u` 与左栏行标签落地，`zh-CN` 与 `en-US` 静态启动器实拍零截断；
  - D3D11 / Vulkan 双端为 `overlay_texts` 增加暗底漫画铭牌并校准 Progressive Scan 行距，实拍确认中文「画面输出已切换为逐行扫描模式」及英文「Display in Progressive Scan mode (480p)?」清晰无底字透叠。
- [x] **全量构建、CI 与实机双端回归验收（最终编辑后实测）**：
  - `scripts/vj_build_windows.bat` 全量 Release MSVC x64 编译链接 0 错误通过；
  - `tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_final.json`：**`281 / 281 PASSED`（`0` 失败、`0` 跳过）**（`ngc_audit` 5,854 符号 + 73 锚点 0 违规、`validate_locales` 7,508 三语对称、`build_manifest_sync` 274/274/274）；
  - 实机 `--mcp-stdio` 验证 `Direct3D 11`（`16:9 zh-CN` 到 `f=1875` `ax_nonzero=787052`、`21:9 en-US` 到 `f=1875`、`16:9 zh-CN` 长跑至 `f=3428` `ax_nonzero=2774834`）与 `Vulkan 1.3`（`16:9 zh-CN` 到 `f=1875`）像素级对等；
  - 已更新 7 份实拍 PNG 至 `media/showcase/` 并登记至 `media/showcase/MANIFEST.md`；`vj_template_backport_exporter.py --dry-run` 检出 `75` 份纯净通用模块（`config/game_settings.template.json` 保持 `iso_path: ""`）。

## 后续可选深入项（诚实边界说明）
- Stage 1 首个战斗街区触发 `VJ01/06 『見切った！その攻撃』` 后需要推进剧情获取 V-Watch 才激活变身后主动 VFX；`media/showcase/raw/*.mp4` 实机长视频录制及外部 `ngc-winport-template` / 思源知识库正式写入可在需要对外发布或录制完整通关演示时执行。

## 本轮早前完成（实机连调基线 + 首轮 4 项修复与 Wave 7 接线落盘）
- [x] **实机 `ViewtifulJoe_Revival.iso` 首轮 `--mcp-stdio` 连调与视觉定位（`build/live_baseline_vulkan`、`build/live_trace`）**：
  - `tools/vj_mcp_regression.py --stage1-vfx --backend vulkan --aspect 16:9` 通过并确认进入 Stage 1 Theater 3D 真宽屏场景（`f=1217` 起 `fovy=50.00`，`Captain Blue` 城市景致与 16:9 胶片齿孔扩展正常），但实图检查精确定位 4 项问题：
    1. `pre_a` 逐行扫描界面 `OSGetFontTexel` 缓存 6 句叠字；
    2. `0x06060000` Title 淡出期误贴 `"正在读取中......"`；
    3. `VjRuntimeHost` 未覆写 `mcp_runtime_diag()` 导致 `arena`/`Guest OSThread`/`VFX` 遥测为 0；
    4. `tools/vj_live_iso_playtest_harness.py` 需兼容 `McpStdioServer` 的 `tools/call` 协议与真实 BMP->PNG 导出，且 `vj_main.cpp` 尚未挂载 Wave 7 成果。
- [x] **以上 4 项代码改动已全部写盘并安全通过 `test_vj_live_iso_playtest_harness.py`（`16/16 OK`）**：
  - `src/runtime/vj_dolphin_hle.hpp`：补充 `arena_lo()` / `arena_hi()` / `pending_dvd_callback_count()` / `guest_threads()` 只读访问器；
  - `src/runtime/vj_runtime_host.{hpp,cpp}`：按 `0x8030C9A0` 状态机裁决逐行扫描提示并实时清理离开后的引导字幕、收紧 `Now Loading` 门限（`draw_batches.size() <= 4u`）、完整覆写 `mcp_runtime_diag()`、挂载只读安全 `live_wiring_hub_`；
  - `src/decompiled/CMakeLists.txt` & `src/runtime/vj_main.cpp`：连接 `vj_port -> vj_decompiled`，开机挂载 `VjW7RuntimeLiveWiringHub`（影子读不覆写实机 RAM）、注册 3 块已验证 DOL `.text` 静态重编译表（`RECOMP_W7`）、新增 `--probe-iso <path>`（基于 `VjW7Win32LauncherShell`）；
  - `tools/vj_live_iso_playtest_harness.py`：新增 `--protocol auto|direct|mcp-tools` 与 24-bit BMP->PNG 真实转换（保留 Mock `16/16` 全绿）。

## 本轮早前完成（Wave 7 `result01`～`result10` 合入 · 281/281 一次过绿）
- [x] **Wave 7 全部 10 批（`result01`～`result10`）零缺陷验收合入**：
  - 合入 27 个全新零冲突文件（7,563 行 / 304.6 KB），静态体检 `issues=0, warnings=0`（0 `.gdoc` 源码缺失、0 未校验 `0x80xxxxxx` 地址、0 BOM/TODO/C4996/头内 `<windows.h>`/DEC-004 动效）；
  - 更新 5 个 `src/*/CMakeLists.txt` 与 `tools/vj_sync_build_manifests.py --apply`（三端清单对齐），同步 `scripts/vj_build_windows.bat`（`539` `.cpp` 分 11 批编译、`262` `.obj` 归档 `vj_all.lib`、`277` EXE）；
  - `ci_local_verify.py --repo . --check-sync --json-out build/ci_wave7_merged.json` 一次返回 **`281 / 281 PASSED（0 失败 0 跳过）`**：
    - `test_recomp_core_sys_fibers.exe` (`142/142`)、`test_recomp_cam_gx_pad_sys.exe` (`127/127`)、`test_recomp_combat_vfx_bosses.exe` (`124/124`)；
    - `test_w7_runtime_live_wiring_hub.exe` (`72/72`)、`test_w7_live_gfx_parity_driver.exe` (`58/58`)、`test_w7_win32_launcher_shell.exe` (`58/58`)、`test_w7_comic_gpu_text_compositor.exe` (`50/50`)；
    - Python `unittest` **`358 / 358 OK`**（含 `test_vj_live_iso_playtest_harness`、`test_vj_w7_arch_hygiene_and_dag_gate`、`test_vj_w7_phase5_release_orchestrator`）、`ngc_audit.py`（5,854 + 73 锚点 0 违规）及 `validate_locales`（`7,508` 对称词条）全绿。

## 本轮早前完成（Wave 6 高价值精选 53 批 · 274/274 全绿 + Wave 7 部署）
- [x] **Wave 6 高价值 53 批（`result01`～`result22`, `result55`～`result79`, `result86`～`result89`, `result95`, `result98`）精选验收与 274/274 全绿**：
  - 全量体检 99 批（246 文件 / 0 缺陷）后精选合入真正高价值 53 批共 124 文件（16 项 `VjProd*` 宿主实机总成与单测、6 项 Dolphin 剩余 SDK 提升、`25` 批三语词库补丁、4 项重型 E2E 与实机/Phase 5 双语总结手册），过滤 46 批同质冗余批避免工程膨胀；
  - 三语词典扩充至 **`7,508 / 7,508 / 7,508` 对称词条**（`validate_locales.py` `error_count: 0` `warning_count: 0`，`vj_locale_glossary_lint --patches-dir _none` `22,620` 条 `0` 错误 `0` 警告）；
  - 修复 `vj_tev_shader_cache.hpp::VjTevShaderCacheStats` 避开 MSVC `C2011` 重定义冲突、修正 `test_wave6_heavy_runtime_host_e2e.cpp` 停机态 `HostLifeState::Shutdown` 与 `vcfg.loop = true`，以及 `test_wave6_heavy_l10n_scale_e2e.py` 跳过历史补丁 `*_patch.json`；
  - 同步 `vj_build_windows.bat`（11 批 `cl.exe`、`255` 核心 `.obj` 归档 `vj_all.lib`、`270` EXE），实测 `ci_local_verify.py --repo . --check-sync --json-out build/ci_wave6_merged.json` 返回 **`274 / 274 PASSED（0 失败 0 跳过）**`（含 Python `312/312`、`ngc_audit` `passed: true`）。
- [x] **重型精简 Wave 7 部署（`Viewtiful_Joe_Wave7/work01`～`work10`，10 批 / 27 个零冲突输出，不人为拆分）**：
  - 全部 `task_prompt.txt` 统一指派 **Gemini 4 Neon** 无间断连续执行，实测 `WAVE7_VERIFIED=10 BAD=0`（每目录 `7~10` 文件、`0.05~1.12 MB <= 100 MB`）：
    - **`work01`**：`VjW7RuntimeLiveWiringHub` 主宿主实机连线总线（衔接 `VjRuntimeHost` / `VjProdMasterIntegrationHub` / `VjMcpServer`）；
    - **`work02`**：`VjW7LiveGfxParityDriver` Vulkan 1.3 <-> D3D11 双后端真实宽屏/VFX 像素对等驱动；
    - **`work03`～`work05`**：3 块真 DOL `.text` PPC 静态重编译提升（`vj_recomp_core_sys_fibers`、`vj_recomp_cam_gx_pad_sys`、`vj_recomp_combat_vfx_bosses`，严格锚定 `vj_text_symbols.json` 与 `re_anchors_phase4_gameplay.json`）；
    - **`work06`**：`VjW7ComicGpuTextCompositor` 漫画 UTF-8/Shift-JIS GPU 动态字形图集渲染合批；
    - **`work07`**：`VjW7Win32LauncherShell` 零动效 Win32 静态漫画风启动器外壳与多区 ISO 探针（DEC-004）；
    - **`work08`**：`tools/vj_live_iso_playtest_harness.py` 实机 `--mcp-stdio` Stage 1~7 自动实测与 `media/showcase/` 采图器；
    - **`work09`**：`tools/vj_w7_arch_hygiene_and_dag_gate.py` `<windows.h>` 头隔离/warning/SCC 环依赖静态门禁；
    - **`work10`**：`tools/vj_w7_phase5_release_orchestrator.py` Phase 5 无版权打包、思源导出与 `ngc-winport-template` 反哺编排器。

## 本轮早前完成（Wave 5 合入 249/249 全绿）
- [x] **Wave 5 全量 99 批（`result01`～`result99`）合入与 249/249 全绿验收**：
  - 合入 249 个全新零重叠文件（56 个 Runtime/Decompiled/GFX/L10n/Launcher/MCP C++20 模块与单测、15 批三语词库补丁 +1,680 条、3 份字库回退/气泡/呼号/立绘/快捷键 JSON、10 个工具脚本+单测、6 组工程双语手册及 4 项重型端到端套件）；
  - 三语词典齐步增至 **4,708 / 4,708 / 4,708 对称词条**（`validate_locales` 0 错误 0 警告，`vj_locale_glossary_lint --patches-dir _none` `14,220` 条 0 错误 0 警告）；
  - 重构 `scripts/vj_build_windows.bat` 为 10 批 `cl.exe` + `@vj_all.rsp` 静态归档库 `vj_all.lib`（233 核心 `.obj`），彻底解除 Windows `cmd.exe` `8191` 字符限制；修复 `std::popcount(si_pad_.poll_all())`、`VjHostL10nRenderAdapter` 页内 `<02:N>` 颜色解析、`VjHostCoordinatorAdapter` 前导 `/` 归一化、`W3_HELP_BRIGHTNESS` 安全百分比格式、`vj_template_backport_exporter.py` 排除清单、`test_wave5_master_release_gate.py` `git ls-files` 过滤及 5 处单测断言对齐；
  - `ci_local_verify.py --repo . --check-sync --json-out build/ci_wave5_merged.json` 返回 **249/249 PASSED（0 失败 0 跳过）**，三端对齐 `242/242/242`，`ngc_audit.py` 返回 `passed: true`。
- [x] **Wave 6 全量扩展部署（`Viewtiful_Joe_Wave6/work01`～`work99`，共 99 批 / 246 个全新文件，重型不拆分连续执行）**：
  - 全部 `00_TASK.txt` 统一指派 **Gemini 4 Neon** 并内嵌连续不暂停指令，实测 `WAVE6_VERIFIED=99 BAD=0`（单批上限 `9` 文件 / `2.99 MB`，远低于 `10 文件 / 100 MB` 上限，零 `.gdoc` 与版权资产）：
    - **Block 1（`work01`～`work16`）**：`VjProd*` 宿主实机总线与双后端集成桥接层（接入 `VjRuntimeHost` / `Win32VulkanHost` / `Win32D3D11Host` / `McpStdioServer` / `VjDolphinHle`）；
    - **Block 2（`work17`～`work36`）**：剩余 Dolphin SDK 单元（`PPCArch`/`DebuggerDriver`/`vi`/`CARD*`/`GXPixel`/`AXProf`）+ Capcom GVFJ08 洁净玩法与特效模块；
    - **Block 3（`work37`～`work54`）**：Capcom `.eff` 插值、斜坡/机关碰撞、披风 Verlet 物理、Rainbow-V 评分、EFB Poke/Bump/Sobel/胶片颗粒/480i 去隔行、HD 流加载器及零动效主题快捷键；
    - **Block 4（`work55`～`work79`）**：25 批三语词库扩充（+2,800 条冲击 **7,508+** 对称词条）；
    - **Block 5（`work80`～`work99`）**：DAG 头检查/FST 312 条全表映射/GX 寄存器差异/7500 词条字形统计/BMP 像素审计/发布校验工具、重型 E2E 压测及全套 Phase 5 双语总结与 `ngc-winport-kit` 经验包。

## 本轮早前完成（Wave 4 全绿 + Wave 5 部署）
- [x] **Wave 4 全量 99 批（`result01`～`result99`）合入与 191/191 全绿验收**：
  - 合入 258 个全新零重叠文件（66 个 Runtime/Decompiled/GFX/L10n/Launcher/MCP C++20 模块与单测、14 批三语词库补丁 +1,344 条、4 份字库/字幕/UI JSON、11 个工具脚本+单测、双语终章文档与 4 项端到端回归套件）；
  - 三语词典齐步增至 **3,028 / 3,028 / 3,028 对称词条**（`validate_locales` 0 错误 0 警告，`vj_locale_glossary_lint --patches-dir _none` `9,180` 条 0 错误 0 警告）；
  - 修复 `test_wave4_step1_runtime_mcp_e2e.cpp` 手柄复注/`ps_madds0`/JSON 键名校验、`test_wave4_all_locales_lint_e2e.py` 排除样本 `locale_template.json`、`test_wave4_full_toolchain_cli_e2e.py` 工具参数与独立补丁检验、`vj_template_backport_exporter.py` 硬件常量 `0x80000000`/`0x80000200` 豁免及 `vj_doc_consistency_audit.py` Proton `` `Z:/` `` 写法与 `FINAL_DOC_AUDIT.md` 词条；
  - 对齐 6 个子模块 `CMakeLists.txt`、`vj_sync_build_manifests.py --apply`（`184/184/184`）与 `scripts/vj_build_windows.bat`；`ci_local_verify.py --repo . --check-sync --json-out build/ci_wave4_merged.json` 返回 **191/191 PASSED（0 失败 0 跳过）**，`ngc_audit.py` 返回 `passed: true`。
- [x] **Wave 5 全量部署（`Viewtiful_Joe_Wave5/work01`～`work99`，共 99 批 / 249 个全新文件，重型整块打包不暂停）**：
  - 全部 `00_TASK.txt` 统一指派 **Gemini 4 Neon** 并内嵌连续不暂停指令，实测 `WAVE5_VERIFIED=99 BAD=0`（单批上限 `10` 文件 / `1.10 MB`，远低于 `10 文件 / 100 MB` 上限，零 `.gdoc` 与版权资产）：
    - **Block 1（`work01`～`work20`）**：14 批 Dolphin SDK `.o` 全单元 C++20 提升（OS/EXI/SI/CARD/DVD/AX/DSP/SYN/HVQM4/GX/MTX/IEEE）+ 5 批 GVFJ08 实机入口提升 + 1 批总表自检；
    - **Block 2（`work21`～`work38`）**：18 批重型主控/双后端 Vulkan & D3D11 / H4M / L10n / MCP / Zero-Motion 启动器总线适配器与 GDI 静态绘制库；
    - **Block 3（`work39`～`work54`）**：16 批全 7 关深度战役/连招/Six Machine/镜头动画/FST 预载/Boss 帧数据/英雄专属能力/Sweet Mode 引擎；
    - **Block 4（`work55`～`work74`）**：15 批三语词库扩充（+1,680 条，冲击 **4,708+** 对称词条）与气泡尾刺/字库回退/呼号锚点/MEM1 Shift-JIS 扫描器；
    - **Block 5（`work75`～`work99`）**：SDK 桩生成、零非入口审计、Shader/Soak/HD 包/词库压缩/MSVC 同步/PE 导入审计/思源导出器、重型跨模块 E2E、循环依赖重构规划、FFmpeg 字幕组装及双语深度手册。

## 本轮早前完成（Wave 3 全绿 + Wave 4 部署）
- [x] **Wave 3 后半波（`result21`～`result70`）全量合入与 125/125 全绿验收**：
  - 合入 134 个全新零重叠文件（40 个 Runtime/Decompiled/GFX/L10n/Launcher/MCP C++20 模块 + 40 个单测、4 批三语词典补丁、6 个审计/覆盖率工具 + 单测、3 份双语深度工程文档）；
  - 修正 `vj_patch_w3_errors_help_labels.json` 中 `W3_HELP_BRIGHTNESS` 的 `"% f"` 误触，合入 +368 词条后三语词典齐步达到 **1,684 / 1,684 / 1,684 对称词条**（`vj_locale_glossary_lint` `5,148` 条 `0` 错误 `0` 警告）；
  - 注册全部 6 个 `src/*/CMakeLists.txt` 与 `vj_sync_build_manifests.py --apply`，重排 `scripts/vj_build_windows.bat` 121 条链接命令依赖，修正 `test_hle_abi_edge_matrix.cpp` 与 `test_runtime_host_coordinator_wiring.cpp` 的接口调用名；
  - `scripts/vj_build_windows.bat` 全量编译链接 0 警告 0 错误，`ci_local_verify.py --repo . --check-sync --json-out build/ci_wave3_p2_merged.json` 返回 **125/125 PASSED（0 失败 0 跳过）**，`ngc_audit.py` 返回 `passed: true`（5,854+73 锚点 0 违规）。
- [x] **Wave 4 全量部署（`Viewtiful_Joe_Wave4/work01`～`work99`，共 99 批 / 258 个全新文件，3 步 x 33 批）**：
  - 全部 `00_TASK.txt` 统一指派 **Gemini 4 Neon**，本地校验 `WAVE4_VERIFIED=99 BAD=0`（单批上限 `101.6 KB`、`<= 9` 文件、零重名、零 `.gdoc`）：
    - **Step 1（`work01`～`work33`）**：Gekko ALU/FPU/SSA-IR/x64 发射规划、GX DL/XF/CP/PE、DVD/OSClock/OSContext/L1-Cache、AXAux/AXVPB/Synctrl、BNR/TPL/ISO/TAS/增量存档/H4M 与 MCP 断点/Trace/Draw/L10n/Stdio 诊断；
    - **Step 2（`work34`～`work66`）**：Stage 1~7 净室关卡逻辑、对象池、VFX 动画混合、战役存档编解码、过场/Boss 多层血槽 HUD/音效触发路由、Vulkan 缓存/D3D11 状态池/光影矩阵/残影/LUT/PNG/RCAS/HDR、L10n GPU 批次与静态启动器 GPU/CARD/无障碍/DPI/首次引导向导；
    - **Step 3（`work67`～`work99`）**：14 批三语词库扩充（+1,344 条，合入后总规模将突破 **3,028+** 词条）、4 份漫画字库/字幕轴/静态 UI 色板 JSON、10 项工程/RE/覆盖率脚本、Boss/画面/贡献者双语文档及全栈测试。

## 本轮早期已完成（`result27`～`result58` 合入 + Stage 1 VFX 双后端 + `work59`～`work94` 发布）
- [x] **`result27`～`result58` 全量验收、构建对齐与三语词库扩至 365 条**：
  - 校验 `r27` 保留 `OSReceiveMessage` 256 轮 + `pending_dvd_callbacks_` 修复、`r47` 零定时器动效，合入 82 个文件并通过 `scripts/merge_locale_patch.py` 合并 Stage 4~7 补丁至 **365 对称词条**；
  - 将 `vj_card_memcard.cpp` 及 `test_hle_heap_and_fiber_stress.exe`、`test_card_memcard_persistence.exe` 接入 CMake / `vj_build_windows.bat` / CI YAML；修复 `tests/vj/test_launcher_config.cpp` Windows 文件句柄未关闭导致 `remove()` 抛异常问题；
  - 执行 `scripts/vj_build_windows.bat` + `tools/ci_local_verify.py --check-sync`：**28/28 PASSED**（0 失败 0 跳过，21/21/21 构建同步、`ngc_audit` 5,854+73 条目 0 违规、`validate_locales` 365/365/365、Python unittest 与 22 个 Release 可执行目标全绿）。
- [x] **双后端 `--stage1-vfx` 实机验证与素材沉淀**：
  - `tools/vj_mcp_regression.py --stage1-vfx --backend vulkan|d3d11 --aspect 16:9` 均返回 `ok: true`（验证 16 个 MCP 工具含 `runtime_diag`、`16:9` 正交对称钳位与 Stage 1 Slow/Mach/Zoom 探针）；
  - 通过 `tools/vj_showcase_capture.py` 归档 `media/showcase/m1_xfb_boot_smoke.png`（`SC-M1-02` 标为 `Captured`）与 `media/showcase/m3_stage1_vfx_parity.png`。
- [x] **模型分派调整与 36 批云端大工程任务发布（`work59`～`work94`）**：
  - 在 `AGENTS.md` 明确翻译/本地化角色固定使用 **Gemini 4 Hydrogen**；
  - 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work59` ~ `work94` 发布全部 36 批任务（含大块 C++20 模块、4 批 Hydrogen 三语字典扩充、本地化工具、MCP 诊断扩展及开发者/复盘文档，磁盘校验 `VERIFIED_WORK59_94=36 BAD=0`）。

## 本轮早期已完成（`result16`～`result26` 验收 + `f=3259` 破局 + `work27`～`work58` 发布）
- [x] **`result16`～`result26` 合入验证全绿**：
  - `tools/ci_local_verify.py` 实测 **25/25 通过**（0 失败 0 跳过）：`tools/ngc_audit.py`（5,854 条目 0 违规）、`tools/validate_locales.py`（三语 173 对称词条）、Python `unittest` 7/7、`vj_port.exe --smoke-test --headless` 与全部 20 个 Release C++20 测试/冒烟目标；
  - `tools/vj_mcp_regression.py` 完整 ISO 回归通过（`ok=true`、`frame_count=505`、`gx_diag` `target_aspect=1.777778`、`l10n_diag` `dictionary_entries=173`、`audio_diag` `active_voices=2`）。
- [x] **Stage 1 第 3259 帧跳零根因修复（`OSReceiveMessage` 阻塞协作调度）**：
  - 根因定位：`0x800E389C` (`fiber_scheduler_tick`) 唤醒工作纤程 `0x802C2510`（入口 `0x800E3988`）后，在 `0x801C13C8` 阻塞调用 `OSReceiveMessage(0x802C6EA0, &msg, 1)`；`src/runtime/vj_dolphin_hle.cpp` 原自旋仅 16 轮且未冲刷 `pending_dvd_callbacks_`，导致对象 `#393`（`0x807706E8`）初始化中断、`+0xC4` 为 0 并在主渲染 `0x800D3BEC` 触发 `blrl` 跳零；
  - 修复并实测：扩至 `spin < 256` 并冲刷 `pending_dvd_callbacks_`，重编译后 `test_hle_card_and_threads.exe`、`test_runtime_phase3_integration.exe`（`passed=19 failed=0`）、`vj_port.exe --smoke-test --headless` 全部通过；实机探针跨越 `f=3259`（`vfx=0x00008000`、`fovy=50.00`）直达 `f=3897`（`dvd=194`、`gxd=4919222`、`gxt=13688544`、`vfx=0x00200300`、`fovy=30.00`）。
- [x] **32 批云端协同包发布并验证（`work27` ~ `work58`）**：
  - 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work27` ~ `work58` 发布全部 32 个独立批次（校验结果 `VERIFIED_COUNT=32 BAD_COUNT=0`，每批 `4~6` 文件、`15.6~163.6 KB`、`00_TASK.txt` 齐全、零 `.gdoc` 与版权文件），当前按用户要求保持暂停，等待网页端执行产出 `result27` ~ `result58`。

## 本轮早期已完成（`result08`～`result15` 验收合入 + `work16`～`work26` 投递）
- [x] **`result08`～`result15` 全量验收合入与保活合并**：
  - 合入 31 个文件：3D 自定义投影 FOV 扩宽 vs 4:3 FMV/界面遮罩隔离、`OverlayScope` 非艺术字过滤与三语字典保活合并（`zh_CN` 83 条/`en_US` 76 条/`ja_JP` 76 条）、`vj_dialogue_parser` 剧情分页与控制码解析、GVFJ08 全指令普查补全（`vj_test_ppc_paired_singles` 扩至 160 项断言）、`vj_h4m_player`、`vj_input_mapper`（XInput 模拟扳机 Slow/Mach）、`vj_audio_ax` DSP-ADPCM 循环与 32kHz->48kHz 相位重采样（`test_audio_ax_dsp` 78 项）、`vj_region_compat`（`GVFJ08`/`GVFE08`/`GVFP08` 多区策略）、`USER_GUIDE` 与 `TEMPLATE_BACKPORT_CHECKLIST.md`；
  - 全部 18 个 MSVC x64 编译目标 `/std:c++20 /W4` **0 警告 0 错误**，17/17 自动化测试目标 + `vj_port.exe --smoke-test --headless` + `tools/vj_mcp_regression.py` + Python 5/5 + `tools/ngc_audit.py . --check-todos` **ALL PASS**。
- [x] **收官云端协同包全量投递（`work16` ~ `work26`，共 11 批）**：
  - `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work16` ~ `work26` 已全部原子投递就绪（每批 `4~9` 文件、`30.7~171.5 KB`、零版权字节），覆盖所有剩余可离线开发/逆向/文档任务；此 11 批回传并合入后，工程将进入纯本机实机游戏推进、VFX 胶片实拍、思源回写与模板反哺收官。

## 本轮新增已完成（Phase 3 启动准备）
- [x] **静态启动器签字启用与实拍归档 (`SC-M2-02`)**：
  - `src/runtime/vj_main.cpp` 将 `VJ_DESKTOP_AUTO_LAUNCHER` 置为 `1`，新增 `--dump-launcher <path>`；
  - `src/launcher/vj_launcher_window.hpp/.cpp` 新增 `dump_static_launcher_bmp` 并实拍归档 `media/showcase/m2_launcher_live.png`（`960x600`，零动效 Win32 静态漫画风界面与定稿一致）。
- [x] **汉化作用域与真宽屏原则收敛 (`DEC-022`)**：
  - `src/runtime/vj_runtime_host.cpp` 移除 `0x05000000` (`NEW GAME`/`LOAD GAME`/`OPTION`) 与 `0x06030000` (`KIDS`/`ADULT`) 开始界面艺术建模字体的硬覆盖，并刷新 `media/showcase/m2_title_screen.png`；
  - 再次验证 `test_launcher_config.exe`、`vj_port.exe --smoke-test --headless` 与 `tools/ngc_audit.py . --check-todos` 全绿。
- [x] **云端 Gemini Work 协同包投递（`work08` ~ `work15`）**：
  - 已严格按 `G:\My Drive\AGY_Work_Hub\00_AGY_INIT_PROMPT.md` 在 `G:\My Drive\AGY_Work_Hub\Viewtiful_Joe\work08` ~ `work15` 原子写入 8 批离线工程/逆向/单测/文档任务（严格 `<=10` 文件且 `<250KB`、纯 UTF-8 `.txt`、零版权字节），等待网页端运行完毕后验收合入。

## 已完成（Phase 2 全量实机与回归绿灯）
- [x] **Task 2.1（M1d / Stage 1 实机 3D 渲染破局与双后端对等）**：
  - 根因定位并修复 `GXInit()` 被 HLE 拦截导致的 `__GXData` BP 高 8 位寄存器头清零问题、Flipper `CMODE0` 颜色/Alpha 写掩码（`color_update`/`alpha_update`）与 `ZMODE` `z_func`（`GX_ALWAYS` 清深度片不覆盖颜色帧），以及 `BP 0x30..0x3F` (`SU_SSIZE`) 陈旧值干扰；
  - 通过 `--mcp-stdio` 自动推进 GVFJ08 实机流程：逐行扫描提示（双步 A 键 `14->125`）→ `title.h4m` / 主标题画面（`0x8030C9A0 = 0x05000000`）→ Stage 1 Movieland 影院 3D 实景 + Captain Blue 徽标（`gx_tris=9.8M`, `ax_nonzero=954`），Vulkan 1.3 与 D3D11 双后端视觉对等无破面。
- [x] **Task 2.2（M2 / M3 3D vs 2D 真宽屏验证与对比图沉淀）**：
  - 实测 `4:3`（`1280x960`）vs `16:9` 真宽屏（`1708x960`，对称 2D 正交 `[-106.6667..746.6666]`），Stage 1 影院两侧幕布与上下胶片齿孔全宽扩展，2D 徽标与文字无拉伸穿帮，对比图归档至 `media/showcase/m3_4x3_baseline.png`、`m3_16x9_true_widescreen.png`、`m3_16x9_d3d11_parity.png`。
- [x] **Task 2.3（M4 非侵入式漫画风高清汉化实机接入与排版定稿）**：
  - `VjDolphinHle` 增加 `OSGetFontTexel` Shift-JIS 字体行观测回调，`VjRuntimeHost` 接入 `OverlayTextTracker` + `DictionaryStore` + `assets/locales/zh_CN.json`，开放 `--lang <zh-CN|ja-JP|en-US>`；
  - 实拍对比 `ja-JP` 原版（`m4_l10n_original.png`）与 `zh-CN` 漫画风高清覆层（`m4_l10n_progscan_zhcn.png`、`m4_l10n_comic_zhcn.png`），排版无叠压、配色与原版一致。
- [x] **Task 2.4（回归脚本升级、全量构建测试与启动器视觉稿待签字）**：
  - 更新 `tools/vj_mcp_regression.py` 并在最新二进制上重跑全部验证（0 警告 0 失败）：
    - `cmd /c scripts\vj_build_windows.bat` -> `[OK]`
    - 11/11 C++20 可执行目标（`ngc_template_smoke`、`vj_tests`、`vj_gfx_smoke`、`vj_test_gfx_parity`、`vj_test_l10n_kinsoku`、`vj_test_ppc_paired_singles`、`test_gx_widescreen_integration`、`test_hle_card_and_threads`、`test_containers_and_media`、`test_launcher_config`、`test_l10n_overlay_and_locales`）**ALL PASS**
    - `vj_port.exe --smoke-test --headless` PASS、`tools/vj_mcp_regression.py` (`build/mcp_regression_final`) PASS、`tests/vj` Python 5/5 OK、`tools/ngc_audit.py . --check-todos` PASS（5,854 入口 0 违规 0 TODO）；
  - 更新 `media/showcase/MANIFEST.md` 与 `DECISIONS.md`（`DEC-019`～`DEC-021`）；静态启动器视觉稿已备妥并呈交用户签字确认（确认前保持 `VJ_DESKTOP_AUTO_LAUNCHER 0`）。

## 下个阶段任务规划（Phase 3：启动器签字启用 → 战斗 VFX 胶片遮罩 → Phase 5 模板反哺）
1. **Task 3.1（启动器视觉稿签字与 `--launcher` 联调）**：待用户确认 `m1_launcher_mockup_1795616037423.jpg` / `media/showcase/m1_launcher_mockup.jpg` 后，按需微调 `src/launcher/vj_launcher_window.cpp`、`CAPTURE SC-M2-02`，并按指示切换 `VJ_DESKTOP_AUTO_LAUNCHER` 默认值。
2. **Task 3.2（Stage 1 战斗与 VFX 胶片遮罩实机验证）**：推进进入 Stage 1 实机可操作战斗帧，实测 Slow / Mach Speed / Zoom 胶片遮罩与 Cel-Shading 描边在 16:9 / 21:9 下的安全区表现（`SC-M3-03`），扩充关卡对话/HUD 中文词条。
3. **Task 3.3（思源知识库补读与 Phase 5 反哺收尾）**：如思源 MCP（`127.0.0.1:16806`）已启动，补读历史索引并执行跨项目经验反哺（含本次 `GXInit` / `CMODE0` / `ZMODE` / `SU_SSIZE` 通用教训反哺回 `ngc-winport-template` 与 `ngc-winport-kit`）。

## 阻塞 / 待您触发项
- [ ] **额度恢复后立即执行（精准续跑断点）**：
  1. 确认或重跑 `cmd /c "scripts\vj_build_windows.bat"` 与 `tools/ci_local_verify.py --repo . --check-sync --json-out build/ci_live_fix1.json` 验证上述 `vj_runtime_host.cpp` / `vj_main.cpp` 改动全绿；
  2. 实测 `build/full/Release/vj_port.exe --probe-iso ViewtifulJoe_Revival.iso`，以及用 `tools/vj_mcp_regression.py` + `tools/vj_live_iso_playtest_harness.py --exe build/full/Release/vj_port.exe --iso ViewtifulJoe_Revival.iso` 复查 `pre_a.bmp`（确认逐行扫描不再 6 句叠字）、`post_a.bmp`（无误贴「正在读取中」）、`runtime_diag` 真实返回值；
  3. 推进至 **Stage 1 可控战斗帧（`f=3259` 以后）** 实测 `SLOW` / `MACH` / `ZOOM` 真宽屏胶片遮罩与 D3D11 vs Vulkan 1.3 双后端对等，按需采集高清对比素材至 `media/showcase/` 并登记 `MANIFEST.md`；
  4. 按 `AGENTS.md` 第 5 节：如实机阶段遇疑难卡点再按需使用本地 REA / 靶向云端包，其余正常推进直至 Phase 5（思源知识库 + `ngc-winport-kit` / `ngc-winport-template` 反哺）。
- [ ] **思源知识库 MCP**（`127.0.0.1:16806`）：当前离线保持待定；待本地服务启动后结合 `docs/SIYUAN_KB_DRAFT_GVFJ08.md` 完成索引回写与模板反哺。
- [ ] **项目完结后总结 Skill 改进经验（用户明确指定）**：在项目收尾阶段系统梳理 `ngc-winport-kit` 及跨端协同工作流（AGY 省额度 / 网页端重型高 ROI 协同 / `.lib` 响应文件防长度溢出 / MSVC `/W4` 与 Windows 句柄防雷 / 构建清单自动化注册）的 Skill 改进建议，再按规范执行反哺。

## 上一阶段恢复指令

读取 `DEC-051`、`DEC-053` 与 `build/wave9_live/vwatch_final/`，从 Vulkan Stage 1 森林 Combat HUD 复核 ×03 清场条件，取得 Slow/Mach/Zoom 按下和释放证据后归档 M5 实机素材并重跑发布汇总。

## 一句话恢复指令

读取 DEC-061 与 `build/v15-block-bench/stage1-report.json`。复测时运行 `python scratch/bench_v15_aot_ab.py --uncapped --out-dir build/v15-repeat`，后续锁步样本从新的关卡和热点选择。

To repeat the verified DEC-062 desktop A/V gate, rebuild with `--include-unhooked-sdk`, relink the local Release and run `python tools/vj_verify_desktop_av.py --out build/generated_aot/av-repeat`. The reference run recorded zero WinMM underruns across VI 102–4959.

To resume DEC-063, run `python tools/vj_profile_desktop.py stage --out build/dec063/repeat-stage` with a fresh output directory, then compare `fields.csv` and `presents.csv` at VI 3630–4530. Use `movie` for the full opening gate or `uncapped` for throughput.

To resume DEC-064, replay a controller recording with a clearly visible four-enemy cluster via python tools/vj_profile_desktop.py arena4 --recording <recording.dtm> --window <start> <end> --out <fresh-directory>. Compare the corresponding fields against build/dec064/arena_timing.json, then collect a separate VJ_PERF_PC_RANGE profile of that same window.
