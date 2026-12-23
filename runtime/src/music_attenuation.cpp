// The overlay's Music, Sound Effects, UI and Voices sliders.
//
// Every sound of an nw4r sound archive (BRSAR) belongs to a sound player ("strmp_bgm_01", "sep_luf_vce", "PLY_SYS"), and
// the running sound multiplies its own volume by its player's (nw4r::snd::SoundPlayer mVolume) each time the sound
// thread updates it. The sliders scale that player volume. The category of a player comes from its name in the archive
// on the disc, so releases with other player lists work too. The game's own value stays the base: a value that is not
// the one written here is a new one from the game. With every slider at 100 % nothing is read or written.
// Movies and the Wii Remote speaker do not go through these players; Master covers movies.
//
// Muting the music while other media plays (upstream: C++/WinRT, which LLVM-MinGW does not ship) is not ported.
#include "music_attenuation.h"

#include "hle/opua/sound_players.h"
#include "memory.h"
#include "runtime_log.h"

#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// hle/storage/dvd.cpp: the host file behind a disc path, empty when there is none.
std::filesystem::path DVD_HLE_HostPath(const char* dvdPath);

namespace MusicAttenuation {
namespace {
enum class Category : uint8_t { Music, Effects, Ui, Voices, Count };
constexpr size_t kCategories = static_cast<size_t>(Category::Count);
constexpr std::array<const char*, kCategories> kCategoryNames{"music", "effects", "ui", "voices"};

std::array<std::atomic<float>, kCategories> g_volume{1.0f, 1.0f, 1.0f, 1.0f};
std::atomic<bool> g_enabled{false};

void SetCategory(Category category, float volume) noexcept { g_volume[static_cast<size_t>(category)].store(volume); }

Category Classify(std::string_view name) {
    const auto has = [&](std::string_view part) { return name.find(part) != std::string_view::npos; };
    if (has("_bgm") || has("midiseq") || has("PLY_BGM") || has("PLY_JNG") || has("PLY_ADD_")) return Category::Music;
    if (has("_vce") || has("_vc1note") || has("_spcomb_vc") || has("voice")) return Category::Voices;
    if (has("sep_sys") || has("PLY_SYS")) return Category::Ui;
    return Category::Effects;
}

struct Archive {
    std::vector<Category> players; // by player number; empty when the file cannot be read
};

uint32_t Be32(const std::vector<uint8_t>& data, size_t at) {
    if (at + 4 > data.size()) throw std::out_of_range("BRSAR");
    return static_cast<uint32_t>(data[at]) << 24 | static_cast<uint32_t>(data[at + 1]) << 16 |
           static_cast<uint32_t>(data[at + 2]) << 8 | data[at + 3];
}

// The player table of a BRSAR: header (0x10 SYMB offset, 0x18 INFO offset, 0x1C INFO size), SYMB string table, INFO
// reference 2 (players: u32 name id, u8 playable count, ...). References are { u32 kind, u32 offset }.
Archive ReadArchive(const char* dvdPath) {
    Archive archive;
    try {
        std::ifstream file(DVD_HLE_HostPath(dvdPath), std::ios::binary);
        std::vector<uint8_t> data(0x40);
        if (!file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())) ||
            std::memcmp(data.data(), "RSAR", 4) != 0) return archive;
        const size_t symb = Be32(data, 0x10), info = Be32(data, 0x18), end = info + Be32(data, 0x1C);
        if (end > 64u * 1024 * 1024) return archive;
        data.resize(end);
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()))) return archive;
        const size_t strings = symb + 8, stringTable = strings + Be32(data, strings);
        const size_t base = info + 8, table = base + Be32(data, base + 2 * 8 + 4);
        const uint32_t count = Be32(data, table), stringCount = Be32(data, stringTable);
        if (count > 4096) return archive;
        std::vector<Category> players(count, Category::Effects);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t name = Be32(data, base + Be32(data, table + 4 + i * 8 + 4));
            if (name >= stringCount) continue;
            const size_t at = strings + Be32(data, stringTable + 4 + name * 4);
            size_t stop = at;
            while (stop < data.size() && data[stop] != 0) ++stop;
            players[i] = Classify({reinterpret_cast<const char*>(data.data()) + at, stop - at});
        }
        archive.players = std::move(players);
    } catch (const std::exception&) {
        archive.players.clear();
    }
    return archive;
}

