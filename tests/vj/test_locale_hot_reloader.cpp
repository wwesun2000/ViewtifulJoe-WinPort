#include "vj_locale_hot_reloader.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_impl(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_impl((expr), #expr, __LINE__)

void write_text_file(const std::filesystem::path& p, const std::string& content) {
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    ofs.close();
}

void test_fallback_chain_and_patch_priority() {
    using namespace vj::l10n;
    const auto tmp_dir = std::filesystem::temp_directory_path() / "vj_hot_reloader_test_dir";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);

    const auto zh_path = tmp_dir / "zh_CN.json";
    const auto en_path = tmp_dir / "en_US.json";
    const auto ja_path = tmp_dir / "ja_JP.json";
    const auto p1_path = tmp_dir / "patch_low.json";
    const auto p2_path = tmp_dir / "patch_high.json";

    write_text_file(zh_path, "{\"entries\":{\"K_HERO\":\"红侠乔\",\"K_COMMON\":\"开始\"}}");
    write_text_file(en_path, "{\"entries\":{\"K_EN_ONLY\":\"Viewtiful!\",\"K_COMMON\":\"Start\"}}");
    write_text_file(ja_path, "{\"entries\":{\"K_JA_ONLY\":\"変身！\"}}");
    write_text_file(p1_path, "{\"K_HERO\":\"红侠乔（补丁1）\"}");
    write_text_file(p2_path, "{\"K_HERO\":{\"zh_CN\":\"红侠乔（精选补丁2）\",\"en_US\":\"Joe Patch 2\"}}");

    VjLocaleHotReloader reloader{};
    reloader.set_primary_locale(HotReloadLocale::ZhCn);
    VJ_EXPECT(reloader.fallback_chain().size() == 3u);
    VJ_EXPECT(reloader.fallback_chain()[0] == HotReloadLocale::ZhCn);
    VJ_EXPECT(reloader.fallback_chain()[1] == HotReloadLocale::EnUs);
    VJ_EXPECT(reloader.fallback_chain()[2] == HotReloadLocale::JaJp);

    VJ_EXPECT(reloader.register_base_file(HotReloadLocale::ZhCn, zh_path));
    VJ_EXPECT(reloader.register_base_file(HotReloadLocale::EnUs, en_path));
    VJ_EXPECT(reloader.register_base_file(HotReloadLocale::JaJp, ja_path));
    VJ_EXPECT(reloader.register_patch_file("fan_low", HotReloadLocale::ZhCn, p1_path, 50));
    VJ_EXPECT(reloader.register_patch_file("fan_high", HotReloadLocale::ZhCn, p2_path, 200));
    VJ_EXPECT(reloader.layer_count() == 5u);

    // Highest priority patch wins
    const auto r_hero = reloader.resolve("K_HERO");
    VJ_EXPECT(r_hero.found);
    VJ_EXPECT(!r_hero.used_fallback);
    VJ_EXPECT(r_hero.source_tier == HotReloadSourceTier::FanPatch);
    VJ_EXPECT(r_hero.text == "红侠乔（精选补丁2）");
    VJ_EXPECT(r_hero.source_label == "fan_high");

    // Fallback zh_CN -> en_US
    const auto r_en = reloader.resolve("K_EN_ONLY");
    VJ_EXPECT(r_en.found);
    VJ_EXPECT(r_en.used_fallback);
    VJ_EXPECT(r_en.resolved_locale == HotReloadLocale::EnUs);
    VJ_EXPECT(r_en.text == "Viewtiful!");

    // Fallback zh_CN -> en_US -> ja_JP
    const auto r_ja = reloader.resolve("K_JA_ONLY");
    VJ_EXPECT(r_ja.found);
    VJ_EXPECT(r_ja.used_fallback);
    VJ_EXPECT(r_ja.resolved_locale == HotReloadLocale::JaJp);
    VJ_EXPECT(r_ja.text == "変身！");

    // Disk overwrite hot-reload
    write_text_file(p2_path, "{\"K_HERO\":{\"zh_CN\":\"红侠乔（热重载版）\"}}");
    const uint32_t changed = reloader.poll_and_reload_changed();
    VJ_EXPECT(changed == 1u);
    VJ_EXPECT(reloader.total_reload_events() == 1ull);
    const auto r_hot = reloader.resolve("K_HERO");
    VJ_EXPECT(r_hot.text == "红侠乔（热重载版）");

    // Second poll without changes reloads 0 layers
    VJ_EXPECT(reloader.poll_and_reload_changed() == 0u);

    // Missing-key deduplication and JSON export
    const auto m1 = reloader.resolve("W3_MISSING_001", "Raw Fallback Text");
    const auto m2 = reloader.resolve("W3_MISSING_001", "Raw Fallback Text");
    const auto m3 = reloader.resolve("W3_MISSING_002", "Another Raw");
    VJ_EXPECT(!m1.found);
    VJ_EXPECT(m1.text == "Raw Fallback Text");
    VJ_EXPECT(m2.source_tier == HotReloadSourceTier::RawFallback);
    VJ_EXPECT(!m3.found);
    VJ_EXPECT(reloader.missing_key_count() == 2u);

    const auto out_log = tmp_dir / "missing_keys.json";
    VJ_EXPECT(reloader.write_missing_keys_json(out_log));
    const std::string exported = reloader.export_missing_keys_json();
    VJ_EXPECT(exported.find("\"missing_count\":2") != std::string::npos);
    VJ_EXPECT(exported.find("\"hit_count\":2") != std::string::npos);

    // Cleanup (all streams already closed)
    std::filesystem::remove(zh_path, ec);
    std::filesystem::remove(en_path, ec);
    std::filesystem::remove(ja_path, ec);
    std::filesystem::remove(p1_path, ec);
    std::filesystem::remove(p2_path, ec);
    std::filesystem::remove(out_log, ec);
    std::filesystem::remove_all(tmp_dir, ec);
}

} // namespace

int main() {
    test_fallback_chain_and_patch_priority();

    std::cout << "test_locale_hot_reloader: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}
