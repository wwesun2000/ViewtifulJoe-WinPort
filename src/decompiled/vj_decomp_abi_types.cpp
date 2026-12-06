#include "vj_decomp_abi_types.hpp"

#include <cmath>

namespace vj::decompiled {

// ============================================================================
// BeMtx34
// ============================================================================

BeMtx34 BeMtx34::identity() noexcept {
    BeMtx34 out{};
    out.m[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    out.m[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    out.m[2] = {0.0f, 0.0f, 1.0f, 0.0f};
    return out;
}

bool BeMtx34::is_finite() const noexcept {
    for (const auto& row : m) {
        for (float v : row) {
            if (!std::isfinite(v)) {
                return false;
            }
        }
    }
    return true;
}

bool BeMtx34::read_from(const vj::runtime::Memory& mem, uint32_t vaddr, BeMtx34& out) noexcept {
    if (!mem.is_valid_range(vaddr, kByteSize)) {
        return false;
    }
    uint32_t cur = vaddr;
    for (size_t r = 0u; r < kRows; ++r) {
        for (size_t c = 0u; c < kCols; ++c) {
            out.m[r][c] = mem.read_f32(cur);
            cur += 4u;
        }
    }
    return true;
}

bool BeMtx34::write_to(vj::runtime::Memory& mem, uint32_t vaddr) const {
    if (!mem.is_valid_range(vaddr, kByteSize)) {
        return false;
    }
    uint32_t cur = vaddr;
    for (size_t r = 0u; r < kRows; ++r) {
        for (size_t c = 0u; c < kCols; ++c) {
            if (!mem.write_f32(cur, m[r][c])) {
                return false;
            }
            cur += 4u;
        }
    }
    return true;
}

// ============================================================================
// BeMtx44
// ============================================================================

BeMtx44 BeMtx44::identity() noexcept {
    BeMtx44 out{};
    out.m[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    out.m[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    out.m[2] = {0.0f, 0.0f, 1.0f, 0.0f};
    out.m[3] = {0.0f, 0.0f, 0.0f, 1.0f};
    return out;
}

bool BeMtx44::is_finite() const noexcept {
    for (const auto& row : m) {
        for (float v : row) {
            if (!std::isfinite(v)) {
                return false;
            }
        }
    }
    return true;
}

bool BeMtx44::read_from(const vj::runtime::Memory& mem, uint32_t vaddr, BeMtx44& out) noexcept {
    if (!mem.is_valid_range(vaddr, kByteSize)) {
        return false;
    }
    uint32_t cur = vaddr;
    for (size_t r = 0u; r < kRows; ++r) {
        for (size_t c = 0u; c < kCols; ++c) {
            out.m[r][c] = mem.read_f32(cur);
            cur += 4u;
        }
    }
    return true;
}

bool BeMtx44::write_to(vj::runtime::Memory& mem, uint32_t vaddr) const {
    if (!mem.is_valid_range(vaddr, kByteSize)) {
        return false;
    }
    uint32_t cur = vaddr;
    for (size_t r = 0u; r < kRows; ++r) {
        for (size_t c = 0u; c < kCols; ++c) {
            if (!mem.write_f32(cur, m[r][c])) {
                return false;
            }
            cur += 4u;
        }
    }
    return true;
}

// ============================================================================
// GSysView
// ============================================================================

GSysView GSysView::resolve_from_globals(vj::runtime::Memory& mem) noexcept {
    const uint32_t ptr = mem.read_u32(abi_anchors::kGSysPtrAddr);
    return GSysView(mem, ptr);
}

uint32_t GSysView::read_global_flags(const vj::runtime::Memory& mem) noexcept {
    return mem.read_u32(abi_anchors::kGSysFlagsAddr);
}

bool GSysView::write_global_flags(vj::runtime::Memory& mem, uint32_t flags) {
    return mem.write_u32(abi_anchors::kGSysFlagsAddr, flags);
}

bool GSysView::is_valid() const noexcept {
    return mem_ != nullptr && base_vaddr_ != 0u && mem_->is_valid_range(base_vaddr_, kMinSpanBytes);
}

uint32_t GSysView::viewport_x() const noexcept { return is_valid() ? mem_->read_u32(base_vaddr_ + kOffViewportX) : 0u; }
uint32_t GSysView::viewport_y() const noexcept { return is_valid() ? mem_->read_u32(base_vaddr_ + kOffViewportY) : 0u; }
uint32_t GSysView::viewport_w() const noexcept { return is_valid() ? mem_->read_u32(base_vaddr_ + kOffViewportW) : 0u; }
uint32_t GSysView::viewport_h() const noexcept { return is_valid() ? mem_->read_u32(base_vaddr_ + kOffViewportH) : 0u; }

bool GSysView::set_viewport(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (!is_valid()) return false;
    return mem_->write_u32(base_vaddr_ + kOffViewportX, x) &&
           mem_->write_u32(base_vaddr_ + kOffViewportY, y) &&
           mem_->write_u32(base_vaddr_ + kOffViewportW, w) &&
           mem_->write_u32(base_vaddr_ + kOffViewportH, h);
}

uint32_t GSysView::main_loop_frame_counter() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffMainLoopFrameCounter) : 0u;
}
bool GSysView::set_main_loop_frame_counter(uint32_t count) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffMainLoopFrameCounter, count);
}

uint32_t GSysView::xfb_front_ptr() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffXfbFrontPtr) : 0u;
}
bool GSysView::set_xfb_front_ptr(uint32_t ptr) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffXfbFrontPtr, ptr);
}

