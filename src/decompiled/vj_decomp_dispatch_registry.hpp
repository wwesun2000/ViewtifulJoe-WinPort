#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace vj::decompiled {

using LiftedDispatchFn = int32_t (*)(void* user_ctx, uint32_t arg0, uint32_t arg1);

enum class DispatchRegisterStatus : uint8_t {
    Ok                   = 0u,
    NullHandler          = 1u,
    UnalignedAddress     = 2u,
    OutOfTextSection     = 3u,
    NonEntryHookRejected = 4u,
    DuplicateEntry       = 5u
};

struct RegisteredDispatchEntry {
    uint32_t ppc_va = 0u;
    std::string symbol_name{};
    std::string handler_label{};
    LiftedDispatchFn handler = nullptr;
    uint64_t call_count = 0u;
};

struct DispatchAuditReport {
    uint32_t text_start = 0u;
    uint32_t text_end = 0u;
    size_t known_entry_point_count = 0u;
    size_t registered_handler_count = 0u;
    uint32_t rejected_null_handler = 0u;
    uint32_t rejected_unaligned = 0u;
    uint32_t rejected_out_of_text = 0u;
    uint32_t rejected_non_entry = 0u;
    uint32_t rejected_duplicate = 0u;
};

[[nodiscard]] std::string_view dispatch_status_to_string(DispatchRegisterStatus status) noexcept;

class DecompDispatchRegistry {
public:
    DecompDispatchRegistry() = default;
    DecompDispatchRegistry(uint32_t text_start, uint32_t text_end) noexcept;

    void configure_text_bounds(uint32_t text_start, uint32_t text_end) noexcept;
    void clear() noexcept;

    // Load verified entry-point symbols (zero fabricated addresses)
    [[nodiscard]] bool register_known_entry_point(uint32_t ppc_va, std::string_view symbol_name);
    [[nodiscard]] size_t load_symbol_manifest_json(std::string_view json_text);
    [[nodiscard]] bool load_symbol_manifest_file(const std::filesystem::path& manifest_path, size_t& out_loaded_count);

    [[nodiscard]] bool is_in_text_section(uint32_t ppc_va) const noexcept;
    [[nodiscard]] bool is_known_entry_point(uint32_t ppc_va) const noexcept;

    // Enforces NGC Zero Non-Entry Hook Rule at runtime
    [[nodiscard]] DispatchRegisterStatus register_handler(
        uint32_t ppc_va,
        std::string_view handler_label,
        LiftedDispatchFn handler,
        bool allow_override = false);

    [[nodiscard]] const RegisteredDispatchEntry* lookup(uint32_t ppc_va) const noexcept;
    [[nodiscard]] bool dispatch(
        uint32_t ppc_va,
        void* user_ctx,
        uint32_t arg0,
        uint32_t arg1,
        int32_t& out_return_code) noexcept;

    [[nodiscard]] DispatchAuditReport audit_report() const noexcept;

private:
    uint32_t text_start_ = 0u;
    uint32_t text_end_ = 0u;
    std::unordered_map<uint32_t, std::string> known_entries_{};
    std::unordered_map<uint32_t, RegisteredDispatchEntry> handlers_{};

    uint32_t rejected_null_handler_ = 0u;
    uint32_t rejected_unaligned_ = 0u;
    uint32_t rejected_out_of_text_ = 0u;
    uint32_t rejected_non_entry_ = 0u;
    uint32_t rejected_duplicate_ = 0u;
};

} // namespace vj::decompiled
