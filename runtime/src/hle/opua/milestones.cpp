// OPUA boot milestones and once-per-second status, read by tools/status.mjs (RIPEAF main.dol addresses).
// "[opua] milestone <name>" lines, one per name per run. Each marker sits in an HLE whose first call proves it:
//   main        first GXInit (801A1CD0): only the ALSystemGC graphics init 802866B0 calls it (802867AC, 80286924),
//               and that runs under main 802879DC (called by __start at 800041A0) /*uc2:803fe22c*/
//   first-draw  first GXBegin (801A4D90)
//   frame       first GXCopyDisp (801A5960; the frame loop 80287298 calls it at 80287480)
//   disc-read   first DVDReadPrio (80190650) / DVDReadAsyncPrio (80190568) served from the disc root
// "[opua] status t=<s> copies=<n> (+<per second>) proj=<ptr> ready=<n> task=<ptr>" every second after "main":
//   proj  = the Project object *(0x8044A058) (r13-0x69E8; allocated 0x48 bytes from "project.cpp" and stored at
//           the start of 800434D0)                                                       /*uc2: ProjProcess *(80697790)*/
//   ready = Project+0xC, set to 1 by 800434D0 at 80043718 once main_idx_all.bin and the base data are loaded
//   task  = the task the fiber scheduler 80263580 runs now, *(0x8044ADC8) (r13-0x5C78)
//   UC2 also printed the ALTask state id (task+0x64) and an ALPadWii button gate byte (uc2 r13-0x68b9); OPUA's
//   counterparts are not identified, so they are not printed.
// "[opua] dvd read <path> off=<o> len=<n>" the first time each disc file is read.
// Switch: OPUA_HLE_STATUS=0 stops the status thread; the milestone lines stay (opua_hle_switch.h).
#include "hle/opua/milestones.h"
#include "hle/opua/opua_hle_switch.h"

#include "memory.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <set>
#include <string>
#include <thread>

extern "C" bool g_opuaTraceNative = false;

namespace {
std::atomic<uint64_t> g_copyDisp{0};

// Native-call site histogram (racy by design: diagnostics only).
constexpr uint32_t kSites = 4096;
uint32_t g_siteLr[kSites];
uint32_t g_siteHits[kSites];

void PrintHotSites() {
    uint32_t lr[kSites], hits[kSites];
    for (uint32_t i = 0; i < kSites; ++i) { lr[i] = g_siteLr[i]; hits[i] = g_siteHits[i]; g_siteHits[i] = 0; }
    for (int k = 0; k < 5; ++k) {
        uint32_t best = 0;
        for (uint32_t i = 1; i < kSites; ++i) if (hits[i] > hits[best]) best = i;
        if (hits[best] == 0) break;
        std::fprintf(stderr, "[opua]   native site lr=0x%08X calls=%u\n", lr[best], hits[best]);
        hits[best] = 0;
    }
}

uint32_t TryRead32(uint32_t address) {
    try {
        return Memory::Read32(address);
    } catch (...) {
        return 0xFFFFFFFFu;
    }
}

void StatusThread() {
    const auto start = std::chrono::steady_clock::now();
    uint64_t lastCopies = 0;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const auto t = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start);
        const uint64_t copies = g_copyDisp.load(std::memory_order_relaxed);
        const uint32_t proj = TryRead32(MKW_GADDR(8044A058));  // r13-0x69E8: Project /*uc2:80697790*/
        const uint32_t ready = (proj >= 0x80000000u && proj < 0x81800000u) ? TryRead32(proj + 0xCu) : 0xFFFFFFFFu;
        const uint32_t task = TryRead32(MKW_GADDR(8044ADC8));  // r13-0x5C78: task of the fiber scheduler 80263580
        std::fprintf(stderr, "[opua] status t=%llds copies=%llu (+%llu) proj=0x%08X ready=%u task=0x%08X\n",
                     static_cast<long long>(t.count()), static_cast<unsigned long long>(copies),
                     static_cast<unsigned long long>(copies - lastCopies), proj, ready, task);
        std::fflush(stderr);
        lastCopies = copies;
        if (g_opuaTraceNative) PrintHotSites();
    }
}
} // namespace

static void StartStatusOnce() {
    static std::atomic<bool> started{false};
    if (started.exchange(true)) return;
    const char* trace = std::getenv("OPUA_TRACE_NATIVE");
    g_opuaTraceNative = trace && trace[0] == '1';
    if (OpuaHleEnabled("OPUA_HLE_STATUS")) std::thread(StatusThread).detach();
}

extern "C" void OpuaMilestone(const char* name) {
    static std::mutex mutex;
    static std::set<std::string> seen;
    std::lock_guard<std::mutex> lock(mutex);
    if (!seen.insert(name).second) return;
    std::fprintf(stderr, "[opua] milestone %s\n", name);
    std::fflush(stderr);
    if (std::string(name) == "main") StartStatusOnce();
}

namespace {
// OPUA_TRACE_NATIVE=1 arms the native-hit table and the status line at process start, so a hang before the first
// GXInit (the "main" milestone) still prints the hottest native call sites once a second.
const bool g_traceFromBoot = [] {
    const char* trace = std::getenv("OPUA_TRACE_NATIVE");
    if (trace && trace[0] == '1') StartStatusOnce();
    return true;
}();
} // namespace

extern "C" void OpuaNativeHit(uint32_t lr) {
    const uint32_t i = (lr >> 2) & (kSites - 1);
    g_siteLr[i] = lr;
    ++g_siteHits[i];
}

extern "C" void OpuaCountCopyDisp() { g_copyDisp.fetch_add(1, std::memory_order_relaxed); }

extern "C" void OpuaTraceDvdRead(const char* path, uint32_t offset, uint32_t length) {
    static std::mutex mutex;
    static std::set<std::string> seen;
    std::lock_guard<std::mutex> lock(mutex);
    if (!seen.insert(path ? path : "?").second) return;
    std::fprintf(stderr, "[opua] dvd read %s off=0x%X len=0x%X\n", path ? path : "?", offset, length);
    std::fflush(stderr);
}