uint32_t GSysView::xfb_back_ptr() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffXfbBackPtr) : 0u;
}
bool GSysView::set_xfb_back_ptr(uint32_t ptr) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffXfbBackPtr, ptr);
}

uint32_t GSysView::xfb_active_draw_ptr() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffXfbActiveDrawPtr) : 0u;
}
bool GSysView::set_xfb_active_draw_ptr(uint32_t ptr) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffXfbActiveDrawPtr, ptr);
}

uint32_t GSysView::last_vi_retrace_count() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffLastViRetraceCount) : 0u;
}
bool GSysView::set_last_vi_retrace_count(uint32_t count) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffLastViRetraceCount, count);
}

uint32_t GSysView::difficulty_unlock_flags() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffDifficultyUnlockFlags) : 0u;
}
bool GSysView::set_difficulty_unlock_flags(uint32_t flags) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffDifficultyUnlockFlags, flags);
}

uint32_t GSysView::vfx_active_bitmask() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffVfxActiveBitmask) : 0u;
}
bool GSysView::set_vfx_active_bitmask(uint32_t mask) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffVfxActiveBitmask, mask);
}

uint8_t GSysView::display_fade_or_clear_state() const noexcept {
    return is_valid() ? mem_->read_u8(base_vaddr_ + kOffDisplayFadeOrClear) : 0u;
}
bool GSysView::set_display_fade_or_clear_state(uint8_t state) {
    return is_valid() && mem_->write_u8(base_vaddr_ + kOffDisplayFadeOrClear, state);
}

bool GSysView::read_cached_3d_proj_mtx(BeMtx44& out) const noexcept {
    return is_valid() && BeMtx44::read_from(*mem_, base_vaddr_ + kOffCached3dProjMtx, out);
}
bool GSysView::write_cached_3d_proj_mtx(const BeMtx44& mtx) {
    return is_valid() && mtx.write_to(*mem_, base_vaddr_ + kOffCached3dProjMtx);
}

float GSysView::camera_fovy_deg() const noexcept {
    return is_valid() ? mem_->read_f32(base_vaddr_ + kOffCameraFovyDeg) : 0.0f;
}
bool GSysView::set_camera_fovy_deg(float fovy_deg) {
    return is_valid() && mem_->write_f32(base_vaddr_ + kOffCameraFovyDeg, fovy_deg);
}

// ============================================================================
// GTitleCtxView
// ============================================================================

GTitleCtxView GTitleCtxView::resolve_from_globals(vj::runtime::Memory& mem) noexcept {
    const uint32_t ptr = mem.read_u32(abi_anchors::kGTitleCtxPtrAddr);
    return GTitleCtxView(mem, (ptr != 0u) ? ptr : abi_anchors::kGTitleCtxBssAddr);
}

bool GTitleCtxView::is_valid() const noexcept {
    return mem_ != nullptr && base_vaddr_ != 0u && mem_->is_valid_range(base_vaddr_, kTotalSizeBytes);
}

int8_t GTitleCtxView::major_state() const noexcept {
    return is_valid() ? mem_->read_s8(base_vaddr_ + kOffMajorState) : int8_t{0};
}
bool GTitleCtxView::set_major_state(int8_t val) {
    return is_valid() && mem_->write_u8(base_vaddr_ + kOffMajorState, static_cast<uint8_t>(val));
}

int8_t GTitleCtxView::sub_state() const noexcept {
    return is_valid() ? mem_->read_s8(base_vaddr_ + kOffSubState) : int8_t{0};
}
bool GTitleCtxView::set_sub_state(int8_t val) {
    return is_valid() && mem_->write_u8(base_vaddr_ + kOffSubState, static_cast<uint8_t>(val));
}

uint8_t GTitleCtxView::prog_scan_state() const noexcept {
    return is_valid() ? mem_->read_u8(base_vaddr_ + kOffProgScanState) : 0u;
}
bool GTitleCtxView::set_prog_scan_state(uint8_t val) {
    return is_valid() && mem_->write_u8(base_vaddr_ + kOffProgScanState, val);
}

uint8_t GTitleCtxView::prog_scan_cursor() const noexcept {
    return is_valid() ? mem_->read_u8(base_vaddr_ + kOffProgScanCursor) : 0u;
}
bool GTitleCtxView::set_prog_scan_cursor(uint8_t val) {
    return is_valid() && mem_->write_u8(base_vaddr_ + kOffProgScanCursor, val);
}

