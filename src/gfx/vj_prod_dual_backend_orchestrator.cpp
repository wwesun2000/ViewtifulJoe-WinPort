#include "vj_prod_dual_backend_orchestrator.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vj::gfx {

namespace {

uint8_t float_to_u8(float v) noexcept {
    const float clamped = (std::max)(0.0f, (std::min)(1.0f, v));
    return static_cast<uint8_t>(std::lround(clamped * 255.0f));
}

bool viewports_equal(const DualViewportRect& a, const DualViewportRect& b) noexcept {
    return a.scissor_x == b.scissor_x &&
           a.scissor_y == b.scissor_y &&
           a.scissor_w == b.scissor_w &&
           a.scissor_h == b.scissor_h &&
           a.has_pillarbox_mask == b.has_pillarbox_mask &&
           std::fabs(a.x - b.x) < 1e-4f &&
           std::fabs(a.y - b.y) < 1e-4f &&
           std::fabs(a.width - b.width) < 1e-4f &&
           std::fabs(a.height - b.height) < 1e-4f &&
           std::fabs(a.content_aspect - b.content_aspect) < 1e-4f;
}

} // namespace

VjProdDualBackendOrchestrator::VjProdDualBackendOrchestrator() noexcept {
    vk_state_.backend    = DualBackendKind::Vulkan13;
    d3d11_state_.backend = DualBackendKind::Direct3D11;
    configure(cfg_);
}

void VjProdDualBackendOrchestrator::configure(const DualOrchestratorConfig& cfg) noexcept {
    cfg_ = cfg;
    cfg_.output_width      = (std::max)(1u, cfg_.output_width);
    cfg_.output_height     = (std::max)(1u, cfg_.output_height);
    cfg_.internal_scale    = (std::max)(1u, (std::min)(6u, cfg_.internal_scale));
    cfg_.msaa_samples      = (std::max)(1u, cfg_.msaa_samples);
    cfg_.ubo_alignment     = (std::max)(uint64_t{16u}, cfg_.ubo_alignment);
    cfg_.ubo_ring_capacity = (std::max)(cfg_.ubo_alignment * uint64_t{4u}, cfg_.ubo_ring_capacity);

    auto apply_track = [this](DualBackendTrackState& t) {
        t.output_width            = cfg_.output_width;
        t.output_height           = cfg_.output_height;
        t.efb_width               = cfg_.output_width * cfg_.internal_scale;
        t.efb_height              = cfg_.output_height * cfg_.internal_scale;
        t.ubo_ring.capacity_bytes = cfg_.ubo_ring_capacity;
        t.ubo_ring.alignment      = cfg_.ubo_alignment;
        t.active_viewport         = compute_surface_viewport(
            surface_mode_, cfg_.aspect_lock, cfg_.output_width, cfg_.output_height);
    };
    apply_track(vk_state_);
    apply_track(d3d11_state_);
}

bool VjProdDualBackendOrchestrator::initialize_headless(std::string& out_info) noexcept {
    vk_state_.headless_ready    = true;
    d3d11_state_.headless_ready = true;
    out_info = "Headless dual-backend parity orchestrator initialized (Vulkan 1.3 + Direct3D 11, no ICD required).";
    return true;
}

void VjProdDualBackendOrchestrator::reset() noexcept {
    frame_counter_ = 0ull;
    surface_mode_  = DualSurfaceMode::Live3DGameplay;
    vk_state_      = DualBackendTrackState{};
    d3d11_state_   = DualBackendTrackState{};
    vk_state_.backend    = DualBackendKind::Vulkan13;
    d3d11_state_.backend = DualBackendKind::Direct3D11;
    last_ubo_      = DualSceneUboPayload{};
    vk_rgba8_.clear();
    d3d11_rgba8_.clear();
    last_diff_ = DualGoldenDiffReport{};
    configure(cfg_);
}

void VjProdDualBackendOrchestrator::set_aspect_lock(DualAspectLock lock) noexcept {
    cfg_.aspect_lock = lock;
    vk_state_.active_viewport = compute_surface_viewport(
        surface_mode_, cfg_.aspect_lock, cfg_.output_width, cfg_.output_height);
    d3d11_state_.active_viewport = vk_state_.active_viewport;
}

void VjProdDualBackendOrchestrator::set_surface_mode(DualSurfaceMode mode) noexcept {
    surface_mode_ = mode;
    vk_state_.active_viewport = compute_surface_viewport(
        surface_mode_, cfg_.aspect_lock, cfg_.output_width, cfg_.output_height);
    d3d11_state_.active_viewport = vk_state_.active_viewport;
}

