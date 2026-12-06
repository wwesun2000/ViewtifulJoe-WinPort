#include "vj_v10_host_cli_binder.hpp"

namespace vj {
namespace {

bool split_option_token(std::string_view token, std::string_view& out_key, std::string_view& out_inline_val, bool& has_inline) {
    const size_t eq_pos = token.find('=');
    if (eq_pos == std::string_view::npos) {
        out_key = token;
        out_inline_val = std::string_view{};
        has_inline = false;
        return true;
    }
    out_key = token.substr(0u, eq_pos);
    out_inline_val = token.substr(eq_pos + 1u);
    has_inline = true;
    return true;
}

bool consume_option_value(
    int argc,
    const char* const* argv,
    int& idx,
    bool has_inline,
    std::string_view inline_val,
    std::string_view flag_name,
    std::string& out_value,
    std::string& out_error
) {
    if (has_inline) {
        if (inline_val.empty()) {
            out_error = "Empty value supplied for " + std::string(flag_name);
            return false;
        }
        out_value = std::string(inline_val);
        return true;
    }
    if ((idx + 1) >= argc || argv[idx + 1] == nullptr) {
        out_error = "Missing value for " + std::string(flag_name);
        return false;
    }
    const std::string_view next_val(argv[idx + 1]);
    if (next_val.empty()) {
        out_error = "Empty value supplied for " + std::string(flag_name);
        return false;
    }
    out_value = std::string(next_val);
    ++idx;
    return true;
}

} // namespace

VjV10CliParseResult VjV10HostCliBinder::parse(int argc, const char* const* argv) {
    VjV10CliParseResult res{};
    res.options.shadow_mode = true;
    res.options.desktop_playable = false;

    if (argc <= 1 || argv == nullptr) {
        return res;
    }

    for (int i = 1; i < argc; ++i) {
        if (argv[i] == nullptr) {
            continue;
        }
        const std::string_view raw(argv[i]);
        std::string_view key{};
        std::string_view inline_val{};
        bool has_inline = false;
        split_option_token(raw, key, inline_val, has_inline);

        if (key == "--desktop-playable") {
            if (has_inline) {
                if (inline_val == "1" || inline_val == "true") {
                    res.options.desktop_playable = true;
                    res.options.shadow_mode = false;
                } else if (inline_val == "0" || inline_val == "false") {
                    res.options.desktop_playable = false;
                    res.options.shadow_mode = true;
                } else {
                    res.ok = false;
                    res.error_message = "Invalid boolean value for --desktop-playable: " + std::string(inline_val);
                    return res;
                }
            } else {
                res.options.desktop_playable = true;
                res.options.shadow_mode = false;
            }
            continue;
        }

        if (key == "--playability-guard") {
            if (has_inline) {
                if (inline_val == "1" || inline_val == "true") {
                    res.options.playability_guard = true;
                } else if (inline_val == "0" || inline_val == "false") {
                    res.options.playability_guard = false;
                } else {
                    res.ok = false;
                    res.error_message = "Invalid boolean value for --playability-guard: " + std::string(inline_val);
                    return res;
                }
            } else {
                res.options.playability_guard = true;
            }
            continue;
        }

        if (key == "--input-profile") {
            std::string val;
            if (!consume_option_value(argc, argv, i, has_inline, inline_val, key, val, res.error_message)) {
                res.ok = false;
                return res;
            }
            res.options.input_profile = val;
            continue;
        }

        if (key == "--quick-savestate-dir") {
            std::string val;
            if (!consume_option_value(argc, argv, i, has_inline, inline_val, key, val, res.error_message)) {
                res.ok = false;
                return res;
            }
            res.options.quick_savestate_dir = val;
            continue;
        }

        if (key == "--aspect") {
            std::string val;
            if (!consume_option_value(argc, argv, i, has_inline, inline_val, key, val, res.error_message)) {
                res.ok = false;
                return res;
            }
            if (val == "4:3") {
                res.options.aspect = VjV10AspectPreset::Ratio4x3;
            } else if (val == "16:9") {
                res.options.aspect = VjV10AspectPreset::Ratio16x9;
            } else if (val == "21:9") {
                res.options.aspect = VjV10AspectPreset::Ratio21x9;
            } else {
                res.ok = false;
                res.error_message = "Unsupported --aspect value: " + val;
                return res;
            }
            continue;
        }

        if (key == "--backend") {
            std::string val;
            if (!consume_option_value(argc, argv, i, has_inline, inline_val, key, val, res.error_message)) {
                res.ok = false;
                return res;
            }
            if (val == "vulkan") {
                res.options.backend = VjV10BackendKind::Vulkan;
            } else if (val == "d3d11") {
                res.options.backend = VjV10BackendKind::D3D11;
            } else {
                res.ok = false;
                res.error_message = "Unsupported --backend value: " + val;
                return res;
            }
            continue;
        }

        if (key == "--lang") {
            std::string val;
            if (!consume_option_value(argc, argv, i, has_inline, inline_val, key, val, res.error_message)) {
                res.ok = false;
                return res;
            }
            if (val == "zh-CN") {
                res.options.lang = VjV10LocaleCode::ZhCN;
            } else if (val == "en-US") {
                res.options.lang = VjV10LocaleCode::EnUS;
            } else if (val == "ja-JP") {
                res.options.lang = VjV10LocaleCode::JaJP;
            } else {
                res.ok = false;
                res.error_message = "Unsupported --lang value: " + val;
                return res;
            }
            continue;
        }

        res.options.passthrough_args.emplace_back(raw);
    }

    res.options.shadow_mode = !res.options.desktop_playable;
    return res;
}

std::string VjV10HostCliBinder::aspect_to_string(VjV10AspectPreset aspect) {
    switch (aspect) {
        case VjV10AspectPreset::Ratio4x3:
            return "4:3";
        case VjV10AspectPreset::Ratio16x9:
            return "16:9";
        case VjV10AspectPreset::Ratio21x9:
            return "21:9";
    }
    return "16:9";
}

std::string VjV10HostCliBinder::backend_to_string(VjV10BackendKind backend) {
    switch (backend) {
        case VjV10BackendKind::Vulkan:
            return "vulkan";
        case VjV10BackendKind::D3D11:
            return "d3d11";
    }
    return "vulkan";
}

std::string VjV10HostCliBinder::locale_to_string(VjV10LocaleCode lang) {
    switch (lang) {
        case VjV10LocaleCode::ZhCN:
            return "zh-CN";
        case VjV10LocaleCode::EnUS:
            return "en-US";
        case VjV10LocaleCode::JaJP:
            return "ja-JP";
    }
    return "zh-CN";
}

std::vector<std::string> VjV10HostCliBinder::build_v9_controller_argv(const VjV10HostCliOptions& options) {
    std::vector<std::string> args;
    args.emplace_back("vj_port");
    if (options.desktop_playable) {
        args.emplace_back("--desktop-playable");
    }
    args.emplace_back("--backend");
    args.push_back(backend_to_string(options.backend));
    args.emplace_back("--aspect");
    args.push_back(aspect_to_string(options.aspect));
    args.emplace_back("--lang");
    args.push_back(locale_to_string(options.lang));
    return args;
}

} // namespace vj