uint8_t GTitleCtxView::difficulty_cursor_or_ready() const noexcept {
    return is_valid() ? mem_->read_u8(base_vaddr_ + kOffDifficultyCursorOrReady) : 0u;
}
bool GTitleCtxView::set_difficulty_cursor_or_ready(uint8_t val) {
    return is_valid() && mem_->write_u8(base_vaddr_ + kOffDifficultyCursorOrReady, val);
}

uint32_t GTitleCtxView::prog_scan_timer_frames() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffProgScanTimerFrames) : 0u;
}
bool GTitleCtxView::set_prog_scan_timer_frames(uint32_t frames) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffProgScanTimerFrames, frames);
}

float GTitleCtxView::title_transition_param() const noexcept {
    return is_valid() ? mem_->read_f32(base_vaddr_ + kOffTitleTransitionParam) : 0.0f;
}
bool GTitleCtxView::set_title_transition_param(float param) {
    return is_valid() && mem_->write_f32(base_vaddr_ + kOffTitleTransitionParam, param);
}

uint32_t GTitleCtxView::intro_frame_counter() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffIntroFrameCounter) : 0u;
}
bool GTitleCtxView::set_intro_frame_counter(uint32_t frames) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffIntroFrameCounter, frames);
}

uint32_t GTitleCtxView::async_dat_req_handle() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffAsyncDatReqHandle) : 0u;
}
bool GTitleCtxView::set_async_dat_req_handle(uint32_t handle) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffAsyncDatReqHandle, handle);
}

int8_t GTitleCtxView::title_menu_phase() const noexcept {
    return is_valid() ? mem_->read_s8(base_vaddr_ + kOffTitleMenuPhase) : int8_t{0};
}
bool GTitleCtxView::set_title_menu_phase(int8_t phase) {
    return is_valid() && mem_->write_u8(base_vaddr_ + kOffTitleMenuPhase, static_cast<uint8_t>(phase));
}

uint32_t GTitleCtxView::logo_root_obj() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffLogoRootObj) : 0u;
}
bool GTitleCtxView::set_logo_root_obj(uint32_t ptr) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffLogoRootObj, ptr);
}

uint32_t GTitleCtxView::logo_layer_obj(size_t index) const noexcept {
    if (!is_valid() || index >= kLogoLayerObjCount) return 0u;
    return mem_->read_u32(base_vaddr_ + kOffLogoLayerObjBase + static_cast<uint32_t>(index) * 4u);
}
bool GTitleCtxView::set_logo_layer_obj(size_t index, uint32_t ptr) {
    if (!is_valid() || index >= kLogoLayerObjCount) return false;
    return mem_->write_u32(base_vaddr_ + kOffLogoLayerObjBase + static_cast<uint32_t>(index) * 4u, ptr);
}

uint32_t GTitleCtxView::title_menu_panel_obj() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffTitleMenuPanelObj) : 0u;
}
bool GTitleCtxView::set_title_menu_panel_obj(uint32_t ptr) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffTitleMenuPanelObj, ptr);
}

uint32_t GTitleCtxView::difficulty_header_obj() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffDifficultyHeaderObj) : 0u;
}
bool GTitleCtxView::set_difficulty_header_obj(uint32_t ptr) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffDifficultyHeaderObj, ptr);
}

// ============================================================================
// GcPadStateView
// ============================================================================

bool GcPadStateView::is_valid() const noexcept {
    return mem_ != nullptr && base_vaddr_ != 0u && mem_->is_valid_range(base_vaddr_, kSpanBytes);
}

uint32_t GcPadStateView::held() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffHeld) : 0u;
}
bool GcPadStateView::set_held(uint32_t mask) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffHeld, mask);
}

uint32_t GcPadStateView::trig() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffTrig) : 0u;
}
bool GcPadStateView::set_trig(uint32_t mask) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffTrig, mask);
}

uint32_t GcPadStateView::release() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffRelease) : 0u;
}
bool GcPadStateView::set_release(uint32_t mask) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffRelease, mask);
}

uint32_t GcPadStateView::repeat() const noexcept {
    return is_valid() ? mem_->read_u32(base_vaddr_ + kOffRepeat) : 0u;
}
bool GcPadStateView::set_repeat(uint32_t mask) {
    return is_valid() && mem_->write_u32(base_vaddr_ + kOffRepeat, mask);
}

bool GcPadStateView::update_from_held(uint32_t new_held) {
    if (!is_valid()) return false;
    const uint32_t prev = held();
    const uint32_t newly_pressed = new_held & ~prev;
    const uint32_t newly_released = prev & ~new_held;
    return set_held(new_held) && set_trig(newly_pressed) && set_release(newly_released);
}

} // namespace vj::decompiled
