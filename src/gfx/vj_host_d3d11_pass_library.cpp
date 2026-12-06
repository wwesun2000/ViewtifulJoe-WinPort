#include "gfx/vj_host_d3d11_pass_library.hpp"

namespace vj::gfx {

VjHostD3d11PassLibrary::VjHostD3d11PassLibrary(
    size_t state_pool_capacity,
    PresentMonitorConfig latency_cfg,
    PresentClockSource clock
)
    : state_pool_(state_pool_capacity),
      latency_monitor_(
          [&]() {
              latency_cfg.backend = PresentBackendKind::Direct3D11;
              return latency_cfg;
          }(),
          std::move(clock)
      ) {}

void VjHostD3d11PassLibrary::reset() noexcept {
    state_pool_.reset();
    latency_monitor_.reset();
    efb_copy_invalidations_ = 0ull;
    efb_copy_generation_ = 0ull;
    efb_copy_vaddrs_.clear();
    efb_srv_gen_.clear();
}

uint32_t VjHostD3d11PassLibrary::make_blend_state_key(const vj::GXDrawBatch& b) noexcept {
    return (b.blend_type & 1u) |
           ((b.blend_subtract ? 1u : 0u) << 1u) |
           ((b.blend_logic_en ? 1u : 0u) << 2u) |
           ((b.blend_src & 7u) << 3u) |
           ((b.blend_dst & 7u) << 6u) |
           ((b.blend_logic_op & 0xFu) << 9u) |
           ((b.color_update ? 1u : 0u) << 13u) |
           ((b.alpha_update ? 1u : 0u) << 14u) |
           (((b.z_enable ? b.z_func : 3u) & 7u) << 15u);
}

uint32_t VjHostD3d11PassLibrary::make_depth_state_key(const vj::GXDrawBatch& b) noexcept {
    return (b.z_enable ? 1u : 0u) |
           ((b.z_write ? 1u : 0u) << 1u) |
           (((b.z_enable ? b.z_func : 3u) & 7u) << 2u);
}

HostD3d11BlendRoute VjHostD3d11PassLibrary::classify_blend_route(const vj::GXDrawBatch& batch) noexcept {
    if (batch.blend_subtract) {
        return HostD3d11BlendRoute::Subtract;
    }
    if (batch.blend_type != 0u) {
        if (batch.color_update && batch.alpha_update && !batch.blend_logic_en) {
            if (batch.blend_src == 4u && batch.blend_dst == 5u) return HostD3d11BlendRoute::AlphaStandard;
            if (batch.blend_src == 4u && batch.blend_dst == 1u) return HostD3d11BlendRoute::Additive;
        }
        return HostD3d11BlendRoute::CustomBlend;
    }
    if (batch.blend_logic_en) {
        const uint32_t lop = batch.blend_logic_op & 0xFu;
        if (lop == 0u)  return HostD3d11BlendRoute::LogicClear;
        if (lop == 5u)  return HostD3d11BlendRoute::LogicNoop;
        if (lop == 10u) return HostD3d11BlendRoute::LogicInv;
    }
    return HostD3d11BlendRoute::Opaque;
}

uint8_t VjHostD3d11PassLibrary::compute_color_write_mask(const vj::GXDrawBatch& batch) noexcept {
    return static_cast<uint8_t>(
        (batch.color_update ? 0x07u : 0x00u) |
        (batch.alpha_update ? 0x08u : 0x00u)
    );
}

void VjHostD3d11PassLibrary::pack_alpha_compare_constants(
    const vj::GXAlphaCompareState& ac,
    uint32_t& out_enable,
    float& out_ref
) noexcept {
    if (ac.is_always_pass()) {
        out_enable = 0u;
        out_ref    = 0.0f;
        return;
    }
    out_enable =
        (1u << 31u) |
        static_cast<uint32_t>(ac.ref0) |
        (static_cast<uint32_t>(ac.ref1) << 8u) |
        ((static_cast<uint32_t>(ac.comp0) & 7u) << 16u) |
        ((static_cast<uint32_t>(ac.comp1) & 7u) << 19u) |
        ((static_cast<uint32_t>(ac.op) & 3u) << 22u);
    if (ac.is_always_fail()) {
        out_ref = 2.0f;
    } else if (ac.comp0 == vj::GX_CMP_GEQUAL) {
        out_ref = static_cast<float>(ac.ref0) / 255.0f;
    } else if (ac.comp0 == vj::GX_CMP_GREATER) {
        out_ref = (static_cast<float>(ac.ref0) + 0.5f) / 255.0f;
    } else if (ac.comp1 == vj::GX_CMP_GEQUAL) {
        out_ref = static_cast<float>(ac.ref1) / 255.0f;
    } else if (ac.comp1 == vj::GX_CMP_GREATER) {
        out_ref = (static_cast<float>(ac.ref1) + 0.5f) / 255.0f;
    } else {
        out_ref = static_cast<float>(ac.ref0) / 255.0f;
    }
}

bool VjHostD3d11PassLibrary::is_cel_outline_pass(const vj::GXDrawBatch& batch) noexcept {
    const bool solid_or_sub = (batch.blend_type == 0u) || batch.blend_subtract;
    return (batch.proj_type == 0u) &&
           (batch.cull_mode == 1u) &&
           batch.z_enable &&
           solid_or_sub &&
           (batch.tev_mode == 4u || batch.tev_mode == 7u || !batch.has_texture);
}

D3d11SbPipelineKey VjHostD3d11PassLibrary::build_state_block_key(
    const vj::GXDrawBatch& batch,
    bool multisample
) noexcept {
    D3d11SbPipelineKey key{};
    key.raster.cull_mode = VjD3d11StateBlockPool::map_gx_cull_mode(static_cast<uint8_t>(batch.cull_mode & 0xFFu));
    key.raster.front_ccw = true; // Parity with Win32VulkanHost CCW front face lock
    key.raster.scissor_enable = true;
    key.raster.depth_clip = true;
    key.raster.multisample = multisample;

    key.depth.depth_enable = batch.z_enable;
    key.depth.depth_write = batch.z_enable && batch.z_write;
    key.depth.depth_func = VjD3d11StateBlockPool::map_gx_compare_func(
        static_cast<uint8_t>((batch.z_enable ? batch.z_func : 3u) & 7u)
    );

    key.blend.write_mask = compute_color_write_mask(batch);
    if (batch.blend_subtract) {
        key.blend.blend_enable = true;
        key.blend.src_factor = D3d11SbBlendFactor::One;
        key.blend.dst_factor = D3d11SbBlendFactor::One;
        key.blend.blend_op = D3d11SbBlendOp::RevSub;
    } else if (batch.blend_type != 0u) {
        key.blend.blend_enable = true;
        key.blend.src_factor = VjD3d11StateBlockPool::map_gx_blend_factor(static_cast<uint8_t>(batch.blend_src), true);
        key.blend.dst_factor = VjD3d11StateBlockPool::map_gx_blend_factor(static_cast<uint8_t>(batch.blend_dst), false);
        key.blend.blend_op = D3d11SbBlendOp::Add;
    } else {
        key.blend.blend_enable = false;
        key.blend.src_factor = D3d11SbBlendFactor::One;
        key.blend.dst_factor = D3d11SbBlendFactor::Zero;
        key.blend.blend_op = D3d11SbBlendOp::Add;
    }
    return key;
}

HostD3d11StateInternResult VjHostD3d11PassLibrary::intern_draw_batch_state(
    const vj::GXDrawBatch& batch,
    bool multisample
) {
    HostD3d11StateInternResult res{};
    res.canonical_key = build_state_block_key(batch, multisample);
    res.handle = state_pool_.intern(res.canonical_key);
    res.blend_state_key = make_blend_state_key(batch);
    res.depth_state_key = make_depth_state_key(batch);
    res.blend_route = classify_blend_route(batch);
    res.cel_outline = is_cel_outline_pass(batch);
    return res;
}

const D3d11SbPipelineKey* VjHostD3d11PassLibrary::find_interned_state(uint32_t block_id) const noexcept {
    return state_pool_.find_key(block_id);
}

void VjHostD3d11PassLibrary::register_efb_copy_target(uint32_t dest_vaddr) {
    if (dest_vaddr != 0u) {
        efb_copy_vaddrs_.insert(dest_vaddr);
        if (efb_srv_gen_.find(dest_vaddr) == efb_srv_gen_.end()) {
            efb_srv_gen_[dest_vaddr] = efb_copy_generation_;
        }
    }
}

void VjHostD3d11PassLibrary::invalidate_efb_copy_srv_cache(uint32_t dest_vaddr) {
    if (dest_vaddr != 0u) {
        efb_copy_vaddrs_.insert(dest_vaddr);
    }
    ++efb_copy_generation_;
    if (dest_vaddr != 0u) {
        efb_srv_gen_[dest_vaddr] = efb_copy_generation_;
        ++efb_copy_invalidations_;
    } else if (!efb_copy_vaddrs_.empty()) {
        for (const uint32_t vaddr : efb_copy_vaddrs_) {
            efb_srv_gen_[vaddr] = efb_copy_generation_;
        }
        ++efb_copy_invalidations_;
    }
}

uint64_t VjHostD3d11PassLibrary::efb_srv_generation(uint32_t dest_vaddr) const noexcept {
    const auto it = efb_srv_gen_.find(dest_vaddr);
    return (it != efb_srv_gen_.end()) ? it->second : 0ull;
}

bool VjHostD3d11PassLibrary::is_efb_copy_target(uint32_t dest_vaddr) const noexcept {
    return dest_vaddr != 0u && efb_copy_vaddrs_.find(dest_vaddr) != efb_copy_vaddrs_.end();
}

void VjHostD3d11PassLibrary::configure_cel_aa(const CelAaConfig& cfg) noexcept {
    cel_aa_.configure(cfg);
}

CelAaRenderPlan VjHostD3d11PassLibrary::build_cel_aa_plan() const {
    return cel_aa_.build_render_plan();
}

float VjHostD3d11PassLibrary::compute_compensated_ink_px(float base_ink_1x, uint32_t scale) noexcept {
    return VjCelAaCompositor::compute_compensated_ink_px(base_ink_1x, scale);
}

void VjHostD3d11PassLibrary::configure_latency_monitor(const PresentMonitorConfig& cfg) {
    PresentMonitorConfig d3d_cfg = cfg;
    d3d_cfg.backend = PresentBackendKind::Direct3D11;
    latency_monitor_.configure(d3d_cfg);
}

PresentStepResult VjHostD3d11PassLibrary::end_frame_and_pace(double present_wait_ms) {
    return latency_monitor_.end_frame_and_pace(present_wait_ms);
}

PresentLatencySample VjHostD3d11PassLibrary::record_frame_time_ms(double frame_time_ms, double present_wait_ms) {
    return latency_monitor_.record_frame_time_ms(frame_time_ms, present_wait_ms);
}

PresentLatencyHistogram VjHostD3d11PassLibrary::build_latency_histogram() const {
    return latency_monitor_.build_histogram();
}

std::string VjHostD3d11PassLibrary::export_latency_json() const {
    return latency_monitor_.export_telemetry_json();
}

} // namespace vj::gfx
