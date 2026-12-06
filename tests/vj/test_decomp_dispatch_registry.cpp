#include "vj_decomp_dispatch_registry.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <system_error>

using namespace vj::decompiled;

namespace {

int32_t sample_lifted_add(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    if (user_ctx != nullptr) {
        auto* counter = static_cast<uint32_t*>(user_ctx);
        ++(*counter);
    }
    return static_cast<int32_t>(arg0 + arg1);
}

int32_t sample_lifted_mul(void* /*user_ctx*/, uint32_t arg0, uint32_t arg1) {
    return static_cast<int32_t>(arg0 * arg1);
}

void test_synthetic_manifest_acceptance_and_rejection() {
    // Use synthetic non-0x80xxxxxx .text bounds to validate pure logic without fabricated game VAs
    constexpr uint32_t kTextStart = 0x00100000u;
    constexpr uint32_t kTextEnd   = 0x00200000u;

    DecompDispatchRegistry reg(kTextStart, kTextEnd);

    const std::string_view synthetic_manifest = R"json({
        "symbols": [
            {"addr": "0x00100100", "name": "fn_entry_alpha"},
            {"addr": "0x00100240", "name": "fn_entry_beta"},
            {"addr": "0x00100242", "name": "fn_bad_unaligned"},
            {"addr": "0x00250000", "name": "fn_bad_out_of_text"}
        ]
    })json";

    const size_t loaded = reg.load_symbol_manifest_json(synthetic_manifest);
    assert(loaded == 2u);
    assert(reg.is_known_entry_point(0x00100100u));
    assert(reg.is_known_entry_point(0x00100240u));
    assert(!reg.is_known_entry_point(0x00100242u));
    assert(!reg.is_known_entry_point(0x00250000u));

    // Accept valid entry-point hook
    assert(reg.register_handler(0x00100100u, "lifted_add", &sample_lifted_add) == DispatchRegisterStatus::Ok);

    // Reject duplicate without allow_override
    assert(reg.register_handler(0x00100100u, "lifted_mul", &sample_lifted_mul, false) ==
           DispatchRegisterStatus::DuplicateEntry);

    // Reject mid-function / non-entry address inside .text (NGC Zero Non-Entry Hook Rule)
    assert(reg.register_handler(0x00100104u, "mid_fn_hook", &sample_lifted_add) ==
           DispatchRegisterStatus::NonEntryHookRejected);
    assert(dispatch_status_to_string(DispatchRegisterStatus::NonEntryHookRejected) == "NON_ENTRY_HOOK_REJECTED");

    // Reject out-of-text address
    assert(reg.register_handler(0x00200000u, "oob_hook", &sample_lifted_add) ==
           DispatchRegisterStatus::OutOfTextSection);

    // Reject unaligned address
    assert(reg.register_handler(0x00100102u, "unaligned_hook", &sample_lifted_add) ==
           DispatchRegisterStatus::UnalignedAddress);

    // Reject null handler
    assert(reg.register_handler(0x00100240u, "null_hook", nullptr) ==
           DispatchRegisterStatus::NullHandler);

    // Allow override explicitly
    assert(reg.register_handler(0x00100100u, "lifted_mul", &sample_lifted_mul, true) ==
           DispatchRegisterStatus::Ok);

    int32_t ret = 0;
    assert(reg.dispatch(0x00100100u, nullptr, 6u, 7u, ret));
    assert(ret == 42);
    assert(!reg.dispatch(0x00100104u, nullptr, 1u, 2u, ret));

    const auto audit = reg.audit_report();
    assert(audit.known_entry_point_count == 2u);
    assert(audit.registered_handler_count == 1u);
    assert(audit.rejected_duplicate == 1u);
    assert(audit.rejected_non_entry == 1u);
    assert(audit.rejected_out_of_text == 1u);
    assert(audit.rejected_unaligned == 1u);
    assert(audit.rejected_null_handler == 1u);
}

void test_file_manifest_load_and_dispatch_counter() {
    const std::filesystem::path tmp_path = std::filesystem::temp_directory_path() / "vj_test_symbols_manifest.json";
    {
        std::ofstream ofs(tmp_path, std::ios::out | std::ios::trunc | std::ios::binary);
        assert(ofs.is_open());
        ofs << R"json([{"va": 1048576, "symbol": "fn_file_entry_0"}])json";
    }

    DecompDispatchRegistry reg(0x00100000u, 0x00110000u);
    size_t loaded = 0u;
    assert(reg.load_symbol_manifest_file(tmp_path, loaded));
    assert(loaded == 1u);

    std::error_code ec;
    (void)std::filesystem::remove(tmp_path, ec);

    assert(reg.register_handler(0x00100000u, "file_entry_add", &sample_lifted_add) == DispatchRegisterStatus::Ok);
    uint32_t ctx_calls = 0u;
    int32_t ret = 0;
    assert(reg.dispatch(0x00100000u, &ctx_calls, 19u, 23u, ret));
    assert(ret == 42);
    assert(ctx_calls == 1u);

    const auto* entry = reg.lookup(0x00100000u);
    assert(entry != nullptr);
    assert(entry->symbol_name == "fn_file_entry_0");
    assert(entry->call_count == 1u);
}

} // namespace

int main() {
    test_synthetic_manifest_acceptance_and_rejection();
    test_file_manifest_load_and_dispatch_counter();
    std::cout << "test_decomp_dispatch_registry PASSED (2/2 suites)\n";
    return 0;
}
