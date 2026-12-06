# Viewtiful Joe (GVFJ08) — VjV11 Runtime Host, PPC Interpreter & H4M Movie Bug Audit

Audited source snapshots: `src/runtime/vj_runtime_host.cpp` (1714 lines), `src/runtime/vj_ppc_runtime.cpp` (1292 lines), `src/runtime/vj_h4m_player.cpp` (481 lines).

## Summary of Confirmed Findings

| ID | Severity | Location | Hazard |
| :--- | :---: | :--- | :--- |
| RT-01 | **P0** | `vj_runtime_host.cpp:455`, `502` | Case-mismatch bug: `active_gfx_backend_name()` returns `"Direct3D11"`, while `handle_gx_copy_tex()` checks `== "d3d11"` (always false in windowed D3D11) |
| RT-02 | **P0** | `vj_runtime_host.cpp:467-470`, `785-792` | `present_xfb_to_gfx_backend()` (H4M/XFB) and `flush_gx_frame_to_gfx_backend()` (`GXCopyDisp`) lack a shared single-Present-per-VI-field deduplication guard |
| RT-03 | **P1** | `vj_runtime_host.cpp:524-530` | `handle_gx_copy_tex()` calls `begin_frame()` + `render_frame()` without `end_frame_and_present()`, leaving `frame_submitted=true` if invoked on Vulkan |
| RT-04 | **P1** | `vj_h4m_player.cpp:357-393` | Greedy `while` decode loop can decode multiple consecutive video chunks in a single tick after stalls, spiking p99 frame time |
| RT-05 | **P1** | `vj_runtime_host.cpp:744-779` | In-place localization `decode_fn` re-rasterizes UTF-8 text and allocates a fresh RGBA8 `std::vector` on every texture decode without LRU caching |
| RT-06 | **P2** | `vj_ppc_runtime.cpp:654-669`, `1250-1289` | `run_budget()` per-instruction overhead without native hot-loop dispatch (`VjV11HotMemEntryTable` / `VjV11HotMathEntryTable`) or `constexpr` `ppc_mask` LUT |

## Detailed Root Causes & Minimal Unified Patch Snippets

### RT-01 (P0): `handle_gx_copy_tex` Backend Name Case Mismatch
- **Root Cause**: `active_gfx_backend_name()` (`L455`) returns `"Direct3D11"` or `"Vulkan13"`, whereas `handle_gx_copy_tex()` (`L502`) compares `active_gfx_backend_name() == "d3d11"`, silently disabling pre-HUD EFB capture in windowed D3D11 mode.
- **Fix**:

```diff
--- a/src/runtime/vj_runtime_host.cpp
+++ b/src/runtime/vj_runtime_host.cpp
@@ -499,3 +499,3 @@
-    if (gx_decoder_.has_pending_draws() && (headless_ || active_gfx_backend_name() == "d3d11")) {
+    if (gx_decoder_.has_pending_draws() && (headless_ || active_gfx_backend_name() == "Direct3D11")) {
```

### RT-02 (P0): Single-Present Deduplication Between H4M Movie & `GXCopyDisp`
- **Root Cause**: `present_xfb_to_gfx_backend()` (`L467-469`) calls `end_frame_and_present()` without marking `gx_presented_this_frame_`, allowing `flush_gx_frame_to_gfx_backend()` (`L786-788`) to issue a second GPU `Present()` in the same VI field during opening `.h4m` playback.
- **Fix**: Route both H4M and `GXCopyDisp` presents through `vj::VjV11H4mAvPacer::try_claim_present_for_vi_field(vi_field)`.

### RT-04 (P1): Audio-Clock-Driven H4M Frame Pacing & Drop/Repeat Policy
- **Root Cause**: `H4mPlayer::step()` (`L357-393`) loops over all overdue video chunks in one frame when recovering from a stall up to `250ms`, decoding discarded intermediate frames on the main thread.
- **Fix**: Use `vj::VjV11H4mAvPacer` (`src/runtime/vj_v11_h4m_av_pacer.{hpp,cpp}`) to drive video PTS directly from the audio playback clock, bounding per-tick decodes to 1 and cleanly applying drop/repeat decisions.

### RT-05 (P1): In-Place Localization Texture Cache
- **Root Cause**: `decode_fn` (`L739-783`) performs string formatting, two hash-map lookups, and full UTF-8 rasterization on every call.
- **Fix**: Delegate `decode_fn` to `vj::VjV11InplaceMesTexReplacer` (from `work0056`) for O(1) bounded LRU RGBA8 hits and strict no-hex-fallback safety.
