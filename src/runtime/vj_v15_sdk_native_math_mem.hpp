#pragma once

#include "vj_ppc_runtime.hpp"

#include <cstdint>
#include <string>

namespace vj::runtime {

struct VjV15SdkNativeStats {
    uint64_t vec_calls       = 0u;
    uint64_t mtx_calls       = 0u;
    uint64_t quat_calls      = 0u;
    uint64_t mem_str_calls   = 0u;
    uint64_t trig_math_calls = 0u;

    [[nodiscard]] uint64_t total_calls() const noexcept {
        return vec_calls + mtx_calls + quat_calls + mem_str_calls + trig_math_calls;
    }
};

[[nodiscard]] bool is_supported_sdk_math_mem(const std::string& name) noexcept;

bool dispatch_sdk_math_mem(const std::string& name, PPCContext& ctx, Memory& mem);

[[nodiscard]] const VjV15SdkNativeStats& get_sdk_math_mem_stats() noexcept;

void reset_sdk_math_mem_stats() noexcept;

} // namespace vj::runtime
