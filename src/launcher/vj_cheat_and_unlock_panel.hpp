#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::launcher {

// Strictly static cheat/trainer panel model (DEC-004 compliant: zero timers/animations, zero hardcoded game addresses)

inline constexpr uint32_t kGcMem1BaseVaddr      = (uint32_t{ 1u } << 31u);
inline constexpr uint32_t kGcMem1MinSafeOffset  = 0x00003100u; // Above low OS vector / boot region
inline constexpr uint32_t kGcMem1MaxSizeBytes   = 0x01800000u; // 24 MiB MEM1 ceiling

enum class GeckoWriteWidth : uint8_t {
    Write8  = 1u, // Opcode 0x00
    Write16 = 2u, // Opcode 0x02
    Write32 = 4u  // Opcode 0x04
};

struct GeckoCodeLine {
    GeckoWriteWidth width         = GeckoWriteWidth::Write32;
    uint32_t        mem1_offset   = 0u; // Validated in [0x00003100, 0x01800000)
    uint32_t        value         = 0u;

    [[nodiscard]] uint32_t effective_vaddr() const noexcept { return kGcMem1BaseVaddr | mem1_offset; }
};

struct GeckoValidationResult {
    bool                       ok = false;
    std::string                error{};
    std::vector<GeckoCodeLine> lines{};
};

struct GeckoCheatEntry {
    std::string                id{};
    std::string                name{};
    bool                       enabled = false;
    std::vector<GeckoCodeLine> lines{};
};

struct TrainerToggleState {
    bool infinite_vfx          = false;
    bool god_mode              = false;
    bool unlock_sweet_mode     = false;
    bool unlock_v_rated        = false;
    bool unlock_ultra_v_rated  = false;
    bool unlock_all_characters = false;
    bool enable_gecko_engine   = false; // Master safety gate for user-supplied Gecko RAM writes
};

class VjCheatAndUnlockModel {
public:
    VjCheatAndUnlockModel() = default;

    void reset();

    // Parses and strictly validates one or more Gecko/AR hex lines ("04XXXXXX YYYYYYYY").
    // Enforces safe MEM1 range [kGcMem1MinSafeOffset, kGcMem1MaxSizeBytes), alignment, and write-only opcodes.
    [[nodiscard]] static GeckoValidationResult validate_gecko_code_block(std::string_view code_text);

    bool add_user_cheat(std::string id, std::string name, std::string_view code_text, bool enabled, std::string& err_msg);
    bool set_cheat_enabled(std::string_view id, bool enabled) noexcept;
    bool remove_cheat(std::string_view id);

    void set_toggles(const TrainerToggleState& state) noexcept { toggles_ = state; }
    [[nodiscard]] const TrainerToggleState& toggles() const noexcept { return toggles_; }
    [[nodiscard]] const std::vector<GeckoCheatEntry>& cheats() const noexcept { return cheats_; }

    // Returns all validated MEM1 write operations currently active (empty if master gecko gate is off)
    [[nodiscard]] std::vector<GeckoCodeLine> collect_active_writes() const;

    // Deterministic config persistence for RuntimeConfig synchronization
    [[nodiscard]] std::string serialize_config_text() const;
    bool deserialize_config_text(std::string_view text, std::string& err_msg);

private:
    static bool parse_hex_u32(std::string_view token, uint32_t& out) noexcept;

    TrainerToggleState           toggles_{};
    std::vector<GeckoCheatEntry> cheats_{};
};

} // namespace vj::launcher