void VjProdDualBackendOrchestrator::set_output_resolution(uint32_t width, uint32_t height) noexcept {
    cfg_.output_width  = (std::max)(1u, width);
    cfg_.output_height = (std::max)(1u, height);
    configure(cfg_);
}

void VjProdDualBackendOrchestrator::register_efb_copy_target(uint32_t dest_vaddr) {
    if (dest_vaddr == 0u) {
        return;
    }
    vk_state_.efb_copy_vaddrs.insert(dest_vaddr);
    d3d11_state_.efb_copy_vaddrs.insert(dest_vaddr);
}

void VjProdDualBackendOrchestrator::invalidate_efb_copy(uint32_t dest_vaddr) {
    auto apply_invalidation = [dest_vaddr](DualBackendTrackState& t) {
        ++t.efb_copy_invalidations;
        ++t.efb_copy_generation;
        if (dest_vaddr != 0u) {
            t.efb_copy_vaddrs.insert(dest_vaddr);
            t.efb_vaddr_gen[dest_vaddr] = t.efb_copy_generation;
        } else {
            for (const uint32_t va : t.efb_copy_vaddrs) {
                t.efb_vaddr_gen[va] = t.efb_copy_generation;
            }
        }
    };
    apply_invalidation(vk_state_);
    apply_invalidation(d3d11_state_);
}

bool VjProdDualBackendOrchestrator::check_efb_symmetry() const noexcept {
    if (vk_state_.efb_copy_generation != d3d11_state_.efb_copy_generation ||
        vk_state_.efb_copy_invalidations != d3d11_state_.efb_copy_invalidations ||
        vk_state_.efb_copy_vaddrs.size() != d3d11_state_.efb_copy_vaddrs.size()) {
        return false;
    }
    for (const uint32_t va : vk_state_.efb_copy_vaddrs) {
        if (d3d11_state_.efb_copy_vaddrs.find(va) == d3d11_state_.efb_copy_vaddrs.end()) {
            return false;
        }
        if (efb_target_generation(DualBackendKind::Vulkan13, va) !=
            efb_target_generation(DualBackendKind::Direct3D11, va)) {
            return false;
        }
    }
    return true;
}

uint64_t VjProdDualBackendOrchestrator::efb_target_generation(
    DualBackendKind backend,
    uint32_t dest_vaddr
) const noexcept {
    const DualBackendTrackState& t = (backend == DualBackendKind::Vulkan13) ? vk_state_ : d3d11_state_;
    const auto it = t.efb_vaddr_gen.find(dest_vaddr);
    return (it != t.efb_vaddr_gen.end()) ? it->second : 0ull;
}

uint64_t VjProdDualBackendOrchestrator::align_up(uint64_t value, uint64_t alignment) noexcept {
    if (alignment <= 1ull) {
        return value;
    }
    const uint64_t rem = value % alignment;
    return (rem == 0ull) ? value : (value + (alignment - rem));
}

uint64_t VjProdDualBackendOrchestrator::compute_fnv1a64(std::span<const uint8_t> bytes) noexcept {
    uint64_t hash = 14695981039346656037ull;
    for (const uint8_t b : bytes) {
        hash ^= static_cast<uint64_t>(b);
        hash *= 1099511628211ull;
    }
    return hash;
}

DualViewportRect VjProdDualBackendOrchestrator::compute_surface_viewport(
    DualSurfaceMode surface,
    DualAspectLock aspect_lock,
    uint32_t target_w,
    uint32_t target_h
) noexcept {
    const uint32_t w = (std::max)(1u, target_w);
    const uint32_t h = (std::max)(1u, target_h);
    const float fw = static_cast<float>(w);
    const float fh = static_cast<float>(h);
    const float target_aspect = fw / fh;

    DualViewportRect out{};
    const bool force_43_mask =
        (surface == DualSurfaceMode::PrerenderedFmv43) ||
        (surface == DualSurfaceMode::FixedCard2D43);

    const float desired_aspect = force_43_mask ? kBase43Aspect : aspect_ratio_for(aspect_lock);
    out.content_aspect = desired_aspect;

    if (target_aspect > desired_aspect + 1e-4f) {
        out.height = fh;
        out.width  = fh * desired_aspect;
        out.x      = (fw - out.width) * 0.5f;
        out.y      = 0.0f;
        out.has_pillarbox_mask = force_43_mask || (out.x > 0.5f);
    } else if (target_aspect < desired_aspect - 1e-4f) {
        out.width  = fw;
        out.height = fw / desired_aspect;
        out.x      = 0.0f;
        out.y      = (fh - out.height) * 0.5f;
        out.has_pillarbox_mask = false;
    } else {
        out.x      = 0.0f;
        out.y      = 0.0f;
        out.width  = fw;
        out.height = fh;
        out.has_pillarbox_mask = false;
    }

    out.scissor_x = static_cast<uint32_t>((std::max)(0.0f, std::floor(out.x)));
    out.scissor_y = static_cast<uint32_t>((std::max)(0.0f, std::floor(out.y)));
    out.scissor_w = (std::min)(w - out.scissor_x, static_cast<uint32_t>((std::max)(1.0f, std::round(out.width))));
    out.scissor_h = (std::min)(h - out.scissor_y, static_cast<uint32_t>((std::max)(1.0f, std::round(out.height))));
    return out;
}

