#include "vj_config.hpp"
#include "vj_d3d11_host.hpp"
#include "vj_vulkan_host.hpp"
#include "vj_gfx_host.hpp"
#include "vj_l10n.hpp"
#include "ngc_logger.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

bool has_non_black_pixels(const std::vector<uint8_t>& rgba) {
    size_t lit = 0u;
    for (size_t i = 0u; i + 3u < rgba.size(); i += 4u) {
        if (rgba[i + 0u] > 20u || rgba[i + 1u] > 20u || rgba[i + 2u] > 20u) {
            ++lit;
        }
    }
    return lit > 1000u;
}

vj::GXFrameData build_smoke_frame() {
    vj::GXFrameData frame{};
    frame.clear_rgba[0] = 16u;
    frame.clear_rgba[1] = 20u;
    frame.clear_rgba[2] = 36u;
    frame.clear_rgba[3] = 255u;

    // 2D comic action banner quad (untextured, vertex color)
    frame.vertices = {
        {{120.0f, 160.0f, 0.2f}, {0,0,1}, {0.90f, 0.13f, 0.09f, 0.92f}, {0.0f, 0.0f}},
        {{520.0f, 160.0f, 0.2f}, {0,0,1}, {1.00f, 0.82f, 0.12f, 0.92f}, {1.0f, 0.0f}},
        {{520.0f, 300.0f, 0.2f}, {0,0,1}, {1.00f, 0.82f, 0.12f, 0.92f}, {1.0f, 1.0f}},
        {{120.0f, 300.0f, 0.2f}, {0,0,1}, {0.90f, 0.13f, 0.09f, 0.92f}, {0.0f, 1.0f}},
    };
    frame.indices = {0u, 1u, 2u, 0u, 2u, 3u};

    vj::GXDrawBatch batch{};
    batch.index_offset = 0u;
    batch.index_count  = 6u;
    batch.proj_type    = 1u;
    vj::fill_ortho_rect(batch.proj_mtx, 0.0f, 0.0f, 640.0f, 480.0f);
    batch.z_enable   = false;
    batch.z_write    = false;
    batch.blend_type = 1u;
    batch.tev_mode   = 4u; // PASSCLR
    frame.draw_batches.push_back(batch);

    // Comic CJK + English UTF-8 overlay text (including right-edge clamp test)
    vj::GXOverlayTextItem ov1{};
    ov1.x     = 48.0f;
    ov1.y     = 340.0f;
    ov1.scale = 0.85f;
    ov1.rgba  = static_cast<uint32_t>(vj::l10n::ComicPaletteToken::VfxGold);
    ov1.text  = vj::l10n::wrap_text_kinsoku("变身！红侠乔伊！\nHenshin-a-Go-Go, Baby!", 36u);
    frame.overlay_texts.push_back(ov1);

    vj::GXOverlayTextItem ov2{};
    ov2.x     = 580.0f; // Intentionally near right edge to verify shared edge clamping
    ov2.y     = 420.0f;
    ov2.scale = 0.74f;
    ov2.rgba  = static_cast<uint32_t>(vj::l10n::ComicPaletteToken::DialogueWhite);
    ov2.text  = "VFX SLOW / MACH SPEED / ZOOM";
    frame.overlay_texts.push_back(ov2);

    return frame;
}

struct SmokeMatrixCase {
    const char*         label;
    vj::AspectRatioMode aspect;
    uint32_t            out_w;
    uint32_t            out_h;
    uint32_t            efb_scale;
};

constexpr std::array<SmokeMatrixCase, 6> kSmokeMatrix = {{
    {"4_3_1x",  vj::AspectRatioMode::Original_4_3,    640u, 480u, 1u},
    {"4_3_2x",  vj::AspectRatioMode::Original_4_3,    640u, 480u, 2u},
    {"16_9_1x", vj::AspectRatioMode::Widescreen_16_9, 640u, 360u, 1u},
    {"16_9_2x", vj::AspectRatioMode::Widescreen_16_9, 640u, 360u, 2u},
    {"21_9_1x", vj::AspectRatioMode::Ultrawide_21_9,  840u, 360u, 1u},
    {"21_9_2x", vj::AspectRatioMode::Ultrawide_21_9,  840u, 360u, 2u},
}};

