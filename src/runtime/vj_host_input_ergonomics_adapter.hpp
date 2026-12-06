#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified Input Ergonomics, Macro Toggle &
// Profile Switcher Adapter (4-Port Fusion + MEM1 Port0PadView Writeback)
// Fuses VjInputMapper, VjSiPadController, VjInputMacroComboBinder, and
// vj::launcher::ControllerRemapModel (DEC-004 strictly static).
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include "launcher/vj_controller_remap_model.hpp"
#include "runtime/vj_input_macro_combo_binder.hpp"
#include "runtime/vj_input_mapper.hpp"
#include "runtime/vj_si_pad_controller.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace vj::runtime {

struct InputErgoPortInput {
    bool               connected               = false;
    XInputSample       xinput{};
    KeyboardSample     keyboard{};
    bool               macro_zoom_slow_pressed = false;
    bool               has_virtual_override    = false;
    VirtualPadOverride virtual_override{};
};

struct InputErgoFrameInput {
    std::array<InputErgoPortInput, kSiPadCtrlPortCount> ports{};
    std::span<uint8_t>                                  mem1_buffer{};
    size_t                                              port0_mem1_offset = 0u;
    bool                                                write_port0_mem1  = true;
};

struct InputErgoPortOutput {
    bool                connected = false;
    GcPadStatus         mapped_pad{};
    MacroBindPadState   macro_pad{};
    SiPadCtrlStatus     clamped_status{};
    SiPadCtrlEdgeState  edges{};
    MacroBindLatchState latches{};
};

struct InputErgoFrameOutput {
    uint64_t                                             frame_index       = 0ull;
    uint8_t                                              connected_ports   = 0u;
    bool                                                 port0_mem1_written = false;
    std::array<InputErgoPortOutput, kSiPadCtrlPortCount> ports{};
};

class VjHostInputErgonomicsAdapter {
public:
    VjHostInputErgonomicsAdapter();

    void reset();

    // Hot-applies a launcher ControllerRemapModel (rejects models with bind conflicts).
    bool hot_apply_remap_model(const vj::launcher::ControllerRemapModel& model);

    // Per-port and broadcast macro profile management (Hold/Toggle Slow/Mach/Zoom + 1-key macro).
    bool set_port_macro_profile(uint8_t port, const MacroBindProfile& profile, bool select_now = true);
    bool select_port_macro_profile(uint8_t port, const std::string& profile_name);
    void set_all_ports_macro_profile(const MacroBindProfile& profile, bool select_now = true);
    void reset_all_latches() noexcept;

    // Fuses 4-port XInput/Keyboard -> Macro/Toggle/Curve -> SI Octagonal PADClamp -> MEM1 writeback.
    InputErgoFrameOutput step_frame(const InputErgoFrameInput& input);

    // Subsystem accessors
    [[nodiscard]] VjInputMapper& input_mapper() noexcept { return mapper_; }
    [[nodiscard]] const VjInputMapper& input_mapper() const noexcept { return mapper_; }

    [[nodiscard]] VjSiPadController& si_pad() noexcept { return si_pad_; }
    [[nodiscard]] const VjSiPadController& si_pad() const noexcept { return si_pad_; }

    [[nodiscard]] VjInputMacroComboBinder& macro_binder(uint8_t port) noexcept {
        return macro_binders_[port & 3u];
    }
    [[nodiscard]] const VjInputMacroComboBinder& macro_binder(uint8_t port) const noexcept {
        return macro_binders_[port & 3u];
    }

    [[nodiscard]] const vj::launcher::ControllerRemapModel& active_remap_model() const noexcept {
        return remap_model_;
    }
    [[nodiscard]] uint64_t frames_processed() const noexcept { return frame_index_; }
    [[nodiscard]] uint64_t hot_applies_count() const noexcept { return hot_applies_; }

private:
    static uint8_t normalized_axis_to_raw_u8(float axis_norm) noexcept;
    static ControlSchemePreset preset_from_launcher(vj::launcher::InputPresetKind kind) noexcept;

    VjInputMapper                                            mapper_{};
    VjSiPadController                                        si_pad_{};
    std::array<VjInputMacroComboBinder, kSiPadCtrlPortCount> macro_binders_{};
    vj::launcher::ControllerRemapModel                       remap_model_{};

    uint64_t frame_index_ = 0ull;
    uint64_t hot_applies_ = 0ull;
};

} // namespace vj::runtime