void VjProdDualBackendOrchestrator::stage_ubo_slice(
    DualUboRingState& ring,
    const DualSceneUboPayload& ubo
) noexcept {
    const uint64_t aligned = align_up(sizeof(DualSceneUboPayload), ring.alignment);
    if (ring.cursor_bytes + aligned > ring.capacity_bytes) {
        ring.cursor_bytes = 0ull;
        ++ring.wrap_count;
    }
    ring.last_offset = ring.cursor_bytes;
    ring.last_size   = aligned;
    ring.cursor_bytes += aligned;

    std::array<uint8_t, sizeof(DualSceneUboPayload)> raw{};
    std::memcpy(raw.data(), &ubo, sizeof(DualSceneUboPayload));
    ring.last_hash = compute_fnv1a64(raw);
}

void VjProdDualBackendOrchestrator::render_headless_rgba8(
    const DualBackendTrackState& track,
    const DualSceneUboPayload& ubo,
    std::vector<uint8_t>& out_rgba8
) {
    const uint32_t w = track.output_width;
    const uint32_t h = track.output_height;
    out_rgba8.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0u);

    const uint8_t cr = float_to_u8(ubo.clear_rgba[0]);
    const uint8_t cg = float_to_u8(ubo.clear_rgba[1]);
    const uint8_t cb = float_to_u8(ubo.clear_rgba[2]);
    const uint8_t ca = float_to_u8(ubo.clear_rgba[3]);

    const uint32_t sx0 = track.active_viewport.scissor_x;
    const uint32_t sy0 = track.active_viewport.scissor_y;
    const uint32_t sx1 = sx0 + track.active_viewport.scissor_w;
    const uint32_t sy1 = sy0 + track.active_viewport.scissor_h;

    const uint8_t gen_mod = static_cast<uint8_t>((ubo.efb_generation * 17ull) & 0x3Fu);

    for (uint32_t y = 0u; y < h; ++y) {
        for (uint32_t x = 0u; x < w; ++x) {
            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4u;
            const bool inside = (x >= sx0 && x < sx1 && y >= sy0 && y < sy1);
            if (!inside) {
                // Masked black pillarbox / letterbox bar
                out_rgba8[idx + 0u] = 0u;
                out_rgba8[idx + 1u] = 0u;
                out_rgba8[idx + 2u] = 0u;
                out_rgba8[idx + 3u] = 255u;
                continue;
            }
            const uint8_t gx = static_cast<uint8_t>(((x - sx0) * 255u) / (std::max)(1u, track.active_viewport.scissor_w));
            const uint8_t gy = static_cast<uint8_t>(((y - sy0) * 255u) / (std::max)(1u, track.active_viewport.scissor_h));
            out_rgba8[idx + 0u] = static_cast<uint8_t>((static_cast<uint32_t>(cr) + gx + gen_mod) & 0xFFu);
            out_rgba8[idx + 1u] = static_cast<uint8_t>((static_cast<uint32_t>(cg) + gy) & 0xFFu);
            out_rgba8[idx + 2u] = cb;
            out_rgba8[idx + 3u] = ca;
        }
    }
}

