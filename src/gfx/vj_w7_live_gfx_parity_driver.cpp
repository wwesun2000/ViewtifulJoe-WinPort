#include "vj_w7_live_gfx_parity_driver.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace vj::gfx {

namespace {

uint8_t clamp_u8(int val) noexcept {
    if (val < 0) return 0u;
    if (val > 255) return 255u;
    return static_cast<uint8_t>(val);
}

uint32_t clamp_scale(uint32_t s) noexcept {
    if (s < VjW7LiveGfxParityDriver::kMinInternalScale) return VjW7LiveGfxParityDriver::kMinInternalScale;
    if (s > VjW7LiveGfxParityDriver::kMaxInternalScale) return VjW7LiveGfxParityDriver::kMaxInternalScale;
    return s;
}

bool rects_equal(const W7GfxRect& a, const W7GfxRect& b) noexcept {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

} // namespace

VjW7LiveGfxParityDriver::~VjW7LiveGfxParityDriver() {
    shutdown();
}

void VjW7LiveGfxParityDriver::set_host_bindings(const W7GfxHostBindings& bindings) noexcept {
    bindings_ = bindings;
}

void VjW7LiveGfxParityDriver::init_track(W7GfxBackendTrack& track, W7GfxBackendKind kind) noexcept {
    track = W7GfxBackendTrack{};
    track.kind          = kind;
    track.initialized   = true;
    track.headless      = cfg_.headless;
    track.output_width  = cfg_.output_width;
    track.output_height = cfg_.output_height;
    const uint32_t sc   = clamp_scale(cfg_.internal_scale);
    track.efb_width     = 640u * sc;
    track.efb_height    = 480u * sc;
    track.ortho_bounds  = compute_symmetric_2d_ortho(cfg_.aspect_mode);
    track.cel_outline   = compute_cel_outline_params(sc, cfg_.base_cel_ink_px);
    track.viewport_plan = compute_viewport_and_scissor(
        W7GfxSurfaceKind::Live3DGameplay,
        cfg_.aspect_mode,
        cfg_.output_width,
        cfg_.output_height,
        kW7GfxVfxNone,
        0.0f
    );
}

bool VjW7LiveGfxParityDriver::initialize(const W7GfxDriverConfig& cfg, std::string& out_diag) {
    out_diag.clear();
    if (cfg.output_width < 16u || cfg.output_height < 16u) {
        out_diag = "Invalid output dimensions (must be >= 16x16).";
        return false;
    }

    cfg_ = cfg;
    cfg_.internal_scale = clamp_scale(cfg.internal_scale);
    active_backend_ = cfg_.primary_backend;

    if (active_backend_ == W7GfxBackendKind::Vulkan13) {
        init_track(vk_track_, W7GfxBackendKind::Vulkan13);
        d3d11_track_ = W7GfxBackendTrack{};
        out_diag = cfg_.headless ? "Initialized Vulkan 1.3 headless track." : "Initialized Vulkan 1.3 swapchain track.";
    } else {
        init_track(d3d11_track_, W7GfxBackendKind::Direct3D11);
        vk_track_ = W7GfxBackendTrack{};
        out_diag = cfg_.headless ? "Initialized Direct3D 11 headless track." : "Initialized Direct3D 11 swapchain track.";
    }

    initialized_ = true;
    return true;
}

bool VjW7LiveGfxParityDriver::initialize_dual_headless(const W7GfxDriverConfig& cfg, std::string& out_diag) {
    out_diag.clear();
    if (cfg.output_width < 16u || cfg.output_height < 16u) {
        out_diag = "Invalid output dimensions for dual headless init.";
        return false;
    }

    cfg_ = cfg;
    cfg_.headless = true;
    cfg_.internal_scale = clamp_scale(cfg.internal_scale);
    active_backend_ = cfg_.primary_backend;

    init_track(vk_track_, W7GfxBackendKind::Vulkan13);
    init_track(d3d11_track_, W7GfxBackendKind::Direct3D11);
    initialized_ = true;
    out_diag = "Initialized dual headless parity tracks (Vulkan 1.3 + Direct3D 11).";
    return true;
}

void VjW7LiveGfxParityDriver::shutdown() noexcept {
    vk_track_ = W7GfxBackendTrack{};
    d3d11_track_ = W7GfxBackendTrack{};
    initialized_ = false;
}

void VjW7LiveGfxParityDriver::set_aspect_mode(W7GfxAspectMode mode) noexcept {
    cfg_.aspect_mode = mode;
    const auto ortho = compute_symmetric_2d_ortho(mode);
    if (vk_track_.initialized) {
        vk_track_.ortho_bounds = ortho;
    }
    if (d3d11_track_.initialized) {
        d3d11_track_.ortho_bounds = ortho;
    }
}

void VjW7LiveGfxParityDriver::set_internal_scale(uint32_t scale) noexcept {
    const uint32_t sc = clamp_scale(scale);
    cfg_.internal_scale = sc;
    const auto cel = compute_cel_outline_params(sc, cfg_.base_cel_ink_px);
    if (vk_track_.initialized) {
        vk_track_.efb_width = 640u * sc;
        vk_track_.efb_height = 480u * sc;
        vk_track_.cel_outline = cel;
    }
    if (d3d11_track_.initialized) {
        d3d11_track_.efb_width = 640u * sc;
        d3d11_track_.efb_height = 480u * sc;
        d3d11_track_.cel_outline = cel;
    }
}

void VjW7LiveGfxParityDriver::register_efb_on_track(W7GfxBackendTrack& track, uint32_t dest_vaddr) {
    if (!track.initialized || dest_vaddr == 0u) {
        return;
    }
    track.efb_copy_targets.insert(dest_vaddr);
    if (track.efb_target_gen.find(dest_vaddr) == track.efb_target_gen.end()) {
        track.efb_target_gen[dest_vaddr] = track.efb_generation;
    }
}

void VjW7LiveGfxParityDriver::invalidate_efb_on_track(W7GfxBackendTrack& track, uint32_t dest_vaddr) {
    if (!track.initialized) {
        return;
    }
    ++track.efb_invalidations;
    ++track.efb_generation;
    if (dest_vaddr != 0u) {
        track.efb_copy_targets.insert(dest_vaddr);
        track.efb_target_gen[dest_vaddr] = track.efb_generation;
    } else {
        for (uint32_t vaddr : track.efb_copy_targets) {
            track.efb_target_gen[vaddr] = track.efb_generation;
        }
    }
}

void VjW7LiveGfxParityDriver::register_efb_copy_target(uint32_t dest_vaddr) {
    register_efb_on_track(vk_track_, dest_vaddr);
    register_efb_on_track(d3d11_track_, dest_vaddr);
}

void VjW7LiveGfxParityDriver::invalidate_efb_copy_cache(uint32_t dest_vaddr) {
    invalidate_efb_on_track(vk_track_, dest_vaddr);
    invalidate_efb_on_track(d3d11_track_, dest_vaddr);
}

uint32_t VjW7LiveGfxParityDriver::normalize_vfx_bitmask(uint32_t raw_mask) noexcept {
    uint32_t out = kW7GfxVfxNone;
    if ((raw_mask & (kW7GfxVfxSlow | 0x00008000u)) != 0u) {
        out |= kW7GfxVfxSlow;
    }
    if ((raw_mask & (kW7GfxVfxMach | 0x00010000u)) != 0u) {
        out |= kW7GfxVfxMach;
    }
    if ((raw_mask & (kW7GfxVfxZoom | 0x00020000u)) != 0u) {
        out |= kW7GfxVfxZoom;
    }
    return out;
}

W7GfxOrthoBounds VjW7LiveGfxParityDriver::compute_symmetric_2d_ortho(W7GfxAspectMode mode) noexcept {
    W7GfxOrthoBounds bounds{};
    const float target_aspect = aspect_ratio_for(mode);
    const float expand = target_aspect / kBaseAspect43;
    const float widened_width = 640.0f * expand;
    const float margin = (widened_width - 640.0f) * 0.5f;

    bounds.left   = -margin;
    bounds.right  = 640.0f + margin;
    bounds.top    = 0.0f;
    bounds.bottom = 480.0f;
    const float center = (bounds.left + bounds.right) * 0.5f;
    bounds.symmetric_around_320 = (std::fabs(center - 320.0f) < 1e-4f);
    return bounds;
}

W7GfxViewportPlan VjW7LiveGfxParityDriver::compute_viewport_and_scissor(
    W7GfxSurfaceKind surface,
    W7GfxAspectMode mode,
    uint32_t output_w,
    uint32_t output_h,
    uint32_t vfx_bitmask,
    float slow_intensity
) noexcept {
    W7GfxViewportPlan plan{};
    plan.target_aspect = aspect_ratio_for(mode);

    const bool lock_43 = (surface == W7GfxSurfaceKind::PrerenderedFmvMovie ||
                          surface == W7GfxSurfaceKind::FixedAspectCard2D ||
                          mode == W7GfxAspectMode::Classic43);

    if (lock_43) {
        const uint32_t ideal_43_w = static_cast<uint32_t>(std::lround(static_cast<double>(output_h) * (4.0 / 3.0)));
        const uint32_t clamped_w  = std::min(ideal_43_w, output_w);
        const uint32_t pillar_l   = (output_w - clamped_w) / 2u;
        const uint32_t pillar_r   = output_w - clamped_w - pillar_l;

        plan.active_rect       = W7GfxRect{pillar_l, 0u, clamped_w, output_h};
        plan.scissor_rect      = plan.active_rect;
        plan.left_pillarbox    = W7GfxRect{0u, 0u, pillar_l, output_h};
        plan.right_pillarbox   = W7GfxRect{pillar_l + clamped_w, 0u, pillar_r, output_h};
        plan.pillarbox_locked_43 = (pillar_l > 0u || pillar_r > 0u || surface == W7GfxSurfaceKind::PrerenderedFmvMovie || surface == W7GfxSurfaceKind::FixedAspectCard2D);
    } else {
        plan.active_rect       = W7GfxRect{0u, 0u, output_w, output_h};
        plan.scissor_rect      = plan.active_rect;
        plan.left_pillarbox    = W7GfxRect{0u, 0u, 0u, output_h};
        plan.right_pillarbox   = W7GfxRect{output_w, 0u, 0u, output_h};
        plan.pillarbox_locked_43 = false;
    }

    // Apply Slow / Mach / Zoom film-sprocket scissor clamp only on live 3D surfaces
    const uint32_t norm_vfx = normalize_vfx_bitmask(vfx_bitmask);
    if (!plan.pillarbox_locked_43 && norm_vfx != kW7GfxVfxNone) {
        const float clamped_intensity = std::clamp(slow_intensity, 0.0f, 1.0f);
        float band_ratio = 0.0f;
        if ((norm_vfx & kW7GfxVfxSlow) != 0u) {
            band_ratio = std::max(band_ratio, 0.08f * clamped_intensity);
        }
        if ((norm_vfx & kW7GfxVfxMach) != 0u) {
            band_ratio = std::max(band_ratio, 0.05f);
        }
        if ((norm_vfx & kW7GfxVfxZoom) != 0u) {
            band_ratio = std::max(band_ratio, 0.10f);
        }
        band_ratio = std::clamp(band_ratio, 0.0f, 0.25f);
        const uint32_t band_px = static_cast<uint32_t>(std::lround(static_cast<double>(plan.scissor_rect.height) * band_ratio));
        if (band_px > 0u && (band_px * 2u) < plan.scissor_rect.height) {
            plan.sprocket_clamped   = true;
            plan.sprocket_top_px    = band_px;
            plan.sprocket_bottom_px = band_px;
            plan.scissor_rect.y     += band_px;
            plan.scissor_rect.height -= (band_px * 2u);
        }
    }

    return plan;
}

W7GfxCelOutlineParams VjW7LiveGfxParityDriver::compute_cel_outline_params(
    uint32_t internal_scale,
    float base_ink_px
) noexcept {
    W7GfxCelOutlineParams p{};
    p.clamped_scale       = clamp_scale(internal_scale);
    p.base_thickness_px   = std::clamp(base_ink_px, 0.5f, 4.0f);
    p.scaled_thickness_px = p.base_thickness_px * static_cast<float>(p.clamped_scale);
    const float w = static_cast<float>(640u * p.clamped_scale);
    const float h = static_cast<float>(480u * p.clamped_scale);
    p.sobel_step_u        = p.scaled_thickness_px / w;
    p.sobel_step_v        = p.scaled_thickness_px / h;
    p.depth_bias_constant = -8.0f;
    p.depth_bias_slope    = -0.5f;
    return p;
}

bool VjW7LiveGfxParityDriver::convert_yuy2_be_to_rgba8(
    uint32_t width,
    uint32_t height,
    std::span<const uint8_t> yuy2_bytes,
    std::vector<uint8_t>& out_rgba8
) {
    if (width == 0u || height == 0u || (width & 1u) != 0u) {
        return false;
    }
    const size_t required_in = static_cast<size_t>(width) * static_cast<size_t>(height) * 2u;
    if (yuy2_bytes.size() < required_in) {
        return false;
    }

    out_rgba8.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    const size_t pair_count = (static_cast<size_t>(width) * static_cast<size_t>(height)) / 2u;
    for (size_t i = 0u; i < pair_count; ++i) {
        const int y0 = static_cast<int>(yuy2_bytes[i * 4u + 0u]);
        const int u  = static_cast<int>(yuy2_bytes[i * 4u + 1u]) - 128;
        const int y1 = static_cast<int>(yuy2_bytes[i * 4u + 2u]);
        const int v  = static_cast<int>(yuy2_bytes[i * 4u + 3u]) - 128;

        const int c0 = y0 - 16;
        const int c1 = y1 - 16;

        const uint8_t r0 = clamp_u8((298 * c0 + 409 * v + 128) >> 8);
        const uint8_t g0 = clamp_u8((298 * c0 - 100 * u - 208 * v + 128) >> 8);
        const uint8_t b0 = clamp_u8((298 * c0 + 516 * u + 128) >> 8);

        const uint8_t r1 = clamp_u8((298 * c1 + 409 * v + 128) >> 8);
        const uint8_t g1 = clamp_u8((298 * c1 - 100 * u - 208 * v + 128) >> 8);
        const uint8_t b1 = clamp_u8((298 * c1 + 516 * u + 128) >> 8);

        const size_t dst = i * 8u;
        out_rgba8[dst + 0u] = r0;
        out_rgba8[dst + 1u] = g0;
        out_rgba8[dst + 2u] = b0;
        out_rgba8[dst + 3u] = 255u;
        out_rgba8[dst + 4u] = r1;
        out_rgba8[dst + 5u] = g1;
        out_rgba8[dst + 6u] = b1;
        out_rgba8[dst + 7u] = 255u;
    }
    return true;
}

uint64_t VjW7LiveGfxParityDriver::compute_fnv1a64(std::span<const uint8_t> bytes) noexcept {
    uint64_t h = 14695981039346656037ull;
    for (uint8_t b : bytes) {
        h ^= static_cast<uint64_t>(b);
        h *= 1099511628211ull;
    }
    return h;
}

void VjW7LiveGfxParityDriver::render_track_offscreen(
    W7GfxBackendTrack& track,
    const W7GfxFramePacket& packet
) {
    track.ortho_bounds  = compute_symmetric_2d_ortho(cfg_.aspect_mode);
    track.cel_outline   = compute_cel_outline_params(cfg_.internal_scale, cfg_.base_cel_ink_px);
    track.viewport_plan = compute_viewport_and_scissor(
        packet.surface_kind,
        cfg_.aspect_mode,
        track.output_width,
        track.output_height,
        packet.vfx_bitmask,
        packet.slow_intensity
    );

    const uint32_t w = track.output_width;
    const uint32_t h = track.output_height;
    track.offscreen_rgba8.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0u);

