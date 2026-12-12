#pragma once
// WorldAtlas' texts in every language (Strings.def). Engine-free: the client's screens, the
// server's notices and the tests share it.

#include <cstdint>
#include <string>
#include <string_view>

namespace atlas {

// The numbers are sent in Hello (docs/DESIGN.md 4): do not reuse or change them.
enum class Lang : std::uint8_t {
    Unknown  = 0, // a client up to 0.1.0; its screens are Japanese
    English  = 1,
    Japanese = 2,
    Chinese  = 3, // Simplified
};
inline constexpr Lang kLanguages[] = {Lang::English, Lang::Japanese, Lang::Chinese};

enum class Str : std::uint16_t {
#define S(id, en, ja, zh) id,
#define B(id, en, ja, zh)
#include "atlas/Strings.def"
#undef S
#undef B
    Count
};

// The text in a language (English for Unknown).
char const* text(Str id, Lang lang);

// The language for a locale code like "ja_JP" or "zh-TW"; English when there is no
// translation for it, Unknown when the code is empty.
Lang langFromCode(std::string_view code);
// "en", "ja", "zh"; "auto" for Unknown.
char const* langCode(Lang lang);

// The language of this process' screens (the client), and a text in it.
void setLanguage(Lang lang);
Lang language();
inline char const* tr(Str id) { return text(id, language()); }

// A biome's name by its id without "minecraft:"; the id itself when it is not listed.
std::string biomeText(std::string_view id, Lang lang);
// Every biome name in every language (for the fonts).
void forEachBiomeText(void (*fn)(char const* name, void* user), void* user);

// A notice for a player: a text and what follows it (a recording's name).
struct NoticeText {
    Str         id;
    std::string arg;
    [[nodiscard]] std::string in(Lang lang) const { return text(id, lang) + arg; }
};
// A notice a server sent, in `lang`: known notices are recognised in any language
// (older servers send Japanese only); other text comes back as it is.
std::string localizeNotice(std::string_view received, Lang lang);

} // namespace atlas