bool VjProdDualBackendOrchestrator::submit_synchronized_frame(
    const std::array<float, 4>& clear_rgba,
    uint8_t max_allowed_channel_delta
) {
    if (!vk_state_.headless_ready || !d3d11_state_.headless_ready) {
        return false;
    }

    ++frame_counter_;
    vk_state_.active_viewport = compute_surface_viewport(
        surface_mode_, cfg_.aspect_lock, cfg_.output_width, cfg_.output_height);
    d3d11_state_.active_viewport = vk_state_.active_viewport;

    DualSceneUboPayload ubo{};
    ubo.clear_rgba            = clear_rgba;
    ubo.target_aspect_ratio   = vk_state_.active_viewport.content_aspect;
    ubo.cel_outline_depth_bias = kCelDepthBiasConstant;
    ubo.cel_outline_slope_bias = kCelDepthBiasSlope;
    ubo.fxaa_subpix_quality   = kFxaaSubpixQuality;
    ubo.fxaa_edge_threshold   = kFxaaEdgeThreshold;
    ubo.internal_scale        = cfg_.internal_scale;
    ubo.msaa_samples          = cfg_.msaa_samples;
    ubo.ccw_front_face_locked = kPreservesCcwFrontFace ? 1u : 0u;
    ubo.frame_index           = frame_counter_;
    ubo.efb_generation        = vk_state_.efb_copy_generation;
    last_ubo_                 = ubo;

    stage_ubo_slice(vk_state_.ubo_ring, ubo);
    stage_ubo_slice(d3d11_state_.ubo_ring, ubo);

    render_headless_rgba8(vk_state_, ubo, vk_rgba8_);
    render_headless_rgba8(d3d11_state_, ubo, d3d11_rgba8_);

    vk_state_.last_frame_fnv1a    = compute_fnv1a64(vk_rgba8_);
    d3d11_state_.last_frame_fnv1a = compute_fnv1a64(d3d11_rgba8_);
    ++vk_state_.frames_submitted;
    ++d3d11_state_.frames_submitted;

    last_diff_ = compare_rgba8_frames(
        cfg_.output_width, cfg_.output_height, vk_rgba8_, d3d11_rgba8_, max_allowed_channel_delta);
    return last_diff_.within_tolerance;
}

DualGoldenDiffReport VjProdDualBackendOrchestrator::compare_rgba8_frames(
    uint32_t width,
    uint32_t height,
    std::span<const uint8_t> vulkan_rgba8,
    std::span<const uint8_t> d3d11_rgba8,
    uint8_t max_allowed_channel_delta
) noexcept {
    DualGoldenDiffReport rep{};
    rep.width        = width;
    rep.height       = height;
    rep.total_pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
    const size_t expected_bytes = rep.total_pixels * 4u;
    if (vulkan_rgba8.size() != expected_bytes || d3d11_rgba8.size() != expected_bytes || expected_bytes == 0u) {
        return rep;
    }

    rep.vulkan_fnv1a = compute_fnv1a64(vulkan_rgba8);
    rep.d3d11_fnv1a  = compute_fnv1a64(d3d11_rgba8);

    uint64_t total_abs_delta = 0ull;
    for (size_t p = 0u; p < rep.total_pixels; ++p) {
        const size_t base = p * 4u;
        bool pixel_diff = false;
        for (size_t c = 0u; c < 4u; ++c) {
            const int d = std::abs(static_cast<int>(vulkan_rgba8[base + c]) - static_cast<int>(d3d11_rgba8[base + c]));
            const uint8_t du8 = static_cast<uint8_t>(d);
            if (du8 > rep.max_channel_delta) {
                rep.max_channel_delta = du8;
            }
            if (du8 > 0u) {
                pixel_diff = true;
            }
            total_abs_delta += static_cast<uint64_t>(du8);
        }
        if (pixel_diff) {
            ++rep.mismatched_pixels;
        }
    }

    rep.mean_abs_error   = static_cast<double>(total_abs_delta) / static_cast<double>(expected_bytes);
    rep.exact_match      = (rep.mismatched_pixels == 0u && rep.vulkan_fnv1a == rep.d3d11_fnv1a);
    rep.within_tolerance = (rep.max_channel_delta <= max_allowed_channel_delta);
    return rep;
}

DualParityAudit VjProdDualBackendOrchestrator::evaluate_parity(uint8_t max_allowed_channel_delta) const noexcept {
    DualParityAudit audit{};
    audit.frame_index             = frame_counter_;
    audit.viewport_parity         = viewports_equal(vk_state_.active_viewport, d3d11_state_.active_viewport);
    audit.ubo_hash_parity         = (vk_state_.ubo_ring.last_hash == d3d11_state_.ubo_ring.last_hash);
    audit.ubo_offset_parity       = (vk_state_.ubo_ring.last_offset == d3d11_state_.ubo_ring.last_offset);
    audit.efb_generation_parity   = (vk_state_.efb_copy_generation == d3d11_state_.efb_copy_generation);
    audit.efb_invalidation_parity = (vk_state_.efb_copy_invalidations == d3d11_state_.efb_copy_invalidations);
    audit.efb_target_set_parity   = check_efb_symmetry();

    const auto diff = compare_rgba8_frames(
        cfg_.output_width, cfg_.output_height, vk_rgba8_, d3d11_rgba8_, max_allowed_channel_delta);
    audit.golden_rgba8_parity = diff.within_tolerance;
    audit.all_passed =
        audit.viewport_parity &&
        audit.ubo_hash_parity &&
        audit.ubo_offset_parity &&
        audit.efb_generation_parity &&
        audit.efb_invalidation_parity &&
        audit.efb_target_set_parity &&
        audit.golden_rgba8_parity;
    return audit;
}

} // namespace vj::gfx