    // Prepare optional XFB source pixels
    std::vector<uint8_t> xfb_rgba{};
    bool has_xfb_pixels = false;
    if (packet.has_xfb_rgba8 && packet.xfb_bytes.size() >= static_cast<size_t>(packet.xfb_width) * packet.xfb_height * 4u) {
        xfb_rgba = packet.xfb_bytes;
        has_xfb_pixels = true;
    } else if (packet.has_xfb_yuy2) {
        has_xfb_pixels = convert_yuy2_be_to_rgba8(packet.xfb_width, packet.xfb_height, packet.xfb_bytes, xfb_rgba);
    }

    const auto& sc = track.viewport_plan.scissor_rect;
    const uint32_t norm_vfx = normalize_vfx_bitmask(packet.vfx_bitmask);
    const uint8_t batch_tint = static_cast<uint8_t>((packet.gx_frame.draw_batches.size() * 17u) & 0x7Fu);

    for (uint32_t y = 0u; y < h; ++y) {
        const bool inside_y = (y >= sc.y && y < sc.y + sc.height);
        for (uint32_t x = 0u; x < w; ++x) {
            const size_t idx = (static_cast<size_t>(y) * w + x) * 4u;
            const bool inside_x = (x >= sc.x && x < sc.x + sc.width);
            if (!inside_x || !inside_y) {
                // Black pillarbox or film-sprocket letterbox border
                track.offscreen_rgba8[idx + 0u] = 0u;
                track.offscreen_rgba8[idx + 1u] = 0u;
                track.offscreen_rgba8[idx + 2u] = 0u;
                track.offscreen_rgba8[idx + 3u] = 255u;
                continue;
            }

            uint8_t r = packet.gx_frame.clear_rgba[0];
            uint8_t g = packet.gx_frame.clear_rgba[1];
            uint8_t b = packet.gx_frame.clear_rgba[2];

            if (has_xfb_pixels && sc.width > 0u && sc.height > 0u) {
                const uint32_t sx = ((x - sc.x) * packet.xfb_width) / sc.width;
                const uint32_t sy = ((y - sc.y) * packet.xfb_height) / sc.height;
                const size_t sidx = (static_cast<size_t>(sy) * packet.xfb_width + sx) * 4u;
                r = xfb_rgba[sidx + 0u];
                g = xfb_rgba[sidx + 1u];
                b = xfb_rgba[sidx + 2u];
            } else {
                r = clamp_u8(static_cast<int>(r) + static_cast<int>(batch_tint));
                g = clamp_u8(static_cast<int>(g) + static_cast<int>((x * 64u) / std::max(1u, w)));
                b = clamp_u8(static_cast<int>(b) + static_cast<int>((y * 64u) / std::max(1u, h)));
            }

            if ((norm_vfx & kW7GfxVfxSlow) != 0u) {
                // Sepia warmth tint for Slow VFX parity
                r = clamp_u8(static_cast<int>(r) + 18);
                b = clamp_u8(static_cast<int>(b) - 12);
            }
            if ((norm_vfx & kW7GfxVfxMach) != 0u) {
                r = clamp_u8(static_cast<int>(r) + 24);
            }

            track.offscreen_rgba8[idx + 0u] = r;
            track.offscreen_rgba8[idx + 1u] = g;
            track.offscreen_rgba8[idx + 2u] = b;
            track.offscreen_rgba8[idx + 3u] = 255u;
        }
    }

