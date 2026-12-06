#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj {

// Zero-Motion Desktop Input Profile Manager (DEC-004: strictly zero animations, zero timers).

enum class VjV6InputPresetKind : uint8_t {
    GameCubeClassicGamepad = 0u,
    ModernActionGamepad = 1u,
    KeyboardActionWASD = 2u,
    KeyboardArrowClassic = 3u
};

enum class VjV6GameAction : uint8_t {
    Punch = 0u,
    Kick = 1u,
    Jump = 2u,
    DodgeUp = 3u,
    DodgeDown = 4u,
    MoveLeft = 5u,
    MoveRight = 6u,
    SlowL = 7u,
    MachR = 8u,
    ZoomZ = 9u,
    CutsceneSkipZ = 10u,
    StartPause = 11u,
    Count = 12u
};

struct VjV6ActionBinding {
    VjV6GameAction action = VjV6GameAction::Punch;
    std::string primary_code;
    std::string secondary_code;
};

struct VjV6InputProfile {
    std::string profile_name;
    VjV6InputPresetKind preset_kind = VjV6InputPresetKind::KeyboardActionWASD;
    bool is_gamepad = false;
    std::array<VjV6ActionBinding, static_cast<size_t>(VjV6GameAction::Count)> bindings{};
};

struct VjV6ProfileValidationReport {
    bool valid = true;
    std::vector<std::string> missing_actions;
    std::vector<std::string> conflict_messages;
};

class VjV6DesktopInputProfiles {
public:
    VjV6DesktopInputProfiles() noexcept = default;

    [[nodiscard]] static VjV6InputProfile make_preset(VjV6InputPresetKind kind);
    [[nodiscard]] static const char* action_name(VjV6GameAction action) noexcept;
    [[nodiscard]] static const char* preset_name(VjV6InputPresetKind kind) noexcept;

    // Validates binding completeness and detects duplicate key/button collisions on mutually exclusive actions.
    [[nodiscard]] static VjV6ProfileValidationReport validate_profile(const VjV6InputProfile& profile);

    // Deterministic JSON serialization / deserialization.
    [[nodiscard]] static std::string serialize_profile_json(const VjV6InputProfile& profile);
    [[nodiscard]] static bool deserialize_profile_json(const std::string& json_text, VjV6InputProfile& out_profile);

    // Safe file persistence (closes stream handles cleanly before returning).
    [[nodiscard]] static bool save_profile_file(const std::string& file_path, const VjV6InputProfile& profile);
    [[nodiscard]] static bool load_profile_file(const std::string& file_path, VjV6InputProfile& out_profile);

private:
    static bool actions_may_share_binding(VjV6GameAction a, VjV6GameAction b) noexcept;
};

} // namespace vj
