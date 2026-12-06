#include "ngc_config_path.hpp"

#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#endif

namespace ngc {

std::filesystem::path current_executable_directory() {
#ifdef _WIN32
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0u) return {};
        if (length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path(buffer).parent_path();
        }
        if (buffer.size() >= 32768u) return {};
        buffer.resize((std::min)(32768u, static_cast<unsigned>(buffer.size() * 2u)));
    }
#else
    return {};
#endif
}

} // namespace ngc
