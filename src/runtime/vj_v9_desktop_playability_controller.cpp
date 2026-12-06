#include "vj_v9_desktop_playability_controller.hpp"

#include <algorithm>
#include <cstring>

namespace vj {

VjV9DesktopPlayabilityController::VjV9DesktopPlayabilityController(const VjV9ControllerConfig& cfg)
    : cfg_(cfg) {}

VjV9ControllerConfig VjV9DesktopPlayabilityController::parse_cli_flags(int argc, const char* const* argv) {
    VjV9ControllerConfig cfg{};
    for (int i = 1; i < argc; ++i) {
        if (argv[i] == nullptr) {
            continue;
        }
        const std::string arg(argv[i]);
        if (arg == "--desktop-playable") {
            cfg.mode = VjV9SessionMode::DesktopPlayableOptIn;
        } else if (arg == "--backend" && i + 1 < argc && argv[i + 1] != nullptr) {
            cfg.vulkan_backend = (std::string(argv[++i]) != "d3d11");
        } else if (arg == "--aspect" && i + 1 < argc && argv[i + 1] != nullptr) {
            cfg.aspect = std::string(argv[++i]);
        } else if (arg == "--lang" && i + 1 < argc && argv[i + 1] != nullptr) {
            cfg.locale = std::string(argv[++i]);
        }
    }
    return cfg;
}

bool VjV9DesktopPlayabilityController::bind_disc_header_fingerprint(const uint8_t* header64, size_t len) noexcept {
    if (header64 == nullptr || len < 64u) {
        region_ = VjV9RegionProfile::Unknown;
        return false;
    }
    const uint32_t magic =
        (static_cast<uint32_t>(header64[0x1Cu]) << 24u) |
        (static_cast<uint32_t>(header64[0x1Du]) << 16u) |
        (static_cast<uint32_t>(header64[0x1Eu]) << 8u) |
        static_cast<uint32_t>(header64[0x1Fu]);
    if (magic != 0xC2339F3Du || header64[4] != '0' || header64[5] != '8') {
        region_ = VjV9RegionProfile::Unknown;
        return false;
    }
    if (std::memcmp(header64, "GVFJ", 4u) == 0) {
        region_ = VjV9RegionProfile::NtscJ_GVFJ08;
        return true;
    }
    if (std::memcmp(header64, "GVFE", 4u) == 0) {
        region_ = VjV9RegionProfile::NtscU_GVFE08;
        return true;
    }
    if (std::memcmp(header64, "GVFP", 4u) == 0) {
        region_ = VjV9RegionProfile::Pal_GVFP08;
        return true;
    }
    region_ = VjV9RegionProfile::Unknown;
    return false;
}

VjV9FrameTickOutput VjV9DesktopPlayabilityController::step_desktop_frame(const VjV9FrameTickInput& input) {
    ++ticks_;
    VjV9FrameTickOutput out{};
    out.frame_index = input.frame_index;
    out.shadow_mode_active = is_shadow_mode();
    out.mem1_writes_permitted = !out.shadow_mode_active;
    out.active_region = region_;
    out.active_quick_slot = static_cast<uint8_t>(input.quick_slot_index % 10u);

    // PI audio drift compensation matching VjV7FramePacerSync (+/-0.5% clamp)
    const double err = static_cast<double>(cfg_.audio_target_fill_frames) - static_cast<double>(input.current_audio_fill_frames);
    pi_integral_ = std::clamp(pi_integral_ + err, -20000.0, 20000.0);
    const double adj = std::clamp(err * 0.000015 + pi_integral_ * 0.0000005, -0.005, 0.005);
    out.pacer_audio_rate_ratio = 1.0 + adj;

    if (input.quick_save_pressed) {
        quick_slots_occupied_[out.active_quick_slot] = true;
        out.quick_save_handled = true;
    }
    if (input.quick_load_pressed && !out.shadow_mode_active && quick_slots_occupied_[out.active_quick_slot]) {
        out.quick_load_handled = true;
    }

    out.status_line = out.shadow_mode_active
        ? "VjV9 Read-Only Shadow Mode (zero Guest MEM1 writes)"
        : "VjV9 Desktop Playable Mode active";
    return out;
}

bool VjV9DesktopPlayabilityController::has_saved_slot(uint8_t slot) const noexcept {
    return (slot < 10u) && quick_slots_occupied_[slot];
}

void VjV9DesktopPlayabilityController::reset() noexcept {
    ticks_ = 0ull;
    pi_integral_ = 0.0;
    quick_slots_occupied_.fill(false);
}

} // namespace vj