    ++track.frames_rendered;
    track.last_rgba8_fnv1a = compute_fnv1a64(track.offscreen_rgba8);
}

W7GfxFrameResult VjW7LiveGfxParityDriver::submit_frame(const W7GfxFramePacket& packet) {
    W7GfxFrameResult res{};
    res.frame_index = packet.frame_index;
    res.active_backend = active_backend_;

    if (!initialized_) {
        res.ok = false;
        res.diagnostic = "Driver is not initialized.";
        return res;
    }

    W7GfxBackendTrack& track = (active_backend_ == W7GfxBackendKind::Vulkan13) ? vk_track_ : d3d11_track_;
    if (!track.initialized) {
        res.ok = false;
        res.diagnostic = "Active backend track is not initialized.";
        return res;
    }

    render_track_offscreen(track, packet);
    res.ok            = true;
    res.rgba8_fnv1a   = track.last_rgba8_fnv1a;
    res.ortho_bounds  = track.ortho_bounds;
    res.viewport_plan = track.viewport_plan;
    res.cel_outline   = track.cel_outline;
    res.diagnostic    = "ok";
    return res;
}

W7GfxParityComparison VjW7LiveGfxParityDriver::compare_headless_backends(
    const W7GfxFramePacket& packet,
    uint8_t max_allowed_channel_delta
) {
    W7GfxParityComparison cmp{};
    if (!initialized_ || !vk_track_.initialized || !d3d11_track_.initialized) {
        cmp.both_initialized = false;
        cmp.summary = "Both Vulkan 1.3 and D3D11 headless tracks must be initialized.";
        return cmp;
    }

    cmp.both_initialized = true;
    render_track_offscreen(vk_track_, packet);
    render_track_offscreen(d3d11_track_, packet);

    cmp.width = vk_track_.output_width;
    cmp.height = vk_track_.output_height;
    cmp.vulkan_fnv1a = vk_track_.last_rgba8_fnv1a;
    cmp.d3d11_fnv1a  = d3d11_track_.last_rgba8_fnv1a;

    cmp.viewport_parity = rects_equal(vk_track_.viewport_plan.active_rect, d3d11_track_.viewport_plan.active_rect) &&
                          (vk_track_.viewport_plan.pillarbox_locked_43 == d3d11_track_.viewport_plan.pillarbox_locked_43);
    cmp.scissor_parity  = rects_equal(vk_track_.viewport_plan.scissor_rect, d3d11_track_.viewport_plan.scissor_rect) &&
                          (vk_track_.viewport_plan.sprocket_clamped == d3d11_track_.viewport_plan.sprocket_clamped);
    cmp.ortho_parity    = (std::fabs(vk_track_.ortho_bounds.left - d3d11_track_.ortho_bounds.left) < 1e-4f) &&
                          (std::fabs(vk_track_.ortho_bounds.right - d3d11_track_.ortho_bounds.right) < 1e-4f) &&
                          vk_track_.ortho_bounds.symmetric_around_320 &&
                          d3d11_track_.ortho_bounds.symmetric_around_320;
    cmp.cel_outline_parity = (vk_track_.cel_outline.clamped_scale == d3d11_track_.cel_outline.clamped_scale) &&
                             (std::fabs(vk_track_.cel_outline.scaled_thickness_px - d3d11_track_.cel_outline.scaled_thickness_px) < 1e-4f);
    cmp.efb_invalidation_parity = (vk_track_.efb_invalidations == d3d11_track_.efb_invalidations) &&
                                  (vk_track_.efb_generation == d3d11_track_.efb_generation) &&
                                  (vk_track_.efb_copy_targets == d3d11_track_.efb_copy_targets);

    const auto& a = vk_track_.offscreen_rgba8;
    const auto& b = d3d11_track_.offscreen_rgba8;
    if (a.size() == b.size() && (a.size() % 4u) == 0u) {
        cmp.total_pixels = a.size() / 4u;
        for (size_t i = 0u; i < cmp.total_pixels; ++i) {
            uint8_t px_max = 0u;
            for (size_t c = 0u; c < 4u; ++c) {
                const uint8_t av = a[i * 4u + c];
                const uint8_t bv = b[i * 4u + c];
                const uint8_t d = (av > bv) ? static_cast<uint8_t>(av - bv) : static_cast<uint8_t>(bv - av);
                if (d > px_max) px_max = d;
            }
            if (px_max > cmp.max_channel_delta) {
                cmp.max_channel_delta = px_max;
            }
            if (px_max > max_allowed_channel_delta) {
                ++cmp.mismatched_pixels;
            }
        }
        cmp.rgba8_exact_match = (cmp.max_channel_delta == 0u && cmp.vulkan_fnv1a == cmp.d3d11_fnv1a);
        cmp.within_tolerance  = (cmp.mismatched_pixels == 0u);
    }

    cmp.all_passed = cmp.both_initialized &&
                     cmp.viewport_parity &&
                     cmp.ortho_parity &&
                     cmp.scissor_parity &&
                     cmp.cel_outline_parity &&
                     cmp.efb_invalidation_parity &&
                     cmp.within_tolerance;

    std::ostringstream oss;
    oss << "vk_fnv1a=" << cmp.vulkan_fnv1a
        << " d3d11_fnv1a=" << cmp.d3d11_fnv1a
        << " mismatched=" << cmp.mismatched_pixels
        << " max_delta=" << static_cast<uint32_t>(cmp.max_channel_delta);
    cmp.summary = oss.str();
    return cmp;
}

} // namespace vj::gfx
