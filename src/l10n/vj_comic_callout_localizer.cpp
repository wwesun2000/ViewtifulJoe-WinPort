#include "vj_comic_callout_localizer.hpp"

#include <cctype>

namespace vj::l10n {

std::string_view callout_locale_code(CalloutLocale locale) noexcept {
    switch (locale) {
        case CalloutLocale::ZhCn: return "zh_CN";
        case CalloutLocale::EnUs: return "en_US";
        case CalloutLocale::JaJp: return "ja_JP";
    }
    return "zh_CN";
}

CalloutLocale parse_callout_locale(std::string_view code) noexcept {
    if (code == "en_US" || code == "en" || code == "EN") {
        return CalloutLocale::EnUs;
    }
    if (code == "ja_JP" || code == "ja" || code == "JA") {
        return CalloutLocale::JaJp;
    }
    return CalloutLocale::ZhCn;
}

std::string normalize_callout_key(std::string_view raw_key) {
    std::string out;
    out.reserve(raw_key.size());
    bool prev_space = false;
    for (unsigned char ch : raw_key) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            if (!out.empty() && !prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
        } else {
            out.push_back(static_cast<char>(std::toupper(ch)));
            prev_space = false;
        }
    }
    if (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

ComicCalloutLocalizer::ComicCalloutLocalizer() {
    populate_defaults();
}

void ComicCalloutLocalizer::populate_defaults() {
    const CalloutDefinition defaults[] = {
        // Combat VFX & Action Callouts
        {"CALLOUT_JUST_DODGE", "华丽闪避！", "JUST DODGE!", "ジャスト回避！",
         ComicPaletteToken::VfxGold, OverlayScope::FunctionalMenu},
        {"CALLOUT_COUNTER_HIT", "反击命中！", "COUNTER HIT!", "カウンターヒット！",
         ComicPaletteToken::HeroRed, OverlayScope::FunctionalMenu},
        {"CALLOUT_SLOW_STRIKE", "慢镜重击！", "SLOW STRIKE!", "スローストライク！",
         ComicPaletteToken::SystemCyan, OverlayScope::FunctionalMenu},
        {"CALLOUT_MACH_FLAME", "马赫点火！", "MACH FLAME!", "マッハフレイム！",
         ComicPaletteToken::HeroRed, OverlayScope::FunctionalMenu},
        {"CALLOUT_ZOOM_FINISHER", "特写终结！", "ZOOM FINISHER!", "ズームフィニッシュ！",
         ComicPaletteToken::HeroRed, OverlayScope::FunctionalMenu},
        {"CALLOUT_CHAIN_BONUS", "连锁击飞！", "CHAIN BONUS!", "チェインボーナス！",
         ComicPaletteToken::AlertYellow, OverlayScope::FunctionalMenu},
        {"CALLOUT_GUARD_BREAK", "破防成功！", "GUARD BREAK!", "ガードブレイク！",
         ComicPaletteToken::AlertYellow, OverlayScope::FunctionalMenu},
        {"CALLOUT_MISSILE_RETURN", "飞弹反弹！", "MISSILE RETURN!", "ミサイル返球！",
         ComicPaletteToken::SystemCyan, OverlayScope::FunctionalMenu},
        {"CALLOUT_BOSS_STUN", "头目眩晕！全力输出！", "BOSS STUNNED! UNLEASH!", "ボス気絶！一気に攻めろ！",
         ComicPaletteToken::VfxGold, OverlayScope::FunctionalMenu},
        {"CALLOUT_DOUBLE_KO", "双重击破！", "DOUBLE K.O.!", "ダブルK.O.！",
         ComicPaletteToken::VfxGold, OverlayScope::FunctionalMenu},
        {"CALLOUT_TRIPLE_KO", "三重击破！", "TRIPLE K.O.!", "トリプルK.O.！",
         ComicPaletteToken::HeroRed, OverlayScope::FunctionalMenu},
        {"CALLOUT_VIEWTIFUL_KO", "红侠全灭！", "VIEWTIFUL K.O.!", "ビューティフルK.O.！",
         ComicPaletteToken::VfxGold, OverlayScope::FunctionalMenu},
        {"CALLOUT_VFX_READY", "VFX 充能完毕！变身出发，宝贝！", "VFX READY! HENSHIN-A-GO-GO, BABY!", "VFX準備完了！ヘンシン・ア・ゴーゴー！",
         ComicPaletteToken::VfxGold, OverlayScope::FunctionalMenu},
        {"CALLOUT_TAKE2_USED", "场记板再拍！Take 2 重新开镜！", "TAKE 2! ACTION AGAIN!", "テイク2！再撮影スタート！",
         ComicPaletteToken::AlertYellow, OverlayScope::FunctionalMenu},

        // Clear Rank Callouts
        {"RANK_RAINBOW_V", "彩虹 V 评价！完美特摄大片！", "RAINBOW-V RANK! PERFECT!", "レインボーV評価！完璧！",
         ComicPaletteToken::VfxGold, OverlayScope::FunctionalMenu},
        {"RANK_V", "V 级评价！精彩绝伦！", "V RANK! VIEWTIFUL!", "Vランク！ビューティフル！",
         ComicPaletteToken::VfxGold, OverlayScope::FunctionalMenu},
        {"RANK_A", "A 级评价！干得漂亮！", "A RANK! AWESOME!", "Aランク！見事だ！",
         ComicPaletteToken::AlertYellow, OverlayScope::FunctionalMenu},
        {"RANK_B", "B 级评价！表现不俗！", "B RANK! COOL!", "Bランク！いい調子だ！",
         ComicPaletteToken::SystemCyan, OverlayScope::FunctionalMenu},
        {"RANK_C", "C 级评价！继续加油！", "C RANK! GOOD!", "Cランク！もう一息！",
         ComicPaletteToken::DialogueWhite, OverlayScope::FunctionalMenu},
        {"RANK_D", "D 级评价！重整旗鼓！", "D RANK! TRY AGAIN!", "Dランク！立て直そう！",
         ComicPaletteToken::HeroRed, OverlayScope::FunctionalMenu},

        // DEC-022 Stylized Art entries (skipped when skip_stylized_art_ == true)
        {"VIEWTIFUL JOE", "红侠乔伊", "VIEWTIFUL JOE", "ビューティフル ジョー",
         ComicPaletteToken::HeroRed, OverlayScope::StylizedArtSkip},
        {"PRESS START", "按 START 键开始", "PRESS START", "スタートボタンを押してください",
         ComicPaletteToken::VfxGold, OverlayScope::StylizedArtSkip},
        {"NEW GAME", "新游戏", "NEW GAME", "ニューゲーム",
         ComicPaletteToken::HeroRed, OverlayScope::StylizedArtSkip},
        {"TITLE_LOGO", "红侠乔伊：重燃", "VIEWTIFUL JOE: REVIVAL", "ビューティフル ジョー リバイバル",
         ComicPaletteToken::HeroRed, OverlayScope::StylizedArtSkip}
    };

    for (const auto& item : defaults) {
        register_callout(item);
    }
}

void ComicCalloutLocalizer::register_callout(const CalloutDefinition& def) {
    CalloutDefinition normalized = def;
    normalized.key = normalize_callout_key(def.key);
    entries_[normalized.key] = std::move(normalized);
}

bool ComicCalloutLocalizer::has_callout(std::string_view raw_key) const {
    const std::string key = normalize_callout_key(raw_key);
    return entries_.find(key) != entries_.end();
}

LocalizedCallout ComicCalloutLocalizer::resolve(std::string_view raw_key) noexcept {
    return resolve_for(raw_key, locale_);
}

LocalizedCallout ComicCalloutLocalizer::resolve_for(std::string_view raw_key, CalloutLocale locale) noexcept {
    LocalizedCallout result{};
    const std::string norm_key = normalize_callout_key(raw_key);
    result.key = norm_key;

    // DEC-022 stylized art guard applies even if key isn't explicitly in entries_
    const OverlayScope default_scope = classify_default_overlay_scope(norm_key);
    const auto it = entries_.find(norm_key);
    if (it == entries_.end()) {
        if (skip_stylized_art_ && default_scope == OverlayScope::StylizedArtSkip) {
            result.scope = OverlayScope::StylizedArtSkip;
            result.skipped_stylized_art = true;
            ++skipped_stylized_count_;
            return result;
        }
        ++miss_count_;
        return result;
    }

    const CalloutDefinition& def = it->second;
    result.scope = def.scope;
    result.palette = def.palette;
    result.fill_rgba = static_cast<uint32_t>(def.palette);
    result.outline_rgba = static_cast<uint32_t>(ComicPaletteToken::OutlineBlack);

    if (skip_stylized_art_ && def.scope == OverlayScope::StylizedArtSkip) {
        result.found = true;
        result.skipped_stylized_art = true;
        ++skipped_stylized_count_;
        return result;
    }

    switch (locale) {
        case CalloutLocale::ZhCn:
            result.text = def.zh_cn;
            break;
        case CalloutLocale::EnUs:
            result.text = def.en_us;
            break;
        case CalloutLocale::JaJp:
            result.text = def.ja_jp;
            break;
    }
    result.found = true;
    result.skipped_stylized_art = false;
    ++resolved_count_;
    return result;
}

void ComicCalloutLocalizer::reset_counters() noexcept {
    resolved_count_ = 0u;
    skipped_stylized_count_ = 0u;
    miss_count_ = 0u;
}

} // namespace vj::l10n
