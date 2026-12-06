# Viewtiful Joe WinPort — AX 音频 DSP、`.bkr`/`.sbb`、HVQM4 与 WASAPI 架构手册

[架构设计文档](ARCHITECTURE.md) · [`vj_audio_pipeline.hpp`](../src/runtime/vj_audio_pipeline.hpp) · [`vj_bkr_sbb_stream_sequencer.hpp`](../src/runtime/vj_bkr_sbb_stream_sequencer.hpp) · [`vj_h4m_av_sync_clock.hpp`](../src/runtime/vj_h4m_av_sync_clock.hpp) · [README](../README.md)

> **适用范围**：本手册详细说明独立 C++20 音频混音管线、`.bkr`/`.sbb` 关卡配乐流式音序器、HVQM4 音频主时钟音画同步引擎与 WASAPI/无头空接收端输出架构。所有实现均为洁净室代码，严禁包含受版权保护的音频字节（`DEC-002`）。

## 1. 端到端音频信号链（`VjAudioPipeline`）

```text
64 声道 AX 混音器（32,000 Hz，160 帧 / 5 ms 子帧，GC DSP-ADPCM / PCM16）
   │   ├── 动态 VFX 音高/变速调制（Normal 1.0x / Slow 0.5x / Mach 1.25x）
   │   └── Dolby Pro Logic II 环绕矩阵下混（L/R/C/Ls/Rs -> 立体声 Lt/Rt）
   ▼
StereoCatmullRomResampler（32,000 Hz -> 48,000 Hz 四点三次插值重采样）
   ▼
AuxBEffectChain（可选 AUX-B 混响/合唱延迟线）
   ▼
SoftPeakLimiter（软削波峰值限制器，防止 64 声道密集战斗爆音）
   ▼
无锁环形缓冲 -> VjWasapiOutput（事件驱动 WASAPI 或 HeadlessNullSink）
```

核心 `AudioPipelineConfig` 参数（见 `src/runtime/vj_audio_pipeline.hpp`）：
- **`dsp_rate_hz = 32000`**：GameCube 原生 AX DSP 采样率。
- **`output_rate_hz = 48000`**：Windows WASAPI 宿主标准输出采样率。
- **`dsp_subframe_frames = 160`**：32 kHz 下的精确 5 ms 混音子帧（重采样至 48 kHz 后对应 240 帧）。
- **`pull_rendered_block(...)`**：面向无头 CI 测试的确定性交错立体声拉取接口，无需物理声卡即可完成端到端回归验证。

## 2. Dolphin AX 64 声道混音与 GC DSP-ADPCM 解码

- **64 声道复音管理（`VjDspVoiceMixer`）**：通过 `trigger_voice(DspVoiceDesc)` 分配单调递增的 64 位句柄，支持平滑释放（`release_voice`）与即时抢占/停止（`stop_voice_immediate`）。
- **GameCube 4-bit DSP-ADPCM 解码**：每个 8 字节帧包含 1 字节帧头（比例指数与预测系数对索引 `0..7`）及 14 个有符号 4-bit 半字节；每声道维护两个 16 位历史样本（`yn1`、`yn2`），在归一化为浮点前将 32 位累加器饱和截断至 `[-32768, 32767]`。
- **Dolby Pro Logic II 环绕矩阵**：环绕总线上的声道按 `±90°` 相位权重编码至立体声 `Lt/Rt` 对，兼顾环绕解码与耳机/双声道下混清晰度。

## 3. `.bkr`/`.sbb` 关卡配乐淡入淡出与 VFX 变速音高包络（`VjBkrSbbStreamSequencer`）

`VjBkrSbbStreamSequencer` 仅维护洁净室符号元数据（`stage00`..`stage08`），在运行时流式驱动配乐播放：

- **双唱盘平滑交叉淡变**：`play_track(track_id, crossfade_sec)` 将新曲目挂载至 `primary_`，旧曲目在 `secondary_` 上线性淡出；若目标曲目缺失，则自动进入安全静音回退（`using_fallback = true`）而不会崩溃。
- **采样级精准循环**：每个 `BkrSeqTrackDescriptor` 记录 `loop_start_frame` 与 `loop_end_frame`（满足 `loop_end_frame > loop_start_frame` 且 `<= total_frames`），在变速播放下稳定统计 `loop_wrap_count`。
- **VFX 音高包络平滑斜率**：目标倍速以 `pitch_slew_per_sec_`（默认 `4.5f` 单位/秒）平滑过渡，避免频繁切换 Slow / Mach Speed 时产生拉链噪声：

| VFX 模式（`BkrSeqVfxMode`） | 音序器目标倍速 | 混音管线音高倍率 |
| :--- | :---: | :---: |
| **Normal（常规）** | `1.00x`（`kBkrSeqNormalPitch`） | `1.00x` |
| **Slow（慢速）** | `0.55x`（`kBkrSeqSlowPitch`） | `0.50x` |
| **Mach Speed（音速）** | `1.45x`（`kBkrSeqMachSpeedPitch`） | `1.25x` |
| **Zoom（特写）** | `0.92x`（`kBkrSeqZoomPitch`） | `1.00x` |

## 4. HVQM4 影片 GOP 时序与音频主时钟同步（`VjH4mAvSyncClock`）

过场影片（如 `title.h4m` 与各章 FMV）以音频消耗样本数为唯一主时钟（见 `src/runtime/vj_h4m_av_sync_clock.hpp`）：

- **流默认参数**：`640x480`、`30000/1001` fps（约 `29.97 fps`）、`32000 Hz` 音频主时钟、`gop_size = 15`（通过 `gop_frame_kind` 判定 `IFrame` / `PFrame` / `BFrame`）。
- **漂移容差策略（`drift_tolerance_ms = 22.0`）**：每次调用 `evaluate_video_step()` 计算 `drift_ms = video_pts_ms - audio_pts_ms`：
  - `|drift_ms| <= 22.0 ms`：`Present`（正常呈现当前视频帧）。
  - `drift_ms > +22.0 ms`：`Hold`（视频超前，保持当前帧等待音频）。
  - `drift_ms < -22.0 ms`：`Skip`（视频落后，按 `frames_to_skip` 跳帧追赶）。
- **严格 4:3 视口锁定（`DEC-022`）**：播放期间 `is_fmv_43_locked()` 置位，`compute_43_viewport(output_width, output_height)` 在 `16:9`/`21:9` 宽屏输出中计算居中 4:3 区域并启用左右黑边（`pillarbox_active = true`），杜绝过场动画拉伸变形。

## 5. WASAPI 抖动调优与欠载防护

- **5 ms 子帧泵送**：将 `VjAudioPipeline::pump_one_subframe()` 与 160 帧（5 ms）DSP 子帧对齐，兼顾低延迟与低系统唤醒开销。
- **无锁单生产者/单消费者环形缓冲**：DSP 生产线程与 WASAPI 事件回调消费线程仅通过原子读写索引同步，消除互斥锁导致的优先级反转。
- **欠载/丢帧遥测**：`AudioPumpResult::frames_dropped` 与 `AudioPipelineStats::output` 实时向 MCP `audio_diag` 暴露缓冲水位与丢帧计数，便于自动化回归定位抖动异常。
