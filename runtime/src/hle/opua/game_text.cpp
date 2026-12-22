// The recompilation's own in-game texts per release (game_text.h).
#include "game_text.h"

#include "guest_abi/guest_region.h"

#include <cstdint>
#include <cstring>
#include <unordered_map>

namespace OpuaText {
namespace {

#include "sjis_table.inc"

constexpr uint32_t kColumns = 188;

// Unicode -> Shift-JIS double-byte code, the first (lowest) code of a character that has several (the NEC / IBM
// duplicates of Windows-31J); the user-defined rows 0xF040-0xF9FC (private use) are left out.
const std::unordered_map<char16_t, uint16_t>& Encoder() {
    static const std::unordered_map<char16_t, uint16_t> map = [] {
        std::unordered_map<char16_t, uint16_t> m;
        for (uint32_t i = 0; i < sizeof(kSjisToUnicode) / sizeof(kSjisToUnicode[0]); ++i) {
            const char16_t u = static_cast<char16_t>(kSjisToUnicode[i]);
            if (!u || (u >= 0xE000 && u <= 0xF8FF)) continue;
            const uint32_t row = i / kColumns, col = i % kColumns;
            const uint8_t lead = static_cast<uint8_t>(row < 31 ? 0x81 + row : 0xE0 + row - 31);
            const uint8_t trail = static_cast<uint8_t>(col < 63 ? 0x40 + col : 0x80 + col - 63);
            m.emplace(u, static_cast<uint16_t>(lead << 8 | trail));
        }
        return m;
    }();
    return map;
}

}  // namespace

bool Japanese() {
    static const bool ja = std::strcmp(::GuestRegion::CurrentFacts().gameId, "RIPJAF") == 0;
    return ja;
}

std::string ToSjis(std::u16string_view s) {
    std::string out;
    out.reserve(s.size() * 2);
    for (char16_t ch : s) {
        if (ch < 0x80) {
            out.push_back(static_cast<char>(ch));
        } else if (ch >= 0xFF61 && ch <= 0xFF9F) {
            out.push_back(static_cast<char>(ch - 0xFF61 + 0xA1));
        } else if (const auto it = Encoder().find(ch); it != Encoder().end()) {
            out.push_back(static_cast<char>(it->second >> 8));
            out.push_back(static_cast<char>(it->second & 0xFF));
        } else {
            out.push_back('?');
        }
    }
    return out;
}

std::string Pick(const char* en, std::u16string_view ja) { return Japanese() ? ToSjis(ja) : std::string(en); }

size_t FitBytes(std::string_view s, size_t max) {
    if (s.size() <= max) return s.size();
    size_t n = 0;
    while (n < max) {
        const uint8_t b = static_cast<uint8_t>(s[n]);
        const size_t step = Japanese() && ((b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC)) ? 2 : 1;
        if (n + step > max) break;
        n += step;
    }
    return n;
}

}  // namespace OpuaText
