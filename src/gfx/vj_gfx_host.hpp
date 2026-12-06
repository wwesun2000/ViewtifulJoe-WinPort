#pragma once

#include "vj_config.hpp"
#include "vj_d3d11_host.hpp"
#include "vj_vulkan_host.hpp"
#include <memory>
#include <string>
#include <vector>

namespace vj {

// Unified dual-backend rendering host (Vulkan 1.3 + Direct3D 11 with automatic fallback).
class DualBackendHost {
public:
    explicit DualBackendHost(RuntimeConfig& cfg) : cfg_(cfg) {}
    ~DualBackendHost() { shutdown(); }

    DualBackendHost(const DualBackendHost&) = delete;
    DualBackendHost& operator=(const DualBackendHost&) = delete;

    bool initialize(std::string& err_msg, bool headless = false, bool hidden_window = false) {
        shutdown();
        if (cfg_.backend == GraphicsBackend::Vulkan13) {
            vulkan_ = std::make_unique<Win32VulkanHost>(cfg_);
            std::string vk_err;
            if (vulkan_->initialize(vk_err, headless, hidden_window)) {
                active_backend_ = GraphicsBackend::Vulkan13;
                return true;
            }
            vulkan_.reset();
            err_msg = "Vulkan 1.3 unavailable (" + vk_err + "), falling back to Direct3D 11.";
        }
        d3d11_ = std::make_unique<Win32D3D11Host>(cfg_);
        std::string d3d_err;
        if (d3d11_->initialize(d3d_err, headless, hidden_window)) {
            active_backend_ = GraphicsBackend::Direct3D11;
            return true;
        }
        d3d11_.reset();
        err_msg = d3d_err;
        return false;
    }

    void shutdown() {
        if (vulkan_) { vulkan_->shutdown(); vulkan_.reset(); }
        if (d3d11_)  { d3d11_->shutdown();  d3d11_.reset(); }
    }

    bool is_initialized() const noexcept {
        return (vulkan_ && vulkan_->is_initialized()) || (d3d11_ && d3d11_->is_initialized());
    }

    GraphicsBackend active_backend() const noexcept { return active_backend_; }

    void set_presentation_surface(PresentationSurfaceKind surface) noexcept {
        if (vulkan_) vulkan_->set_presentation_surface(surface);
        if (d3d11_)  d3d11_->set_presentation_surface(surface);
    }

    PresentationSurfaceKind presentation_surface() const noexcept {
        if (vulkan_) return vulkan_->presentation_surface();
        if (d3d11_)  return d3d11_->presentation_surface();
        return PresentationSurfaceKind::Live3DGameplay;
    }

    bool pump_messages() {
        if (vulkan_) return vulkan_->pump_messages();
        if (d3d11_)  return d3d11_->pump_messages();
        return false;
    }

    void begin_frame(float r = 0.04f, float g = 0.06f, float b = 0.12f) {
        if (vulkan_) vulkan_->begin_frame(r, g, b);
        else if (d3d11_) d3d11_->begin_frame(r, g, b);
    }

    bool submit_xfb_rgba8(uint32_t w, uint32_t h, const uint8_t* rgba8, bool display_as_43 = true) {
        if (vulkan_) return vulkan_->submit_xfb_rgba8(w, h, rgba8, display_as_43);
        if (d3d11_)  return d3d11_->submit_xfb_rgba8(w, h, rgba8, display_as_43);
        return false;
    }

    bool submit_xfb_yuy2(uint32_t w, uint32_t h, const uint8_t* yuy2_be, size_t src_byte_len,
                         uint32_t src_stride_bytes = 0u, bool display_as_43 = true) {
        if (vulkan_) return vulkan_->submit_xfb_yuy2(w, h, yuy2_be, src_byte_len, src_stride_bytes, display_as_43);
        if (d3d11_)  return d3d11_->submit_xfb_yuy2(w, h, yuy2_be, src_byte_len, src_stride_bytes, display_as_43);
        return false;
    }

