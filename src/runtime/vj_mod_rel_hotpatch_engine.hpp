#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Mod JSON Data/Constant Hotpatch Engine
// with Bounds-Checked Regions, Game-ID Gating & Atomic Rollback
// Standalone C++20; uses distinct ModPatch* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vj::runtime {

enum class ModPatchValueType : uint8_t {
    U8 = 0u,
    U16Be,
    U32Be,
    F32Be
};

enum class ModPatchStatus : uint8_t {
    Ok = 0u,
    GameIdSkipped,
    DuplicatePatchId,
    OutOfBoundsRegion,
    ExpectedBytesMismatch,
    MemoryIoFailed,
    ParseError
};

struct ModPatchAllowedRegion {
    uint32_t base_addr = 0u;
    uint32_t byte_size = 0u;
    std::string label;
};

struct ModPatchWriteOp {
    uint32_t addr = 0u;
    ModPatchValueType type = ModPatchValueType::U32Be;
    uint32_t u32_val = 0u;
    float f32_val = 0.0f;
    std::optional<uint32_t> expected_u32;
};

struct ModPatchBundle {
    std::string patch_id;
    std::string game_id; // e.g. "GVFJ08" or "*" for any
    std::vector<ModPatchWriteOp> writes;
};

struct ModPatchBackupSlice {
    uint32_t addr = 0u;
    std::vector<uint8_t> original_bytes;
};

struct ModPatchAppliedRecord {
    std::string patch_id;
    std::vector<ModPatchBackupSlice> backups;
};

struct ModPatchApplyResult {
    ModPatchStatus status = ModPatchStatus::Ok;
    size_t writes_applied = 0u;
    bool rolled_back_on_error = false;
};

using ModPatchReadMemFn = std::function<bool(uint32_t addr, uint8_t* dst, size_t len)>;
using ModPatchWriteMemFn = std::function<bool(uint32_t addr, const uint8_t* src, size_t len)>;

class VjModRelHotpatchEngine {
public:
    VjModRelHotpatchEngine() = default;

    void reset();
    void set_active_game_id(std::string game_id) { active_game_id_ = std::move(game_id); }
    [[nodiscard]] const std::string& active_game_id() const noexcept { return active_game_id_; }

    void add_allowed_region(uint32_t base_addr, uint32_t byte_size, std::string label = {});
    [[nodiscard]] bool is_range_allowed(uint32_t addr, size_t len) const noexcept;

    [[nodiscard]] static size_t value_byte_size(ModPatchValueType t) noexcept;
    [[nodiscard]] static bool parse_patch_json(std::string_view json_text, ModPatchBundle& out_bundle);

    [[nodiscard]] ModPatchApplyResult apply_patch(
        const ModPatchBundle& bundle,
        const ModPatchReadMemFn& read_mem,
        const ModPatchWriteMemFn& write_mem
    );

    bool rollback_patch(const std::string& patch_id, const ModPatchWriteMemFn& write_mem);
    size_t rollback_all(const ModPatchWriteMemFn& write_mem);

    [[nodiscard]] size_t applied_patch_count() const noexcept { return applied_.size(); }
    [[nodiscard]] bool is_patch_applied(const std::string& patch_id) const noexcept;

private:
    static void encode_value_be(const ModPatchWriteOp& op, uint8_t out_bytes[4]) noexcept;

    std::string active_game_id_;
    std::vector<ModPatchAllowedRegion> regions_;
    std::vector<ModPatchAppliedRecord> applied_;
};

} // namespace vj::runtime