template <typename Host>
bool verify_efb_only_and_stream_reuse(Host& host, const vj::GXFrameData& input, const char* backend);

template <typename HostT>
int run_headless_smoke_matrix(
    const char* backend_name,
    vj::GraphicsBackend backend_enum,
    bool skip_if_unavailable,
    const std::vector<uint8_t>& xfb,
    const std::vector<uint8_t>& xfb_yuy2,
    const vj::GXFrameData& frame,
    const std::string& out_prefix
) {
    auto verify_png_file = [](const std::string& p) -> bool {
        std::ifstream ifs(p, std::ios::binary);
        if (!ifs) return false;
        unsigned char sig[8]{};
        ifs.read(reinterpret_cast<char*>(sig), 8);
        return ifs.gcount() == 8 && sig[0] == 137u && sig[1] == 80u && sig[2] == 78u && sig[3] == 71u;
    };

    int failures = 0;
    for (size_t i = 0u; i < kSmokeMatrix.size(); ++i) {
        const auto& tc = kSmokeMatrix[i];
        vj::RuntimeConfig cfg{};
        cfg.backend               = backend_enum;
        cfg.render_width          = tc.out_w;
        cfg.render_height         = tc.out_h;
        cfg.internal_scale_factor = tc.efb_scale;
        cfg.msaa_mode             = i == 0u ? vj::AntiAliasingMode::MSAA_2x : vj::AntiAliasingMode::Off;
        cfg.enable_fxaa           = true;
        cfg.aspect_ratio          = tc.aspect;
        cfg.sanitize();

        uint32_t exp_efb_w = 0u, exp_efb_h = 0u;
        vj::compute_efb_dimensions(cfg, cfg.render_height, exp_efb_w, exp_efb_h);

        HostT host(cfg);
        std::string err;
        if (!host.initialize(err, true, true)) {
            if (skip_if_unavailable && i == 0u) {
                std::printf("[SKIP] %s headless unavailable on this machine: %s\n", backend_name, err.c_str());
                return 0;
            }
            std::fprintf(stderr, "[FAIL] %s headless init failed (%s): %s\n", backend_name, tc.label, err.c_str());
            ++failures;
            continue;
        }

        if (host.efb_width() != exp_efb_w || host.efb_height() != exp_efb_h) {
            std::fprintf(stderr, "[FAIL] %s EFB size mismatch (%s): got %ux%u expected %ux%u\n",
                         backend_name, tc.label, host.efb_width(), host.efb_height(), exp_efb_w, exp_efb_h);
            ++failures;
        }

        host.begin_frame();
        host.submit_xfb_yuy2(640u, 448u, xfb_yuy2.data(), xfb_yuy2.size());
        host.submit_xfb_rgba8(640u, 480u, xfb.data());
        host.render_frame(frame);
        host.end_frame_and_present();

        uint32_t w = 0u, h = 0u;
        std::vector<uint8_t> rgba;
        const bool cap_ok = host.capture_framebuffer_rgba8(w, h, rgba) &&
                            w == tc.out_w && h == tc.out_h &&
                            has_non_black_pixels(rgba);
        if (!cap_ok) {
            std::fprintf(stderr, "[FAIL] %s headless capture/pixel check failed (%s, %ux%u)\n",
                         backend_name, tc.label, w, h);
            ++failures;
            continue;
        }

        // Export BMP + PNG on the canonical 16:9 1x case (keeps artifact directory compact)
        if (tc.aspect == vj::AspectRatioMode::Widescreen_16_9 && tc.efb_scale == 1u) {
            const std::string bmp_path = out_prefix + ".bmp";
            const std::string png_path = out_prefix + ".png";
            if (!host.dump_framebuffer_bmp(bmp_path) ||
                !host.dump_framebuffer_png(png_path) ||
                !verify_png_file(png_path)) {
                std::fprintf(stderr, "[FAIL] %s BMP/PNG export failed (%s)\n", backend_name, tc.label);
                ++failures;
                continue;
            }
        }
        if (i == 0u && !verify_efb_only_and_stream_reuse(host, frame, backend_name)) {
            std::fprintf(stderr, "[FAIL] %s offscreen capture or GPU streaming regression\n", backend_name);
            ++failures;
        }
        std::printf("[PASS] %s headless %s (out=%ux%u, efb=%ux%u, lit pixels verified)\n",
                    backend_name, tc.label, w, h, host.efb_width(), host.efb_height());
    }
    return failures;
}

