#include "atlas/Strings.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <iterator>

namespace atlas {

namespace {

using Row = std::array<char const*, 3>; // in the order of kLanguages

constexpr Row kTexts[] = {
#define S(id, en, ja, zh) {en, ja, zh},
#define B(id, en, ja, zh)
#include "atlas/Strings.def"
#undef S
#undef B
};
static_assert(std::size(kTexts) == static_cast<std::size_t>(Str::Count));

struct BiomeRow {
    std::string_view id;
    Row              names;
};
constexpr BiomeRow kBiomes[] = {
#define S(id, en, ja, zh)
#define B(id, en, ja, zh) {id, {en, ja, zh}},
#include "atlas/Strings.def"
#undef S
#undef B
};

constexpr std::size_t column(Lang lang) {
    switch (lang) {
    case Lang::Japanese: return 1;
    case Lang::Chinese: return 2;
    default: return 0;
    }
}

std::atomic<Lang> g_language{Lang::English};

} // namespace

char const* text(Str id, Lang lang) { return kTexts[static_cast<std::size_t>(id)][column(lang)]; }

Lang langFromCode(std::string_view code) {
    if (code.empty()) return Lang::Unknown;
    auto is = [&](char a, char b) {
        auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
        return code.size() >= 2 && lower(code[0]) == a && lower(code[1]) == b && (code.size() == 2 || code[2] == '_' || code[2] == '-');
    };
    if (is('j', 'a')) return Lang::Japanese;
    if (is('z', 'h')) return Lang::Chinese; // zh_TW too: closer than English
    return Lang::English;
}

char const* langCode(Lang lang) {
    switch (lang) {
    case Lang::English: return "en";
    case Lang::Japanese: return "ja";
    case Lang::Chinese: return "zh";
    default: return "auto";
    }
}

void setLanguage(Lang lang) { g_language = lang == Lang::Unknown ? Lang::English : lang; }
Lang language() { return g_language; }

std::string biomeText(std::string_view id, Lang lang) {
    for (auto const& b : kBiomes)
        if (b.id == id) return b.names[column(lang)];
    return std::string(id);
}

void forEachBiomeText(void (*fn)(char const* name, void* user), void* user) {
    for (auto const& b : kBiomes)
        for (char const* n : b.names) fn(n, user);
}

std::string localizeNotice(std::string_view received, Lang lang) {
    for (auto i = static_cast<std::size_t>(Str::NoticePutRefused); i <= static_cast<std::size_t>(Str::NoticeStopFailed); ++i) {
        auto const id = static_cast<Str>(i);
        for (Lang const from : kLanguages) {
            std::string_view const known = text(id, from);
            // the ones that end with a colon have a recording's name after them
            bool const named = known.ends_with(": ") || known.ends_with("\uff1a");
            if (named ? received.starts_with(known) : received == known) return NoticeText{id, std::string(received.substr(known.size()))}.in(lang);
        }
    }
    return std::string(received);
}

} // namespace atlas
