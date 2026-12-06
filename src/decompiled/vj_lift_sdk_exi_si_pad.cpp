#include "decompiled/vj_lift_sdk_exi_si_pad.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace vj::decompiled {

namespace {

constexpr uint32_t kExiStateDma      = 0x01u;
constexpr uint32_t kExiStateImm      = 0x02u;
constexpr uint32_t kExiStateSelected = 0x04u;
constexpr uint32_t kExiStateAttached = 0x08u;
constexpr uint32_t kExiStateLocked   = 0x10u;

inline void finish_return(vj::runtime::PPCContext& ctx) noexcept {
    ctx.pc = ctx.lr & 0xFFFFFFFCu;
}

inline ExiSiPadExecContext* extract_exec(void* user_ctx) noexcept {
    if (!user_ctx) return nullptr;
    auto* exec = static_cast<ExiSiPadExecContext*>(user_ctx);
    if (!exec->state || !exec->ctx || !exec->mem) return nullptr;
    return exec;
}

// Dolphin SDK Padclamp.c octagonal stick clamping (clean-room mathematical port)
inline void clamp_octagonal_stick(int8_t& px, int8_t& py, int32_t max_axis, int32_t xy_diag, int32_t deadzone) noexcept {
    int32_t x = static_cast<int32_t>(px);
    int32_t y = static_cast<int32_t>(py);
    int32_t sign_x = 1;
    int32_t sign_y = 1;
    if (x < 0) { x = -x; sign_x = -1; }
    if (y < 0) { y = -y; sign_y = -1; }

    if (x <= deadzone) x = 0;
    else x -= deadzone;
    if (y <= deadzone) y = 0;
    else y -= deadzone;

    const int32_t eff_max = max_axis - deadzone;
    const int32_t eff_xy  = xy_diag - deadzone;

    if (x == 0 && y == 0) {
        px = 0;
        py = 0;
        return;
    }

    if (y <= x) {
        const int32_t d = eff_xy * x + (eff_max - eff_xy) * y;
        if (eff_xy * eff_max < d) {
            x = (eff_xy * eff_max * x) / d;
            y = (eff_xy * eff_max * y) / d;
        }
    } else {
        const int32_t d = eff_xy * y + (eff_max - eff_xy) * x;
        if (eff_xy * eff_max < d) {
            x = (eff_xy * eff_max * x) / d;
            y = (eff_xy * eff_max * y) / d;
        }
    }

    px = static_cast<int8_t>(std::clamp(sign_x * x, -127, 127));
    py = static_cast<int8_t>(std::clamp(sign_y * y, -127, 127));
}

inline uint8_t clamp_trigger(uint8_t val, uint8_t min_t, uint8_t max_t) noexcept {
    if (val <= min_t) return 0u;
    if (val >= max_t) return static_cast<uint8_t>(max_t - min_t);
    return static_cast<uint8_t>(val - min_t);
}

struct VerifiedEntrySpec {
    uint32_t         va;
    const char*      symbol;
    const char*      label;
    LiftedDispatchFn handler;
};

// --- EXIBios.o handlers ---
int32_t h_set_exi_irq_mask(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan < ExiSiPadState::kExiChannels) {
        e->state->exi[chan].irq_mask = e->ctx->r[4];
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_imm(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan >= ExiSiPadState::kExiChannels || !e->state->exi[chan].selected) {
        e->ctx->r[3] = 0u;
        finish_return(*e->ctx);
        return -1;
    }
    ++e->state->exi[chan].imm_transfers;
    e->state->exi[chan].state_flags |= kExiStateImm;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_imm_ex(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan >= ExiSiPadState::kExiChannels || !e->state->exi[chan].selected) {
        e->ctx->r[3] = 0u;
        finish_return(*e->ctx);
        return -1;
    }
    ++e->state->exi[chan].imm_transfers;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_dma(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan >= ExiSiPadState::kExiChannels || !e->state->exi[chan].selected) {
        e->ctx->r[3] = 0u;
        finish_return(*e->ctx);
        return -1;
    }
    ++e->state->exi[chan].dma_transfers;
    e->state->exi[chan].state_flags |= kExiStateDma;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_sync(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan < ExiSiPadState::kExiChannels) {
        e->state->exi[chan].state_flags &= ~(kExiStateDma | kExiStateImm);
        e->ctx->r[3] = 1u;
    } else {
        e->ctx->r[3] = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_clear_irqs(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan < ExiSiPadState::kExiChannels) {
        e->state->exi[chan].irq_mask = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_set_cb(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    uint32_t prev = 0u;
    if (chan < ExiSiPadState::kExiChannels) {
        prev = e->state->exi[chan].exi_callback_va;
        e->state->exi[chan].exi_callback_va = e->ctx->r[4];
    }
    e->ctx->r[3] = prev;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_probe_common(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    e->ctx->r[3] = (chan < ExiSiPadState::kExiChannels && e->state->exi[chan].attached) ? 1u : 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_attach(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan < ExiSiPadState::kExiChannels) {
        e->state->exi[chan].attached = true;
        e->state->exi[chan].ext_callback_va = e->ctx->r[4];
        e->state->exi[chan].state_flags |= kExiStateAttached;
        e->ctx->r[3] = 1u;
    } else {
        e->ctx->r[3] = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_detach(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan < ExiSiPadState::kExiChannels) {
        e->state->exi[chan].attached = false;
        e->state->exi[chan].state_flags &= ~kExiStateAttached;
        e->ctx->r[3] = 1u;
    } else {
        e->ctx->r[3] = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_select(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan < ExiSiPadState::kExiChannels && !e->state->exi[chan].selected) {
        e->state->exi[chan].selected      = true;
        e->state->exi[chan].selected_dev  = e->ctx->r[4];
        e->state->exi[chan].selected_freq = e->ctx->r[5];
        e->state->exi[chan].state_flags  |= kExiStateSelected;
        e->ctx->r[3] = 1u;
    } else {
        e->ctx->r[3] = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_deselect(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan < ExiSiPadState::kExiChannels && e->state->exi[chan].selected) {
        e->state->exi[chan].selected = false;
        e->state->exi[chan].state_flags &= ~kExiStateSelected;
        e->ctx->r[3] = 1u;
    } else {
        e->ctx->r[3] = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_irq_noop(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->exi_initialized = true;
    for (auto& ch : e->state->exi) {
        ch.state_flags = 0u;
        ch.selected    = false;
        ch.locked      = false;
    }
    e->state->exi[0].attached = true;
    e->state->exi[0].state_flags |= kExiStateAttached;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_lock(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan < ExiSiPadState::kExiChannels && !e->state->exi[chan].locked) {
        e->state->exi[chan].locked = true;
        e->state->exi[chan].state_flags |= kExiStateLocked;
        e->ctx->r[3] = 1u;
    } else {
        e->ctx->r[3] = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_unlock(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan < ExiSiPadState::kExiChannels && e->state->exi[chan].locked) {
        e->state->exi[chan].locked = false;
        e->state->exi[chan].state_flags &= ~kExiStateLocked;
        e->ctx->r[3] = 1u;
    } else {
        e->ctx->r[3] = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_get_state(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    e->ctx->r[3] = (chan < ExiSiPadState::kExiChannels) ? e->state->exi[chan].state_flags : 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_exi_get_id(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_exi_get_id(*e->state, *e->ctx, *e->mem) : -1;
}

// --- EXIUart.o handlers ---
int32_t h_probe_barnacle(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = 0u; // Retail console: no Barnacle debug UART
    finish_return(*e->ctx);
    return 0;
}

int32_t h_enable_barnacle(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_init_uart(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->uart_initialized = true;
    e->ctx->r[3] = 0u; // UART_NO_ERROR
    finish_return(*e->ctx);
    return 0;
}

int32_t h_write_uart_n(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t buf_va = e->ctx->r[3];
    const uint32_t len    = e->ctx->r[4];
    if (buf_va != 0u && len > 0u && e->mem->is_valid_range(buf_va, len)) {
        for (uint32_t i = 0u; i < len; ++i) {
            e->state->uart_log.push_back(static_cast<char>(e->mem->read_u8(buf_va + i)));
        }
    }
    e->ctx->r[3] = 0u;
    finish_return(*e->ctx);
    return 0;
}

// --- SIBios.o / SISamplingRate.o handlers ---
int32_t h_si_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->si_initialized = true;
    e->state->si_polling_mask = 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_transfer(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->si_transfer_count;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_get_status(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = 0u; // Ready, no error
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_set_command(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    if (chan < ExiSiPadState::kSiChannels) {
        e->state->si_cmd[chan] = e->ctx->r[4];
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_set_xy(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->si_xy_lines = e->ctx->r[3];
    e->state->si_xy_times = e->ctx->r[4];
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_enable_polling(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->si_polling_mask |= e->ctx->r[3];
    e->ctx->r[3] = e->state->si_polling_mask;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_disable_polling(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->si_polling_mask &= ~e->ctx->r[3];
    e->ctx->r[3] = e->state->si_polling_mask;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_reg_polling_handler(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->si_polling_handler_va = e->ctx->r[3];
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_unreg_polling_handler(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->si_polling_handler_va = 0u;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_get_response(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    const uint32_t dst  = e->ctx->r[4];
    if (chan < ExiSiPadState::kSiChannels && dst != 0u && e->mem->is_valid_range(dst, 8u)) {
        e->mem->write_u32(dst + 0u, e->state->si_resp_hi[chan]);
        e->mem->write_u32(dst + 4u, e->state->si_resp_lo[chan]);
        e->ctx->r[3] = 1u;
    } else {
        e->ctx->r[3] = 0u;
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_get_type(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t chan = e->ctx->r[3];
    e->ctx->r[3] = (chan < ExiSiPadState::kSiChannels) ? e->state->si_type[chan] : 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_set_sampling_rate(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->si_sampling_rate = e->ctx->r[3];
    finish_return(*e->ctx);
    return 0;
}

int32_t h_si_noop(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

// --- Pad.o / Padclamp.o handlers ---
int32_t h_pad_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->pad_initialized = true;
    e->state->pads[0].connected = true;
    e->state->pads[0].err       = 0; // PAD_ERR_NONE
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_pad_reset(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->pad_reset_mask = e->ctx->r[3];
    e->ctx->r[3] = 1u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_pad_read(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_pad_read(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_pad_control_motor(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_pad_control_motor(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_pad_set_sampling_cb(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t prev = e->state->pad_sampling_cb_va;
    e->state->pad_sampling_cb_va = e->ctx->r[3];
    e->ctx->r[3] = prev;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_pad_disable_recal(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const bool prev = e->state->pad_recal_disabled;
    e->state->pad_recal_disabled = (e->ctx->r[3] != 0u);
    e->ctx->r[3] = prev ? 1u : 0u;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_clamp_stick(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t px_va = e->ctx->r[3];
    const uint32_t py_va = e->ctx->r[4];
    const int32_t  max_a = static_cast<int32_t>(e->ctx->r[5]);
    const int32_t  xy_d  = static_cast<int32_t>(e->ctx->r[6]);
    const int32_t  dz    = static_cast<int32_t>(e->ctx->r[7]);
    if (px_va != 0u && py_va != 0u && e->mem->is_valid_range(px_va, 1u) && e->mem->is_valid_range(py_va, 1u)) {
        int8_t sx = e->mem->read_s8(px_va);
        int8_t sy = e->mem->read_s8(py_va);
        clamp_octagonal_stick(sx, sy, max_a, xy_d, dz);
        e->mem->write_u8(px_va, static_cast<uint8_t>(sx));
        e->mem->write_u8(py_va, static_cast<uint8_t>(sy));
    }
    finish_return(*e->ctx);
    return 0;
}

int32_t h_pad_clamp(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_pad_clamp(*e->state, *e->ctx, *e->mem) : -1;
}

constexpr std::array<VerifiedEntrySpec, sdk_exi_si_pad_anchors::kTotalVerifiedSymbols> kVerifiedEntries = {{
    // EXIBios.o
    { sdk_exi_si_pad_anchors::kSetExiInterruptMask,        "SetExiInterruptMask",        "EXIBios::SetExiInterruptMask",        &h_set_exi_irq_mask },
    { sdk_exi_si_pad_anchors::kEXIImm,                     "EXIImm",                     "EXIBios::EXIImm",                     &h_exi_imm },
    { sdk_exi_si_pad_anchors::kEXIImmEx,                   "EXIImmEx",                   "EXIBios::EXIImmEx",                   &h_exi_imm_ex },
    { sdk_exi_si_pad_anchors::kEXIDma,                     "EXIDma",                     "EXIBios::EXIDma",                     &h_exi_dma },
    { sdk_exi_si_pad_anchors::kEXISync,                    "EXISync",                    "EXIBios::EXISync",                    &h_exi_sync },
    { sdk_exi_si_pad_anchors::kEXIClearInterrupts,         "EXIClearInterrupts",         "EXIBios::EXIClearInterrupts",         &h_exi_clear_irqs },
    { sdk_exi_si_pad_anchors::kEXISetExiCallback,          "EXISetExiCallback",          "EXIBios::EXISetExiCallback",          &h_exi_set_cb },
    { sdk_exi_si_pad_anchors::kPrivateEXIProbe,            "__EXIProbe",                 "EXIBios::__EXIProbe",                 &h_exi_probe_common },
    { sdk_exi_si_pad_anchors::kEXIProbe,                   "EXIProbe",                   "EXIBios::EXIProbe",                   &h_exi_probe_common },
    { sdk_exi_si_pad_anchors::kEXIProbeEx,                 "EXIProbeEx",                 "EXIBios::EXIProbeEx",                 &h_exi_probe_common },
    { sdk_exi_si_pad_anchors::kEXIAttach,                  "EXIAttach",                  "EXIBios::EXIAttach",                  &h_exi_attach },
    { sdk_exi_si_pad_anchors::kEXIDetach,                  "EXIDetach",                  "EXIBios::EXIDetach",                  &h_exi_detach },
    { sdk_exi_si_pad_anchors::kEXISelect,                  "EXISelect",                  "EXIBios::EXISelect",                  &h_exi_select },
    { sdk_exi_si_pad_anchors::kEXIDeselect,                "EXIDeselect",                "EXIBios::EXIDeselect",                &h_exi_deselect },
    { sdk_exi_si_pad_anchors::kEXIIntrruptHandler,         "EXIIntrruptHandler",         "EXIBios::EXIIntrruptHandler",         &h_exi_irq_noop },
    { sdk_exi_si_pad_anchors::kTCIntrruptHandler,          "TCIntrruptHandler",          "EXIBios::TCIntrruptHandler",          &h_exi_irq_noop },
    { sdk_exi_si_pad_anchors::kEXTIntrruptHandler,         "EXTIntrruptHandler",         "EXIBios::EXTIntrruptHandler",         &h_exi_irq_noop },
    { sdk_exi_si_pad_anchors::kEXIInit,                    "EXIInit",                    "EXIBios::EXIInit",                    &h_exi_init },
    { sdk_exi_si_pad_anchors::kEXILock,                    "EXILock",                    "EXIBios::EXILock",                    &h_exi_lock },
    { sdk_exi_si_pad_anchors::kEXIUnlock,                  "EXIUnlock",                  "EXIBios::EXIUnlock",                  &h_exi_unlock },
    { sdk_exi_si_pad_anchors::kEXIGetState,                "EXIGetState",                "EXIBios::EXIGetState",                &h_exi_get_state },
    { sdk_exi_si_pad_anchors::kUnlockedHandler,            "UnlockedHandler",            "EXIBios::UnlockedHandler",            &h_exi_irq_noop },
    { sdk_exi_si_pad_anchors::kEXIGetID,                   "EXIGetID",                   "EXIBios::EXIGetID",                   &h_exi_get_id },
    // EXIUart.o
    { sdk_exi_si_pad_anchors::kProbeBarnacle,              "ProbeBarnacle",              "EXIUart::ProbeBarnacle",              &h_probe_barnacle },
    { sdk_exi_si_pad_anchors::kOSEnableBarnacle,           "__OSEnableBarnacle",         "EXIUart::__OSEnableBarnacle",         &h_enable_barnacle },
    { sdk_exi_si_pad_anchors::kInitializeUART,             "InitializeUART",             "EXIUart::InitializeUART",             &h_init_uart },
    { sdk_exi_si_pad_anchors::kWriteUARTN,                 "WriteUARTN",                 "EXIUart::WriteUARTN",                 &h_write_uart_n },
    // SIBios.o
    { sdk_exi_si_pad_anchors::kCompleteTransfer,           "CompleteTransfer",           "SIBios::CompleteTransfer",            &h_si_noop },
    { sdk_exi_si_pad_anchors::kSIInterruptHandler,         "SIInterruptHandler",         "SIBios::SIInterruptHandler",          &h_si_noop },
    { sdk_exi_si_pad_anchors::kSIEnablePollingInterrupt,   "SIEnablePollingInterrupt",   "SIBios::SIEnablePollingInterrupt",    &h_si_noop },
    { sdk_exi_si_pad_anchors::kSIRegisterPollingHandler,   "SIRegisterPollingHandler",   "SIBios::SIRegisterPollingHandler",    &h_si_reg_polling_handler },
    { sdk_exi_si_pad_anchors::kSIUnregisterPollingHandler, "SIUnregisterPollingHandler", "SIBios::SIUnregisterPollingHandler",  &h_si_unreg_polling_handler },
    { sdk_exi_si_pad_anchors::kSIInit,                     "SIInit",                     "SIBios::SIInit",                      &h_si_init },
    { sdk_exi_si_pad_anchors::kPrivateSITransfer,          "__SITransfer",               "SIBios::__SITransfer",                &h_si_transfer },
    { sdk_exi_si_pad_anchors::kSIGetStatus,                "SIGetStatus",                "SIBios::SIGetStatus",                 &h_si_get_status },
    { sdk_exi_si_pad_anchors::kSISetCommand,               "SISetCommand",               "SIBios::SISetCommand",                &h_si_set_command },
    { sdk_exi_si_pad_anchors::kSITransferCommands,         "SITransferCommands",         "SIBios::SITransferCommands",          &h_si_transfer },
    { sdk_exi_si_pad_anchors::kSISetXY,                    "SISetXY",                    "SIBios::SISetXY",                     &h_si_set_xy },
    { sdk_exi_si_pad_anchors::kSIEnablePolling,            "SIEnablePolling",            "SIBios::SIEnablePolling",             &h_si_enable_polling },
    { sdk_exi_si_pad_anchors::kSIDisablePolling,           "SIDisablePolling",           "SIBios::SIDisablePolling",            &h_si_disable_polling },
    { sdk_exi_si_pad_anchors::kSIGetResponseRaw,           "SIGetResponseRaw",           "SIBios::SIGetResponseRaw",            &h_si_noop },
    { sdk_exi_si_pad_anchors::kSIGetResponse,              "SIGetResponse",              "SIBios::SIGetResponse",               &h_si_get_response },
    { sdk_exi_si_pad_anchors::kSIAlarmHandler,             "AlarmHandler",               "SIBios::AlarmHandler",                &h_si_noop },
    { sdk_exi_si_pad_anchors::kGetTypeCallback,            "GetTypeCallback",            "SIBios::GetTypeCallback",             &h_si_noop },
    { sdk_exi_si_pad_anchors::kSIGetType,                  "SIGetType",                  "SIBios::SIGetType",                   &h_si_get_type },
    { sdk_exi_si_pad_anchors::kSIGetTypeAsync,             "SIGetTypeAsync",             "SIBios::SIGetTypeAsync",              &h_si_get_type },
    // SISamplingRate.o
    { sdk_exi_si_pad_anchors::kSISetSamplingRate,          "SISetSamplingRate",          "SISamplingRate::SISetSamplingRate",   &h_si_set_sampling_rate },
    { sdk_exi_si_pad_anchors::kSIRefreshSamplingRate,      "SIRefreshSamplingRate",      "SISamplingRate::SIRefreshSamplingRate",&h_si_noop },
    // Pad.o
    { sdk_exi_si_pad_anchors::kUpdateOrigin,               "UpdateOrigin",               "Pad::UpdateOrigin",                   &h_si_noop },
    { sdk_exi_si_pad_anchors::kPADOriginCallback,          "PADOriginCallback",          "Pad::PADOriginCallback",              &h_si_noop },
    { sdk_exi_si_pad_anchors::kPADOriginUpdateCallback,    "PADOriginUpdateCallback",    "Pad::PADOriginUpdateCallback",        &h_si_noop },
    { sdk_exi_si_pad_anchors::kPADProbeCallback,           "PADProbeCallback",           "Pad::PADProbeCallback",               &h_si_noop },
    { sdk_exi_si_pad_anchors::kPADTypeAndStatusCallback,   "PADTypeAndStatusCallback",   "Pad::PADTypeAndStatusCallback",       &h_si_noop },
    { sdk_exi_si_pad_anchors::kPADReceiveCheckCallback,    "PADReceiveCheckCallback",    "Pad::PADReceiveCheckCallback",        &h_si_noop },
    { sdk_exi_si_pad_anchors::kPADReset,                   "PADReset",                   "Pad::PADReset",                       &h_pad_reset },
    { sdk_exi_si_pad_anchors::kPADRecalibrate,             "PADRecalibrate",             "Pad::PADRecalibrate",                 &h_pad_reset },
    { sdk_exi_si_pad_anchors::kPADInit,                    "PADInit",                    "Pad::PADInit",                        &h_pad_init },
    { sdk_exi_si_pad_anchors::kPADRead,                    "PADRead",                    "Pad::PADRead",                        &h_pad_read },
    { sdk_exi_si_pad_anchors::kPADControlMotor,            "PADControlMotor",            "Pad::PADControlMotor",                &h_pad_control_motor },
    { sdk_exi_si_pad_anchors::kSPEC2MakeStatus,            "SPEC2_MakeStatus",           "Pad::SPEC2_MakeStatus",               &h_si_noop },
    { sdk_exi_si_pad_anchors::kPADOnReset,                 "OnReset",                    "Pad::OnReset",                        &h_si_noop },
    { sdk_exi_si_pad_anchors::kSamplingHandler,            "SamplingHandler",            "Pad::SamplingHandler",                &h_si_noop },
    { sdk_exi_si_pad_anchors::kPADSetSamplingCallback,     "PADSetSamplingCallback",     "Pad::PADSetSamplingCallback",         &h_pad_set_sampling_cb },
    { sdk_exi_si_pad_anchors::kPADDisableRecalibration,    "__PADDisableRecalibration",  "Pad::__PADDisableRecalibration",      &h_pad_disable_recal },
    // Padclamp.o
    { sdk_exi_si_pad_anchors::kClampStick,                 "ClampStick",                 "Padclamp::ClampStick",                &h_clamp_stick },
    { sdk_exi_si_pad_anchors::kPADClamp,                   "PADClamp",                   "Padclamp::PADClamp",                  &h_pad_clamp }
}};

} // namespace

void ExiSiPadState::reset() noexcept {
    *this = ExiSiPadState{};
}

int32_t lift_exi_get_id(ExiSiPadState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t chan  = ctx.r[3];
    const uint32_t id_va = ctx.r[5];
    if (chan >= ExiSiPadState::kExiChannels || !st.exi[chan].attached || id_va == 0u || !mem.is_valid_range(id_va, 4u)) {
        ctx.r[3] = 0u;
        finish_return(ctx);
        return -1;
    }
    mem.write_u32(id_va, st.exi[chan].device_id);
    ctx.r[3] = 1u;
    finish_return(ctx);
    return 0;
}

int32_t lift_pad_read(ExiSiPadState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t status_va = ctx.r[3];
    if (status_va == 0u || !mem.is_valid_range(status_va, ExiSiPadState::kPadStatusBytes * 4u)) {
        ctx.r[3] = 0u;
        finish_return(ctx);
        return -1;
    }
    ++st.pad_read_calls;
    uint32_t motor_mask = 0u;
    for (size_t i = 0u; i < ExiSiPadState::kSiChannels; ++i) {
        const uint32_t base = status_va + static_cast<uint32_t>(i) * ExiSiPadState::kPadStatusBytes;
        const auto& p = st.pads[i];
        mem.write_u16(base + 0u, p.connected ? p.button : uint16_t{0});
        mem.write_u8(base + 2u, static_cast<uint8_t>(p.connected ? p.stick_x : 0));
        mem.write_u8(base + 3u, static_cast<uint8_t>(p.connected ? p.stick_y : 0));
        mem.write_u8(base + 4u, static_cast<uint8_t>(p.connected ? p.substick_x : 0));
        mem.write_u8(base + 5u, static_cast<uint8_t>(p.connected ? p.substick_y : 0));
        mem.write_u8(base + 6u, p.connected ? p.trigger_l : uint8_t{0});
        mem.write_u8(base + 7u, p.connected ? p.trigger_r : uint8_t{0});
        mem.write_u8(base + 8u, p.connected ? p.analog_a : uint8_t{0});
        mem.write_u8(base + 9u, p.connected ? p.analog_b : uint8_t{0});
        mem.write_u8(base + 10u, static_cast<uint8_t>(p.connected ? 0 : -1));
        mem.write_u8(base + 11u, 0u);
        if (p.connected) {
            motor_mask |= (0x80000000u >> static_cast<uint32_t>(i));
        }
    }
    ctx.r[3] = motor_mask;
    finish_return(ctx);
    return 0;
}

int32_t lift_pad_clamp(ExiSiPadState&, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t status_va = ctx.r[3];
    if (status_va == 0u || !mem.is_valid_range(status_va, ExiSiPadState::kPadStatusBytes * 4u)) {
        finish_return(ctx);
        return -1;
    }
    for (size_t i = 0u; i < ExiSiPadState::kSiChannels; ++i) {
        const uint32_t base = status_va + static_cast<uint32_t>(i) * ExiSiPadState::kPadStatusBytes;
        if (mem.read_s8(base + 10u) != 0) continue;

        int8_t sx  = mem.read_s8(base + 2u);
        int8_t sy  = mem.read_s8(base + 3u);
        int8_t csx = mem.read_s8(base + 4u);
        int8_t csy = mem.read_s8(base + 5u);
        clamp_octagonal_stick(sx, sy, 72, 56, 15);
        clamp_octagonal_stick(csx, csy, 59, 44, 15);
        mem.write_u8(base + 2u, static_cast<uint8_t>(sx));
        mem.write_u8(base + 3u, static_cast<uint8_t>(sy));
        mem.write_u8(base + 4u, static_cast<uint8_t>(csx));
        mem.write_u8(base + 5u, static_cast<uint8_t>(csy));

        const uint8_t tl = clamp_trigger(mem.read_u8(base + 6u), 30u, 180u);
        const uint8_t tr = clamp_trigger(mem.read_u8(base + 7u), 30u, 180u);
        mem.write_u8(base + 6u, tl);
        mem.write_u8(base + 7u, tr);
    }
    finish_return(ctx);
    return 0;
}

int32_t lift_pad_control_motor(ExiSiPadState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory&) {
    const uint32_t chan = ctx.r[3];
    const uint32_t cmd  = ctx.r[4];
    if (chan < ExiSiPadState::kSiChannels) {
        st.pads[chan].motor_cmd = cmd;
    }
    finish_return(ctx);
    return 0;
}

size_t register_exi_si_pad_known_entries(DecompDispatchRegistry& reg) {
    size_t count = 0u;
    for (const auto& spec : kVerifiedEntries) {
        if (reg.register_known_entry_point(spec.va, spec.symbol)) {
            ++count;
        }
    }
    return count;
}

size_t register_exi_si_pad_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    size_t count = 0u;
    for (const auto& spec : kVerifiedEntries) {
        if (reg.register_handler(spec.va, spec.label, spec.handler, allow_override) ==
            DispatchRegisterStatus::Ok) {
            ++count;
        }
    }
    return count;
}

} // namespace vj::decompiled