template <typename Host>
bool verify_efb_only_and_stream_reuse(Host& host, const vj::GXFrameData& input, const char* backend) {
    auto frame = input;
    frame.overlay_texts.clear();
    auto& first = frame.draw_batches.front();
    first.blend_type = 0u;
    first.has_texture = true;
    first.tev_mode = 3u;
    first.texture.width = first.texture.height = 4u;
    first.texture.content_hash = 7u;
    // Over 4096 batches used to alias the final Vulkan uniform slot.
    auto clipped = first;
    clipped.scissor[0] = 121u;
    clipped.scissor[1] = 161u;
    clipped.scissor[2] = 1u;
    clipped.scissor[3] = 1u;
    frame.draw_batches.resize(4102u, clipped);
    frame.draw_batches.back().tev_mode = 4u;
    frame.vertices.resize(70000u);
    frame.indices.resize(196620u, 0u);
    const vj::TextureDecodeFn decode = [](const auto&, const auto&) {
        std::vector<uint8_t> texture(4u * 4u * 4u);
        for (size_t i = 0u; i < texture.size(); i += 4u) {
            texture[i + 1u] = 240u;
            texture[i + 3u] = 255u;
        }
        return texture;
    };
    const uint64_t completed = host.completed_output_frames();
    uint32_t w = 0u, h = 0u;
    std::vector<uint8_t> pixels;
    if (!host.render_efb_and_capture(frame, decode, w, h, pixels) || w != host.efb_width() ||
        h != host.efb_height() || host.completed_output_frames() != completed) return false;
    const size_t center = (static_cast<size_t>(h / 2u) * w + w / 2u) * 4u;
    if (pixels[center + 1u] < 200u || pixels[center] > 40u) return false;

    host.begin_frame();
    host.render_frame(frame, decode);
    host.end_frame_and_present();
    host.end_frame_and_present();
    const auto diag = host.gpu_diagnostics();
    std::printf("[GPU] %s adapter=%s hardware=%d samples=%u states=%zu texture=%llu/%llu pools=%zu draws=%zu triangles=%zu\n",
                backend, diag.adapter_name.c_str(), diag.hardware_accelerated, diag.msaa_samples,
                diag.cached_pipeline_states, static_cast<unsigned long long>(diag.texture_hits),
                static_cast<unsigned long long>(diag.texture_misses), diag.descriptor_pools,
                diag.last_draw_batches, diag.last_triangles);
    return host.completed_output_frames() == completed + 1u && !diag.adapter_name.empty() &&
           diag.cached_pipeline_states != 0u && diag.texture_hits != 0u && diag.texture_misses == 1u &&
           diag.last_draw_batches == frame.draw_batches.size() && diag.last_triangles == 2u * frame.draw_batches.size();
}