// What was last written into a player's volume, and the game's value it was made from (IEEE bits).
struct Slot {
    uint32_t base = 0;
    uint32_t written = 0;
    bool active = false;
};

struct ArchivePlayer {
    uint32_t array = 0;
    std::vector<Category> players;
    std::vector<Slot> slots;
};

// Guest thread only.
std::vector<Archive> g_archives;
std::vector<ArchivePlayer> g_archivePlayers;

// The archive with as many players as the guest's archive player holds.
void Bind(ArchivePlayer& player, uint32_t array, uint32_t count) {
    player.array = array;
    player.players.clear();
    for (const Archive& archive : g_archives) {
        if (archive.players.size() == count) { player.players = archive.players; break; }
    }
    player.slots.assign(player.players.size(), {});
    std::array<unsigned, kCategories> counts{};
    for (const Category category : player.players) ++counts[static_cast<size_t>(category)];
    RT_LOGF(RT_TAG_AUDIO, "audio: %u sound players at 0x%08X: %u music, %u effects, %u ui, %u voices\n", count, array,
            counts[0], counts[1], counts[2], counts[3]);
}
} // namespace

void SetEnabled(bool enabled) noexcept { g_enabled.store(enabled); }
void SetMusicVolume(float volume) noexcept { SetCategory(Category::Music, volume); }
void SetSoundEffectsVolume(float volume) noexcept { SetCategory(Category::Effects, volume); }
void SetUiVolume(float volume) noexcept { SetCategory(Category::Ui, volume); }
void SetVoicesVolume(float volume) noexcept { SetCategory(Category::Voices, volume); }
bool IsExternalMediaPlaying() noexcept { return false; }
bool IsMediaControlAvailable() noexcept { return false; }
bool IsMediaControlInitializationComplete() noexcept { return true; }

void TickGuest() noexcept {
    static bool touched = false; // some player volume was scaled in this run
    std::array<float, kCategories> gain{};
    bool scaling = false;
    for (size_t i = 0; i < kCategories; ++i) {
        gain[i] = g_volume[i].load(std::memory_order_relaxed);
        scaling = scaling || gain[i] != 1.0f;
    }
    if (!scaling && !touched) return;

    using Clock = std::chrono::steady_clock;
    static Clock::time_point next{};
    const auto now = Clock::now();
    if (now < next) return;
    next = now + std::chrono::milliseconds(4); // the sound thread updates its sounds every few milliseconds

    static const SoundPlayers::Layout layout = SoundPlayers::CurrentLayout();
    static const std::vector<uint32_t> addresses = SoundPlayers::ArchivePlayers();
    if (g_archives.empty()) {
        for (const char* path : SoundPlayers::kArchives) g_archives.push_back(ReadArchive(path));
        g_archivePlayers.resize(addresses.size());
    }
    size_t index = 0;
    for (const uint32_t address : addresses) {
        ArchivePlayer& player = g_archivePlayers[index++];
        uint32_t count = 0, array = 0;
        if (!Memory::TryRead32(address + layout.playerCount, count) ||
            !Memory::TryRead32(address + layout.playerArray, array) || count == 0 || count > 4096 ||
            !Memory::Contains(array, count * layout.playerSize)) {
            player.array = 0;
            continue;
        }
        if (player.array != array) Bind(player, array, count);
        for (size_t i = 0; i < player.slots.size(); ++i) {
            const uint32_t field = array + static_cast<uint32_t>(i) * layout.playerSize + layout.playerVolume;
            Slot& slot = player.slots[i];
            uint32_t current = 0;
            if (!Memory::TryRead32(field, current)) continue;
            if (!slot.active || current != slot.written) slot.base = current;
            const float volume = std::bit_cast<float>(slot.base) * gain[static_cast<size_t>(player.players[i])];
            slot.written = std::bit_cast<uint32_t>(volume);
            slot.active = true;
            if (slot.written != current) Memory::TryWrite32(field, slot.written);
        }
        touched = true;
    }
}

// nw4r::snd::SoundPlayer::SetVolume is not bound (the function has no copy of its own in these games).
void SetSoundPlayerVolume(uint32_t, float) {}
} // namespace MusicAttenuation
