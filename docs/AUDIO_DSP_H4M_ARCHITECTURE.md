# Viewtiful Joe WinPort — AX Audio DSP, `.bkr`/`.sbb`, HVQM4 & WASAPI Architecture

[Architecture Guide](ARCHITECTURE.md) · [`vj_audio_pipeline.hpp`](../src/runtime/vj_audio_pipeline.hpp) · [`vj_bkr_sbb_stream_sequencer.hpp`](../src/runtime/vj_bkr_sbb_stream_sequencer.hpp) · [`vj_h4m_av_sync_clock.hpp`](../src/runtime/vj_h4m_av_sync_clock.hpp) · [README](../README.md)

> **Scope**: Technical architecture of the standalone C++20 audio DSP mixer, `.bkr`/`.sbb` stage BGM stream sequencer, HVQM4 audio-master A/V sync clock, and WASAPI / headless null-sink output path. Zero copyrighted audio bytes are bundled (`DEC-002`).

## 1. End-to-End Audio Signal Chain (`VjAudioPipeline`)

```text
64-Voice AX Mixer (32,000 Hz, 160-frame / 5 ms subframes, GC DSP-ADPCM / PCM16)
   │   ├── Dynamic VFX Pitch Modulation (Normal 1.0x / Slow 0.5x / Mach 1.25x)
   │   └── Dolby Pro Logic II Surround Matrix Downmix (L/R/C/Ls/Rs -> Stereo Lt/Rt)
   ▼
StereoCatmullRomResampler (32,000 Hz -> 48,000 Hz, 4-point cubic interpolation)
   ▼
AuxBEffectChain (Optional Reverb / Chorus delay lines, toggleable)
   ▼
SoftPeakLimiter (Prevent inter-sample clipping during dense 64-voice combat peaks)
   ▼
Lock-Free Ring Buffer -> VjWasapiOutput (Shared/Event-Driven WASAPI or HeadlessNullSink)
```

Key `AudioPipelineConfig` parameters (`src/runtime/vj_audio_pipeline.hpp`):
- **`dsp_rate_hz = 32000`**: Native GameCube AX DSP hardware sample rate.
- **`output_rate_hz = 48000`**: Standard Windows WASAPI host sample rate.
- **`dsp_subframe_frames = 160`**: Exact 5 ms AX DSP mixing quantum at 32 kHz (160 frames = 240 output frames at 48 kHz).
- **`pull_rendered_block(...)`**: Deterministic interleaved stereo pull API enabling headless CI regression verification without a physical audio device.

## 2. Dolphin AX 64-Voice Mixing & GC DSP-ADPCM Decoding

- **64-Voice Polyphony (`VjDspVoiceMixer`)**: Voices are allocated by `trigger_voice(DspVoiceDesc)` returning a monotonic 64-bit handle, with smooth release (`release_voice`) and immediate voice stealing/stop (`stop_voice_immediate`).
- **GameCube 4-bit DSP-ADPCM**: Each 8-byte ADPCM frame contains a 1-byte header (predictor scale exponent + coefficient pair index `0..7`) followed by 14 signed 4-bit nibbles. Decoding maintains two 16-bit history samples (`yn1`, `yn2`) per channel and clamps intermediate 32-bit accumulators to `[-32768, 32767]` before float normalization.
- **Dolby Pro Logic II Matrix**: Voices routed to surround buses encode front/center/surround gains into stereo `Lt/Rt` pairs using phase-shifted `±90°` surround weighting while preserving mono/headphone fold-down compatibility.

## 3. `.bkr`/`.sbb` Stage BGM Sequencer & VFX Pitch Dilation (`VjBkrSbbStreamSequencer`)

`VjBkrSbbStreamSequencer` indexes clean-room symbolic descriptors (`stage00`..`stage08`) for `.bkr`/`.sbb` banks without embedding proprietary audio data:

- **Dual-Deck Stage Crossfades**: `play_track(track_id, crossfade_sec)` promotes the incoming stage track onto `primary_` while smoothly fading out the outgoing track on `secondary_`. Missing tracks enter a safe silent fallback (`using_fallback = true`) rather than crashing.
- **Sample-Accurate Looping**: Each `BkrSeqTrackDescriptor` defines `loop_start_frame` and `loop_end_frame` (`loop_end_frame > loop_start_frame` and `<= total_frames`), tracking `loop_wrap_count` deterministically across variable playback rates.
- **VFX Pitch Envelope Slew**: Target playback pitch ratios slew smoothly at `pitch_slew_per_sec_` (default `4.5f` units/sec) to eliminate zipper noise during rapid VFX toggles:

| VFX Mode (`BkrSeqVfxMode`) | Sequencer Pitch Target | Pipeline Mixer Scale |
| :--- | :---: | :---: |
| **Normal** | `1.00x` (`kBkrSeqNormalPitch`) | `1.00x` |
| **Slow** | `0.55x` (`kBkrSeqSlowPitch`) | `0.50x` |
| **Mach Speed** | `1.45x` (`kBkrSeqMachSpeedPitch`) | `1.25x` |
| **Zoom** | `0.92x` (`kBkrSeqZoomPitch`) | `1.00x` |

## 4. HVQM4 Movie GOP Timing & Audio-Master A/V Sync (`VjH4mAvSyncClock`)

Cutscenes (`title.h4m` and episode FMVs) use an audio-master presentation clock (`src/runtime/vj_h4m_av_sync_clock.hpp`):

- **Stream Defaults**: `640x480` video at `30000/1001` fps (~`29.97 fps`), `32000 Hz` audio master clock, `gop_size = 15` (`IFrame` / `PFrame` / `BFrame` classification via `gop_frame_kind`).
- **Drift Policy (`drift_tolerance_ms = 22.0`)**: On each `evaluate_video_step()`, `drift_ms = video_pts_ms - audio_pts_ms`:
  - `|drift_ms| <= 22.0 ms`: `Present` current video frame.
  - `drift_ms > +22.0 ms`: `Hold` (video ahead of audio).
  - `drift_ms < -22.0 ms`: `Skip` (video behind audio; advances `frames_to_skip` to re-lock A/V sync).
- **Strict 4:3 Viewport Lock (`DEC-022`)**: While `is_fmv_43_locked()` is active, `compute_43_viewport(output_width, output_height)` computes a centered 4:3 rectangle (`pillarbox_active = true` on `16:9` and `21:9` displays) so FMVs are never stretched.

## 5. WASAPI Jitter Tuning & Underrun Resilience

- **5 ms Subframe Pumping**: Aligning `VjAudioPipeline::pump_one_subframe()` to 160-frame DSP quanta (5 ms) keeps worst-case scheduling latency low while avoiding excessive OS wakeups.
- **Lock-Free Ring Buffer**: Producer (game/DSP thread) and consumer (WASAPI event thread) communicate solely via atomic read/write indices, preventing mutex priority inversion.
- **Underrun & Overrun Accounting**: `AudioPumpResult::frames_dropped` and `AudioPipelineStats::output` expose real-time ring fill and glitch telemetry to MCP `audio_diag` for automated latency regression checks.