#ifdef _WIN32
template <typename Host>
bool verify_window_lifecycle(const wchar_t* window_class, const vj::GXFrameData& frame) {
    vj::RuntimeConfig cfg{};
    cfg.render_width = 640u;
    cfg.render_height = 480u;
    cfg.window_mode = vj::WindowMode::Windowed;
    cfg.aspect_ratio = vj::AspectRatioMode::Original_4_3;
    cfg.internal_scale_factor = 1u;
    Host host(cfg);
    std::string error;
    if (!host.initialize(error, false, false)) {
        std::fprintf(stderr, "[FAIL] Windowed GPU initialization: %s\n", error.c_str());
        return false;
    }

    struct WindowLookup { const wchar_t* class_name; HWND window = nullptr; } lookup{window_class};
    EnumThreadWindows(GetCurrentThreadId(), [](HWND candidate, LPARAM data) -> BOOL {
        auto& search = *reinterpret_cast<WindowLookup*>(data);
        wchar_t class_name[64]{};
        if (GetClassNameW(candidate, class_name, 64) && std::wstring_view(class_name) == search.class_name) {
            search.window = candidate;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&lookup));
    const HWND window = lookup.window;
    const auto fail = [&](const char* step) {
        std::fprintf(stderr, "[FAIL] Window GPU lifecycle at %s (output=%ux%u, completed=%llu)\n",
                     step, host.output_width(), host.output_height(),
                     static_cast<unsigned long long>(host.completed_output_frames()));
        return false;
    };
    if (!window) return fail("owned window lookup");
    const auto display = [&] {
        host.begin_frame();
        host.render_frame(frame);
        host.end_frame_and_present();
    };
    display();
    const auto initial = host.completed_output_frames();
    if (initial != 1u) return fail("initial Present");
    if constexpr (requires { host.last_present_occluded(); }) {
        if (host.last_present_occluded()) std::puts("[GPU] DXGI window occluded. Verifying GPU EFB output and resize.");
    }

    uint32_t w = 0u, h = 0u;
    std::vector<uint8_t> pixels;
    if (!host.render_efb_and_capture(frame, {}, w, h, pixels) || !has_non_black_pixels(pixels)) {
        return fail("EFB-only capture");
    }
    if (host.completed_output_frames() != initial) return fail("EFB-only Present isolation");

    ShowWindow(window, SW_MINIMIZE);
    (void)host.pump_messages();
    display();
    if (host.completed_output_frames() != initial) return fail("minimized Present");

    ShowWindow(window, SW_RESTORE);
    SetWindowPos(window, nullptr, 0, 0, 780, 580, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    (void)host.pump_messages();
    display();
    display();
    if (host.completed_output_frames() != initial + 2u || host.output_width() == cfg.render_width) {
        return fail("restored and resized Presents");
    }
    return true;
}
#endif

} // namespace

int main(int argc, char** argv) {
    int failures = 0;

    // 1. Config sanitization, illegal-value clamping, 1x..6x EFB scale, AA, AF & 21:9 round-trip
    {
        vj::RuntimeConfig def_cfg{};
        if (def_cfg.internal_scale_factor != 2u ||
            def_cfg.msaa_mode != vj::AntiAliasingMode::Off ||
            !def_cfg.enable_fxaa ||
            def_cfg.anisotropic_filtering != 16u ||
            def_cfg.aspect_ratio != vj::AspectRatioMode::Widescreen_16_9) {
            std::fprintf(stderr, "[FAIL] RuntimeConfig default presets drifted\n");
            ++failures;
        }

        // Direct illegal-value clamp checks
        if (vj::RuntimeConfig::sanitize_internal_scale(0) != 1u ||
            vj::RuntimeConfig::sanitize_internal_scale(6) != 6u ||
            vj::RuntimeConfig::sanitize_internal_scale(99) != 6u ||
            vj::RuntimeConfig::sanitize_msaa_mode(-4) != vj::AntiAliasingMode::Off ||
            vj::RuntimeConfig::sanitize_msaa_mode(2) != vj::AntiAliasingMode::MSAA_2x ||
            vj::RuntimeConfig::sanitize_msaa_mode(3) != vj::AntiAliasingMode::MSAA_4x ||
            vj::RuntimeConfig::sanitize_msaa_mode(8) != vj::AntiAliasingMode::MSAA_8x ||
            vj::RuntimeConfig::sanitize_msaa_mode(16) != vj::AntiAliasingMode::FXAA ||
            vj::RuntimeConfig::sanitize_msaa_mode(99) != vj::AntiAliasingMode::Off ||
            vj::RuntimeConfig::sanitize_anisotropic_filtering(0) != 1u ||
            vj::RuntimeConfig::sanitize_anisotropic_filtering(3) != 4u ||
            vj::RuntimeConfig::sanitize_anisotropic_filtering(12) != 16u ||
            vj::RuntimeConfig::sanitize_anisotropic_filtering(64) != 16u ||
            vj::RuntimeConfig::sanitize_aspect_ratio(-1) != vj::AspectRatioMode::Widescreen_16_9 ||
            vj::RuntimeConfig::sanitize_aspect_ratio(2) != vj::AspectRatioMode::Ultrawide_21_9 ||
            vj::RuntimeConfig::sanitize_aspect_ratio(77) != vj::AspectRatioMode::Widescreen_16_9) {
            std::fprintf(stderr, "[FAIL] RuntimeConfig sanitizer clamping failed\n");
            ++failures;
        }

        // Corrupted JSON load test (out-of-range EFB scale, invalid MSAA/AF/aspect, NaN-safe float)
        std::filesystem::create_directories("build/gfx");
        const std::string bad_cfg_path = "build/gfx/test_vj_bad_settings.json";
        {
            std::ofstream ofs(bad_cfg_path, std::ios::binary | std::ios::trunc);
            ofs << "{\n"
                << "  \"backend\": 99,\n"
                << "  \"render_width\": 100,\n"
                << "  \"render_height\": 99999,\n"
                << "  \"internal_scale_factor\": 42,\n"
                << "  \"msaa_mode\": 7,\n"
                << "  \"anisotropic_filtering\": 13,\n"
                << "  \"aspect_ratio\": -5,\n"
                << "  \"brightness\": 9.5\n"
                << "}\n";
        }
        const vj::RuntimeConfig clamped = vj::RuntimeConfig::load_from_json(bad_cfg_path);
        if (clamped.backend != vj::GraphicsBackend::Vulkan13 ||
            clamped.render_width != vj::RuntimeConfig::kMinRenderWidth ||
            clamped.render_height != vj::RuntimeConfig::kMaxRenderHeight ||
            clamped.internal_scale_factor != 6u ||
            clamped.msaa_mode != vj::AntiAliasingMode::MSAA_8x ||
            clamped.anisotropic_filtering != 16u ||
            clamped.aspect_ratio != vj::AspectRatioMode::Widescreen_16_9 ||
            std::fabs(clamped.brightness - 2.0f) > 1e-5f) {
            std::fprintf(stderr, "[FAIL] Corrupted JSON config clamping failed\n");
            ++failures;
        }

        // In-memory NaN brightness sanitization
        vj::RuntimeConfig nan_cfg{};
        nan_cfg.brightness = std::numeric_limits<float>::quiet_NaN();
        nan_cfg.msaa_mode  = vj::AntiAliasingMode::FXAA;
        nan_cfg.enable_fxaa = false;
        nan_cfg.sanitize();
        if (!std::isfinite(nan_cfg.brightness) || std::fabs(nan_cfg.brightness - 1.0f) > 1e-5f || !nan_cfg.enable_fxaa) {
            std::fprintf(stderr, "[FAIL] RuntimeConfig::sanitize() NaN / FXAA consistency failed\n");
            ++failures;
        }

        // Template protection & 21:9 + 1x..6x EFB dimension matrix check
        vj::RuntimeConfig cfg{};
        cfg.internal_scale_factor = 1u;
        cfg.aspect_ratio          = vj::AspectRatioMode::Ultrawide_21_9;
        cfg.iso_path              = "";
        if (cfg.save_to_json("config/game_settings.template.json")) {
            std::fprintf(stderr, "[FAIL] save_to_json must refuse to overwrite game_settings.template.json\n");
            ++failures;
        }
        const std::string tmp_cfg = "build/gfx/test_vj_settings.json";
        if (!cfg.save_to_json(tmp_cfg)) {
            std::fprintf(stderr, "[FAIL] save_to_json failed for %s\n", tmp_cfg.c_str());
            ++failures;
        } else {
            const vj::RuntimeConfig loaded = vj::RuntimeConfig::load_from_json(tmp_cfg);
            if (loaded.internal_scale_factor != 1u || loaded.aspect_ratio != vj::AspectRatioMode::Ultrawide_21_9) {
                std::fprintf(stderr, "[FAIL] RuntimeConfig 21:9 round-trip mismatch\n");
                ++failures;
            }
            for (uint32_t scale = 1u; scale <= 6u; ++scale) {
                for (vj::AspectRatioMode ar : {vj::AspectRatioMode::Original_4_3,
                                               vj::AspectRatioMode::Widescreen_16_9,
                                               vj::AspectRatioMode::Ultrawide_21_9}) {
                    vj::RuntimeConfig sc = loaded;
                    sc.internal_scale_factor = scale;
                    sc.aspect_ratio = ar;
                    uint32_t efb_w = 0u, efb_h = 0u;
                    vj::compute_efb_dimensions(sc, 2880u, efb_w, efb_h);
                    const uint32_t expected_h = 480u * scale;
                    if (efb_h != expected_h || efb_w < 640u * scale) {
                        std::fprintf(stderr, "[FAIL] EFB scale %ux aspect %d invalid: %ux%u\n",
                                     scale, static_cast<int>(ar), efb_w, efb_h);
                        ++failures;
                    }
                }
            }
            std::printf("[PASS] RuntimeConfig clamping, 21:9 round-trip & 1x..6x EFB matrix (18 combos)\n");
        }
    }

    // 2. Symmetric 2D ortho (4:3, 16:9, 21:9) & shared edge clamping parity test
    {
        float proj[4][4]{};
        const ngc::OrthoBounds b43 = vj::compute_frame_symmetric_2d_ortho(vj::AspectRatioMode::Original_4_3, proj);
        const ngc::OrthoBounds b16 = vj::compute_frame_symmetric_2d_ortho(vj::AspectRatioMode::Widescreen_16_9, proj);
        const ngc::OrthoBounds b21 = vj::compute_frame_symmetric_2d_ortho(vj::AspectRatioMode::Ultrawide_21_9, proj);
        if (std::fabs(b43.left) > 0.01f || std::fabs(b43.right - 640.0f) > 0.01f ||
            !(b16.left < -100.0f && b16.right > 740.0f && std::fabs((b16.left + b16.right) - 640.0f) < 0.01f) ||
            !(b21.left < b16.left && b21.right > b16.right && std::fabs((b21.left + b21.right) - 640.0f) < 0.01f)) {
            std::fprintf(stderr, "[FAIL] Symmetric 2D ortho bounds invalid across 4:3/16:9/21:9\n");
            ++failures;
        }
        const vj::ClampedTextPlacement cl = vj::clamp_overlay_text_rect(600.0f, 460.0f, 120.0f, 40.0f, 0.0f, 0.0f, 640.0f, 480.0f);
        if (cl.x > 640.0f - 120.0f - 27.9f || cl.y > 480.0f - 40.0f - 3.9f) {
            std::fprintf(stderr, "[FAIL] clamp_overlay_text_rect failed: (%.1f, %.1f)\n", cl.x, cl.y);
            ++failures;
        }
        std::printf("[PASS] Symmetric 2D ortho (4:3/16:9/21:9) & edge text clamp (%.1f, %.1f)\n", cl.x, cl.y);
    }

    // 3. L10n CJK kinsoku wrapper + comic GDI rasterizer + dictionary store test
    {
        const std::string wrapped = vj::l10n::wrap_text_kinsoku("这是红侠乔伊的测试文本，标点不能出现在行首！", 16u);
        if (wrapped.find("\n，") != std::string::npos || wrapped.find("\n！") != std::string::npos) {
            std::fprintf(stderr, "[FAIL] CJK kinsoku rule violated in wrap_text_kinsoku\n");
            ++failures;
        }
        vj::l10n::ComicTextStyle style{};
        vj::l10n::RasterizedText bmp{};
        if (!vj::l10n::rasterize_utf8_text_rgba8("变身！红侠乔伊！", style, bmp) || bmp.width <= 16 || bmp.height <= 16) {
            std::fprintf(stderr, "[FAIL] Comic GDI UTF-8 rasterizer failed\n");
            ++failures;
        }
        const std::string tmp_dict = "build/gfx/test_dict.json";
        std::filesystem::create_directories("build/gfx");
        {
            std::ofstream ofs(tmp_dict, std::ios::binary);
            ofs << "{\n  \"0x0001\": \"变身！\",\n  \"HENSHIN\": \"变身！红侠乔伊！\"\n}\n";
        }
        vj::l10n::DictionaryStore store;
        if (!store.load_from_json(tmp_dict) || store.translate_by_id(0x0001u) != "变身！" ||
            store.translate_text("  henshin ") != "变身！红侠乔伊！") {
            std::fprintf(stderr, "[FAIL] DictionaryStore lookup failed\n");
            ++failures;
        }
        std::printf("[PASS] vj_l10n kinsoku + comic GDI rasterizer (%dx%d) + DictionaryStore\n", bmp.width, bmp.height);
    }

    const std::vector<uint8_t> xfb = vj::build_xfb_test_pattern_rgba8(640u, 480u, 1u);
    const vj::GXFrameData frame = build_smoke_frame();

    // 3b. GameCube XFB YUY2 (4:2:2 big-endian Y0 U Y1 V) -> RGBA8 conversion + arbitrary 640x448 test
    std::vector<uint8_t> xfb_yuy2(640u * 448u * 2u, 0u);
    {
        for (uint32_t y = 0u; y < 448u; ++y) {
            for (uint32_t x = 0u; x < 640u; x += 2u) {
                const size_t off = (static_cast<size_t>(y) * 640u + x) * 2u;
                // Left half: Hero Red-ish (Y=81, U=90, V=240); Right half: White (Y=235, U=128, V=128)
                const bool left = (x < 320u);
                xfb_yuy2[off + 0u] = left ? 81u  : 235u;
                xfb_yuy2[off + 1u] = left ? 90u  : 128u;
                xfb_yuy2[off + 2u] = left ? 81u  : 235u;
                xfb_yuy2[off + 3u] = left ? 240u : 128u;
            }
        }
        std::vector<uint8_t> conv;
        if (!vj::convert_gc_xfb_yuy2_to_rgba8(xfb_yuy2.data(), xfb_yuy2.size(), 640u, 448u, conv) ||
            conv.size() != 640u * 448u * 4u || conv[0] < 200u || conv[1] > 40u || conv[320u * 4u + 1u] < 240u) {
            std::fprintf(stderr, "[FAIL] convert_gc_xfb_yuy2_to_rgba8 color check failed\n");
            ++failures;
        } else {
            std::printf("[PASS] GameCube XFB YUY2->RGBA8 conversion (640x448, R=%u G=%u B=%u / White=%u)\n",
                        conv[0], conv[1], conv[2], conv[320u * 4u + 1u]);
        }
    }

    // 4. Direct3D 11 headless smoke matrix (4:3 / 16:9 / 21:9 x 1x / 2x EFB scaling + BMP/PNG export)
#ifdef _WIN32
    constexpr bool kSkipD3d11 = false;
#else
    constexpr bool kSkipD3d11 = true;
#endif
    failures += run_headless_smoke_matrix<vj::Win32D3D11Host>(
        "D3D11", vj::GraphicsBackend::Direct3D11, kSkipD3d11,
        xfb, xfb_yuy2, frame, "build/gfx/smoke_d3d11");

    // 5. Vulkan 1.3 headless smoke matrix (4:3 / 16:9 / 21:9 x 1x / 2x EFB scaling + BMP/PNG export)
    failures += run_headless_smoke_matrix<vj::Win32VulkanHost>(
        "Vulkan 1.3", vj::GraphicsBackend::Vulkan13, true,
        xfb, xfb_yuy2, frame, "build/gfx/smoke_vulkan");

#ifdef _WIN32
    if (argc == 2 && std::string_view(argv[1]) == "--windowed") {
        const bool d3d = verify_window_lifecycle<vj::Win32D3D11Host>(L"VJ_D3D11_WndClass", frame);
        const bool vulkan = verify_window_lifecycle<vj::Win32VulkanHost>(L"VJ_Vulkan_WndClass", frame);
        std::printf("[%s] Windowed EFB capture, minimize, resize and output submission (D3D11=%d Vulkan=%d)\n",
                    d3d && vulkan ? "PASS" : "FAIL", d3d, vulkan);
        failures += (!d3d || !vulkan) ? 1 : 0;
    }
#else
    (void)argc;
    (void)argv;
#endif
    return (failures == 0) ? 0 : 1;
}