    void render_frame(const GXFrameData& frame, const TextureDecodeFn& decode_fn = {}) {
        if (vulkan_) vulkan_->render_frame(frame, decode_fn);
        else if (d3d11_) d3d11_->render_frame(frame, decode_fn);
    }

    void end_frame_and_present() {
        if (vulkan_) vulkan_->end_frame_and_present();
        else if (d3d11_) d3d11_->end_frame_and_present();
    }

    void invalidate_efb_copy_texture_cache(uint32_t vaddr) {
        if (vulkan_) vulkan_->invalidate_efb_copy_texture_cache(vaddr);
        else if (d3d11_) d3d11_->invalidate_efb_copy_texture_cache(vaddr);
    }

    bool render_efb_and_capture(const GXFrameData& frame, const TextureDecodeFn& decode_fn,
                                uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba) {
        if (vulkan_) return vulkan_->render_efb_and_capture(frame, decode_fn, out_w, out_h, out_rgba);
        return d3d11_ && d3d11_->render_efb_and_capture(frame, decode_fn, out_w, out_h, out_rgba);
    }

    bool copy_efb_to_gpu_texture(const GXBoundTexture& target, const GXFrameData& frame, const TextureDecodeFn& decode_fn) {
        if (vulkan_) return vulkan_->copy_efb_to_gpu_texture(target, frame, decode_fn);
        return false;
    }

    GpuHostDiagnostics gpu_diagnostics() const {
        return vulkan_ ? vulkan_->gpu_diagnostics() : (d3d11_ ? d3d11_->gpu_diagnostics() : GpuHostDiagnostics{});
    }

    uint64_t completed_output_frames() const noexcept {
        return vulkan_ ? vulkan_->completed_output_frames() : (d3d11_ ? d3d11_->completed_output_frames() : 0u);
    }

    void enable_desktop_present() { if (vulkan_) vulkan_->enable_desktop_present(); }
    bool can_reuse_output(uint64_t submission) const noexcept {
        return vulkan_ ? vulkan_->can_reuse_output(submission) : submission && submission == completed_output_frames();
    }
    uint64_t submitted_output_frames() const noexcept {
        return vulkan_ ? vulkan_->submitted_output_frames() : completed_output_frames();
    }

    const char* dxgi_present_status() const noexcept {
        if (!d3d11_ || !d3d11_->window_present_observed()) return "unobserved";
        return d3d11_->last_present_occluded() ? "occluded" : "active";
    }

    bool capture_framebuffer_rgba8(uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba) {
        if (vulkan_) return vulkan_->capture_framebuffer_rgba8(out_w, out_h, out_rgba);
        if (d3d11_)  return d3d11_->capture_framebuffer_rgba8(out_w, out_h, out_rgba);
        return false;
    }

    bool dump_framebuffer_bmp(const std::string& path) {
        if (vulkan_) return vulkan_->dump_framebuffer_bmp(path);
        if (d3d11_)  return d3d11_->dump_framebuffer_bmp(path);
        return false;
    }

    bool dump_framebuffer_png(const std::string& path) {
        if (vulkan_) return vulkan_->dump_framebuffer_png(path);
        if (d3d11_)  return d3d11_->dump_framebuffer_png(path);
        return false;
    }

    uint32_t efb_width() const noexcept { return vulkan_ ? vulkan_->efb_width() : (d3d11_ ? d3d11_->efb_width() : 0u); }
    uint32_t efb_height() const noexcept { return vulkan_ ? vulkan_->efb_height() : (d3d11_ ? d3d11_->efb_height() : 0u); }
    uint32_t output_width() const noexcept { return vulkan_ ? vulkan_->output_width() : (d3d11_ ? d3d11_->output_width() : 0u); }
    uint32_t output_height() const noexcept { return vulkan_ ? vulkan_->output_height() : (d3d11_ ? d3d11_->output_height() : 0u); }

private:
    RuntimeConfig&                   cfg_;
    GraphicsBackend                  active_backend_ = GraphicsBackend::Direct3D11;
    std::unique_ptr<Win32VulkanHost> vulkan_;
    std::unique_ptr<Win32D3D11Host>  d3d11_;
};

} // namespace vj
