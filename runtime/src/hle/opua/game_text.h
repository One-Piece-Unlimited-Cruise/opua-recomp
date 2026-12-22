// The recompilation's own in-game texts (the pause Cheats / Debug pages, the Items count window), per release. Both OPUA
// releases keep their text as NUL-terminated 8-bit strings: NTSC-U RIPEAF ASCII, NTSC-J RIPJAF Shift-JIS (vault
// references/strt, entities/japanese-release). Each release has one language, so there is no language setting to follow.
// Japanese wording follows the JP disc: full-width ＨＰ / ＳＰ, 【ＢｒｅａｋＳｈｏｔ】, アイテム, "いくつ捨てますか？" (main.dol).
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace OpuaText {

// Whether the running release is the Japanese one.
bool Japanese();

// Shift-JIS (Windows-31J) bytes of `s`; a character Shift-JIS has no code for becomes '?'.
std::string ToSjis(std::u16string_view s);

// The text for the running release, in its encoding.
std::string Pick(const char* en, std::u16string_view ja);

// The longest prefix of `s` of at most `max` bytes that does not cut a double-byte character.
size_t FitBytes(std::string_view s, size_t max);

}  // namespace OpuaText
