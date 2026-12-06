#include "gfx/vj_host_vulkan_pass_library.hpp"

#include <algorithm>

namespace vj::gfx {

VjHostVulkanPassLibrary::VjHostVulkanPassLibrary(HostVkUboRingConfig ring_cfg) noexcept
    : ring_cfg_(ring_cfg) {
    if (ring_cfg_.min_uniform_offset_align == 0ull) {
        ring_cfg_.min_uniform_offset_align = 256ull;
    }
    if (ring_cfg_.ring_capacity_bytes == 0ull) {
        ring_cfg_.ring_capacity_bytes = 256ull * 1024ull;
    }
}

void VjHostVulkanPassLibrary::reset() noexcept {
    ubo_cursor_ = 0ull;
    ubo_wraps_ = 0ull;
    efb_copy_invalidations_ = 0ull;
    efb_copy_generation_ = 0ull;
    efb_copy_vaddrs_.clear();
    efb_vaddr_gen_.clear();
    vtx_cache_.reset();
}

uint32_t VjHostVulkanPassLibrary::make_blend_state_key(const vj::GXDrawBatch& b) noexcept {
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

uint64_t VjHostVulkanPassLibrary::make_pipeline_key(
    uint32_t cull_idx,
    uint32_t depth_idx,
    const vj::GXDrawBatch& batch
) noexcept {
    const uint32_t ci = (cull_idx <= 2u) ? cull_idx : 0u;
    const uint32_t di = (depth_idx <= 2u) ? depth_idx : 0u;
    const uint32_t bkey = make_blend_state_key(batch);
    const uint64_t cel_bit = is_cel_outline_pass(batch) ? (1ULL << 18u) : 0ULL;
    return (static_cast<uint64_t>(ci) << 24u) |
           (static_cast<uint64_t>(di) << 20u) |
           cel_bit |
           static_cast<uint64_t>(bkey);
}

bool VjHostVulkanPassLibrary::can_use_prebuilt_pipeline(const vj::GXDrawBatch& batch) noexcept {
    if (is_cel_outline_pass(batch)) {
        return false;
    }
    const bool default_zfunc = (!batch.z_enable || batch.z_func == 3u);
    if (!batch.color_update || !batch.alpha_update || !default_zfunc || batch.blend_subtract || batch.blend_logic_en) {
        return false;
    }
    if (batch.blend_type == 0u) return true;
    if (batch.blend_src == 4u && (batch.blend_dst == 5u || batch.blend_dst == 1u)) return true;
    return false;
}

HostVkBlendRoute VjHostVulkanPassLibrary::classify_blend_route(const vj::GXDrawBatch& batch) noexcept {
    if (batch.blend_subtract) {
        return HostVkBlendRoute::Subtract;
    }
    if (batch.blend_type != 0u) {
        if (batch.color_update && batch.alpha_update && !batch.blend_logic_en) {
            if (batch.blend_src == 4u && batch.blend_dst == 5u) return HostVkBlendRoute::AlphaStandard;
            if (batch.blend_src == 4u && batch.blend_dst == 1u) return HostVkBlendRoute::Additive;
        }
        return HostVkBlendRoute::CustomBlend;
    }
    if (batch.blend_logic_en) {
        const uint32_t lop = batch.blend_logic_op & 0xFu;
        if (lop == 0u)  return HostVkBlendRoute::LogicClear;
        if (lop == 5u)  return HostVkBlendRoute::LogicNoop;
        if (lop == 10u) return HostVkBlendRoute::LogicInv;
    }
    return HostVkBlendRoute::Opaque;
}

uint8_t VjHostVulkanPassLibrary::compute_color_write_mask(const vj::GXDrawBatch& batch) noexcept {
    return static_cast<uint8_t>(
        (batch.color_update ? 0x07u : 0x00u) |
        (batch.alpha_update ? 0x08u : 0x00u)
    );
}

uint32_t VjHostVulkanPassLibrary::gx_zfunc_to_vk_compare_op(uint32_t z_func) noexcept {
    // GX_CMP_NEVER(0)..GX_CMP_ALWAYS(7) maps 1:1 to VK_COMPARE_OP_NEVER(0)..VK_COMPARE_OP_ALWAYS(7)
    return z_func & 7u;
}

uint32_t VjHostVulkanPassLibrary::gx_blend_factor_to_vk_color(uint32_t factor, bool is_src) noexcept {
    switch (factor & 7u) {
        case 0u: return 0u; // VK_BLEND_FACTOR_ZERO
        case 1u: return 1u; // VK_BLEND_FACTOR_ONE
        case 2u: return is_src ? 4u : 2u; // DST_COLOR / SRC_COLOR
        case 3u: return is_src ? 5u : 3u; // ONE_MINUS_DST_COLOR / ONE_MINUS_SRC_COLOR
        case 4u: return 6u; // VK_BLEND_FACTOR_SRC_ALPHA
        case 5u: return 7u; // VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA
        case 6u: return 8u; // VK_BLEND_FACTOR_DST_ALPHA
        case 7u: return 9u; // VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA
        default: return 1u;
    }
}

uint32_t VjHostVulkanPassLibrary::gx_blend_factor_to_vk_alpha(uint32_t factor, bool is_src) noexcept {
    switch (factor & 7u) {
        case 0u: return 0u; // ZERO
        case 1u: return 1u; // ONE
        case 2u: return is_src ? 8u : 6u; // DST_ALPHA / SRC_ALPHA
        case 3u: return is_src ? 9u : 7u; // ONE_MINUS_DST_ALPHA / ONE_MINUS_SRC_ALPHA
        case 4u: return 6u; // SRC_ALPHA
        case 5u: return 7u; // ONE_MINUS_SRC_ALPHA
        case 6u: return 8u; // DST_ALPHA
        case 7u: return 9u; // ONE_MINUS_DST_ALPHA
        default: return 1u;
    }
}

void VjHostVulkanPassLibrary::pack_alpha_compare_constants(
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

bool VjHostVulkanPassLibrary::is_cel_outline_pass(const vj::GXDrawBatch& batch) noexcept {
    const bool solid_or_sub = (batch.blend_type == 0u) || batch.blend_subtract;
    return (batch.proj_type == 0u) &&
           (batch.cull_mode == 1u) &&
           batch.z_enable &&
           solid_or_sub &&
           (batch.tev_mode == 4u || batch.tev_mode == 7u || !batch.has_texture);
}

void VjHostVulkanPassLibrary::register_efb_copy_target(uint32_t dest_vaddr) {
    if (dest_vaddr != 0u) {
        efb_copy_vaddrs_.insert(dest_vaddr);
        if (efb_vaddr_gen_.find(dest_vaddr) == efb_vaddr_gen_.end()) {
            efb_vaddr_gen_[dest_vaddr] = efb_copy_generation_;
        }
    }
}

void VjHostVulkanPassLibrary::invalidate_efb_copy_texture_cache(uint32_t dest_vaddr) {
    if (dest_vaddr != 0u) {
        efb_copy_vaddrs_.insert(dest_vaddr);
    }
    ++efb_copy_generation_;
    if (dest_vaddr != 0u) {
        efb_vaddr_gen_[dest_vaddr] = efb_copy_generation_;
        ++efb_copy_invalidations_;
    } else if (!efb_copy_vaddrs_.empty()) {
        for (const uint32_t vaddr : efb_copy_vaddrs_) {
            efb_vaddr_gen_[vaddr] = efb_copy_generation_;
        }
        ++efb_copy_invalidations_;
    }
}

uint64_t VjHostVulkanPassLibrary::efb_target_generation(uint32_t dest_vaddr) const noexcept {
    const auto it = efb_vaddr_gen_.find(dest_vaddr);
    return (it != efb_vaddr_gen_.end()) ? it->second : 0ull;
}

bool VjHostVulkanPassLibrary::is_efb_copy_target(uint32_t dest_vaddr) const noexcept {
    return dest_vaddr != 0u && efb_copy_vaddrs_.find(dest_vaddr) != efb_copy_vaddrs_.end();
}

uint64_t VjHostVulkanPassLibrary::align_up(uint64_t value, uint64_t alignment) noexcept {
    if (alignment <= 1ull) return value;
    const uint64_t rem = value % alignment;
    return (rem == 0ull) ? value : (value + (alignment - rem));
}

void VjHostVulkanPassLibrary::configure_ubo_ring(HostVkUboRingConfig cfg) noexcept {
    ring_cfg_.min_uniform_offset_align = (cfg.min_uniform_offset_align == 0ull) ? 256ull : cfg.min_uniform_offset_align;
    ring_cfg_.ring_capacity_bytes = (cfg.ring_capacity_bytes == 0ull) ? (256ull * 1024ull) : cfg.ring_capacity_bytes;
    reset_ubo_ring();
}

void VjHostVulkanPassLibrary::reset_ubo_ring() noexcept {
    ubo_cursor_ = 0ull;
    ubo_wraps_ = 0ull;
}

HostVkUboSlice VjHostVulkanPassLibrary::allocate_ubo_slice(uint64_t byte_size) noexcept {
    HostVkUboSlice slice{};
    if (byte_size == 0ull) {
        return slice;
    }
    const uint64_t aligned = align_up(byte_size, ring_cfg_.min_uniform_offset_align);
    if (aligned > ring_cfg_.ring_capacity_bytes) {
        return slice;
    }
    if (ubo_cursor_ + aligned > ring_cfg_.ring_capacity_bytes) {
        ubo_cursor_ = 0ull;
        ++ubo_wraps_;
        slice.wrapped = true;
    }
    slice.offset_bytes = ubo_cursor_;
    slice.aligned_size = aligned;
    slice.valid = true;
    ubo_cursor_ += aligned;
    return slice;
}

HostVkL10nQuadPacket VjHostVulkanPassLibrary::build_l10n_overlay_quad(
    float x,
    float y,
    float width,
    float height,
    float viewport_w,
    float viewport_h,
    uint32_t rgba8
) noexcept {
    HostVkL10nQuadPacket pkt{};
    const float vw = (viewport_w > 1.0f) ? viewport_w : 640.0f;
    const float vh = (viewport_h > 1.0f) ? viewport_h : 480.0f;
    const float w = std::clamp<float>(width, 0.0f, vw);
    const float h = std::clamp<float>(height, 0.0f, vh);
    const float cx = std::clamp<float>(x, 0.0f, vw - w);
    const float cy = std::clamp<float>(y, 0.0f, vh - h);

    pkt.clamped_x = cx;
    pkt.clamped_y = cy;
    pkt.width = w;
    pkt.height = h;

    const float r = static_cast<float>((rgba8 >> 24u) & 0xFFu) / 255.0f;
    const float g = static_cast<float>((rgba8 >> 16u) & 0xFFu) / 255.0f;
    const float b = static_cast<float>((rgba8 >> 8u) & 0xFFu) / 255.0f;
    const float a = static_cast<float>(rgba8 & 0xFFu) / 255.0f;

    const float x0 = cx;
    const float y0 = cy;
    const float x1 = cx + w;
    const float y1 = cy + h;

    const float coords[4][4] = {
        {x0, y0, 0.0f, 0.0f},
        {x1, y0, 1.0f, 0.0f},
        {x1, y1, 1.0f, 1.0f},
        {x0, y1, 0.0f, 1.0f}
    };
    for (size_t i = 0u; i < 4u; ++i) {
        vj::GXVertex& v = pkt.vertices[i];
        v.pos[0] = coords[i][0];
        v.pos[1] = coords[i][1];
        v.pos[2] = 0.0f;
        v.nrm[0] = 0.0f;
        v.nrm[1] = 0.0f;
        v.nrm[2] = 1.0f;
        v.color0[0] = r;
        v.color0[1] = g;
        v.color0[2] = b;
        v.color0[3] = a;
        v.uv0[0] = coords[i][2];
        v.uv0[1] = coords[i][3];
    }
    pkt.indices = {0u, 1u, 2u, 0u, 2u, 3u};
    return pkt;
}

const VtxFmtCompiledDecl& VjHostVulkanPassLibrary::intern_vertex_layout(const VtxFmtLayoutKey& key) {
    return vtx_cache_.get_or_build(key);
}

bool VjHostVulkanPassLibrary::save_pipeline_cache(
    const std::filesystem::path& path,
    const VkPipeCacheDeviceIdentity& identity,
    std::span<const uint8_t> driver_payload,
    std::string& out_err
) {
    const std::vector<uint8_t> blob = VjVulkanPipelineCacheIo::build_blob(identity, driver_payload);
    return VjVulkanPipelineCacheIo::save_atomic(path, blob, out_err);
}

VkPipeCacheLoadResult VjHostVulkanPassLibrary::load_pipeline_cache(
    const std::filesystem::path& path,
    const VkPipeCacheDeviceIdentity& expected_device
) {
    return VjVulkanPipelineCacheIo::load_validated(path, expected_device);
}

bool VjHostVulkanPassLibrary::export_screenshot_png(
    const std::filesystem::path& path,
    uint32_t width,
    uint32_t height,
    ShotWriterPixelFormat fmt,
    std::span<const uint8_t> pixels,
    std::string& out_err
) {
    return VjScreenshotPngBmpWriter::write_png_file(path, width, height, fmt, pixels, out_err);
}

bool VjHostVulkanPassLibrary::export_screenshot_bmp(
    const std::filesystem::path& path,
    uint32_t width,
    uint32_t height,
    ShotWriterPixelFormat fmt,
    ShotWriterBmpDepth depth,
    std::span<const uint8_t> pixels,
    std::string& out_err
) {
    return VjScreenshotPngBmpWriter::write_bmp_file(path, width, height, fmt, depth, pixels, out_err);
}

} // namespace vj::gfx
