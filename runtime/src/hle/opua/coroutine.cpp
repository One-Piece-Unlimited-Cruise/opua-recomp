// OPUA engine fibers (ALFiberGC) on host fibers.
//
// The engine runs cooperative fibers that share one guest stack region and copy their stack image in and out
// (all addresses are RIPEAF main.dol, Ghidra project opua; r13 = 0x80450A40):
//   801F16C8  set the shared stack top r13-0x5F54 (0x8044AAEC) = buf + size; main 802879DC passes a 0x8000-byte
//             stack buffer (80287A14-80287A24)                                                /*uc2:8034FFB8*/
//   801F168C  init(ALFiberGC*): r13-0x5F58 = the ALFiberGC, calls its vtable slot 3, then sets the yield pointer
//             r13-0x5F4C (0x8044AAF4) = 80263EF0 (outside any fiber a yield runs that, not the switch);
//             ALSystem::InitApplication 80287694 calls it at 80287738 with the ALFiberGC at r13-0x5AE4
//             (vtable 8039C3D8: slot 2 = Create 8027C068, slot 3 = 8027C054)
//   8027C054  ALFiberGC slot 3: r13-0x5F44 (0x8044AAFC) = 8027BEE8, the switch                 /*uc2:r13-0x4E04*/
//   801F166C  create(entry, arg) = ALFiberGC::Create 8027C068 through r13-0x5F58: new ALFiber (0x14 bytes, vtable
//             8039C3F0; +0 done byte, +8 buffer, +0xC capacity, +0x10 size), copies the 0xE8-byte first-frame
//             template 8035BA10 (all zero except +0xE4 = 801F1644), sets frame+0 = arg (r3) and frame+0xE0 = entry,
//             copies the frame into the buffer, size = 0xE8, clears the done byte (8027C14C)    /*uc2:803EDD14*/
//   801F16D8  resume(fiber): r13-0x5F40 = r13-0x5F4C, r13-0x5F4C = r13-0x5F44 (the switch), r13-0x5F48
//             (0x8044AAF8) = fiber, r13-0x5F50 (0x8044AAF0) = top - size, copies the image to top - size and calls
//             through r13-0x5F4C (801F1730). When the fiber yields it copies [r13-0x5F50, top) back into the
//             fiber's buffer and restores r13-0x5F4C from r13-0x5F40                             /*uc2:8034FFC8*/
//   801F1644  finish: *(u8*)*(r13-0x5F48) = 1, then yield through r13-0x5F4C forever           /*uc2:8034FF34*/
//   8027BEE8  THE SWITCH (reached only by bctrl through r13-0x5F4C): stwu a 0xE8 frame on the current stack
//             {+0 r3, +4..+0x48 r14-r31, +0x4C CR, +0x50..+0xD8 f14-f31 (stfd), +0xE0 PC = LR, +0xE4 LR}, swap r1
//             with r13-0x5F50, restore the other side's frame (r0 = +0xE0, r11 = CR) and bctr to +0xE0.
//             No r2, r13, XER or FPSCR is saved (UC2's 0x1A0 frame had them)                     /*uc2:803EDA74*/
// The scheduler 80263580 (called from the frame loop 80287298 at 80287640) resumes the fiber of each task
// (8023A900: resume task+0x34, delete it at 8023A92C once its done byte is set) or creates a runner fiber
// (entry 8026341C, arg 0) for the next task.
// Translated C++ cannot jump into the middle of a function, so only the switch is native: each fiber is a host
// fiber with its own CpuContext. The game still copies the guest stack bytes exactly as on hardware, so guest
// stack memory above r1 is preserved; the register state lives in the host fiber instead of the 0xE8 frame. A
// yielding fiber leaves a marker frame {+0 token, +0xE0 'OPCO'} where the real switch would have left its frame
// (a first frame always has a code address at +0xE0), and that frame travels with the stack image; resume finds
// the host fiber again from it. A fiber that yields with its done byte set (the finish stub) is never resumed
// again (8023A900 deletes it), so its host fiber is destroyed once the resumer has control back.
// Switch: OPUA_HLE_COROUTINE=0 runs the translated switch instead (opua_hle_switch.h). Vault: entities/main-dol-layout.
#include "hle_stubs.h"
#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "ppc_runtime.h"
#include "fiber_manager.h"
#include "host_context.h"
#include "runtime_log.h"
#include "hle/opua/opua_hle_switch.h"

#include <cstdlib>
#include <memory>
#include <vector>

namespace {

const uint32_t kSwitchAddr = MKW_GADDR(8027BEE8);        /*uc2:803EDA74*/
const uint32_t kSwapFramePtrAddr = MKW_GADDR(8044AAF0);  // r13-0x5F50: frame pointer of the switched-out side /*uc2:80698590*/
const uint32_t kCurrentFiberAddr = MKW_GADDR(8044AAF8);  // r13-0x5F48: ALFiber being resumed (done byte at +0)
constexpr uint32_t kFrameSize = 0xE8u;               /*uc2:0x1A0*/
constexpr uint32_t kFramePc = 0xE0u;                 // PC slot of the switch frame
constexpr uint32_t kFrameLr = 0xE4u;                 // LR slot of the switch frame
constexpr uint32_t kMarker = 0x4F50434Fu;            // 'OPCO' at frame+0xE0 (where the real frame keeps the PC)
constexpr std::size_t kCoroutineHostStack = 1u << 20;

struct Coroutine {
    uint32_t token = 0;
    void* fiber = nullptr;
    void* resumer = nullptr;
    uint32_t entryPc = 0;
    uint32_t finishPc = 0;
    bool finished = false;
    CpuContext ctx{};
};

std::vector<std::unique_ptr<Coroutine>> g_coroutines;  // index = token - 1
Coroutine* g_running = nullptr;                         // coroutine whose fiber runs now (nullptr: none)

void SwitchKeepingCpuContext(void* target) {
    CpuContext* const ambient = TryGetCpuContext();
    const uint32_t fpControl = MkwGetHostFpControl();
    HostContext::Switch(target);
    g_currentCpuContext = ambient;
    if (ambient) {
        MkwApplyHostNiMode(ambient->fpscr);
    } else {
        MkwRestoreHostMxcsr(fpControl);
    }
}

void CoroutineMain(void* arg) {
    auto* co = static_cast<Coroutine*>(arg);
    {
        CpuContextScope scope(&co->ctx);
        InvokeIndirectCpu(co->entryPc, &co->ctx);
        // The entry returned through the LR of the first frame: 801F1644 marks the fiber done and yields forever,
        // so this call never returns.
        InvokeIndirectCpu(co->finishPc, &co->ctx);
    }
    RT_LOG(RT_TAG_OS) << "[opua] fiber " << co->token << " finish stub returned" << std::endl;
    std::abort();
}

// The first frame ALFiberGC::Create (8027C068) builds, in the layout the switch 8027BEE8 restores.
Coroutine* CreateFromFirstFrame(uint32_t frame, const CpuContext& caller) {
    auto co = std::make_unique<Coroutine>();
    co->token = static_cast<uint32_t>(g_coroutines.size() + 1);
    co->ctx = caller;  // r2, r13, XER, FPSCR, GQRs, HIDs, MSR as the scheduler has them (the switch keeps them)
    CpuContext& c = co->ctx;
    c.gpr[3] = Memory::Read32(frame + 0x00);
    for (int r = 14; r <= 31; ++r) c.gpr[r] = Memory::Read32(frame + 0x04 + 4u * static_cast<uint32_t>(r - 14));
    c.cr = Memory::Read32(frame + 0x4C);
    c.gpr[11] = c.cr;
    for (int f = 14; f <= 31; ++f) {
        const uint32_t at = frame + 0x50 + 8u * static_cast<uint32_t>(f - 14);
        c.fpr[f].raw = (static_cast<uint64_t>(Memory::Read32(at)) << 32) | Memory::Read32(at + 4);
    }
    co->entryPc = Memory::Read32(frame + kFramePc);
    co->finishPc = Memory::Read32(frame + kFrameLr);
    c.gpr[0] = co->entryPc;
    c.ctr = co->entryPc;
    c.lr = co->finishPc;
    c.gpr[1] = frame + kFrameSize;
    co->fiber = HostContext::Create(kCoroutineHostStack, CoroutineMain, co.get());
    if (!co->fiber) {
        RT_LOG(RT_TAG_OS) << "[opua] fiber creation failed" << std::endl;
        std::abort();
    }
    RT_LOG(RT_TAG_OS) << "[opua] fiber " << co->token << " created: entry 0x" << std::hex << co->entryPc
                      << " arg 0x" << c.gpr[3] << " stack 0x" << c.gpr[1] << std::dec << std::endl;
    g_coroutines.push_back(std::move(co));
    return g_coroutines.back().get();
}

bool Enabled() {
    static const bool enabled = OpuaHleEnabled("OPUA_HLE_COROUTINE");
    return enabled;
}

} // namespace

extern "C" void OpuaFiberSwitch(CpuContext* ctx) {
    if (!Enabled()) {
        GuestFunctions::BaseTranslation(kSwitchAddr)(ctx);
        return;
    }
    if (g_running) {
        // Yield: leave the marker frame where the real switch would put its 0xE8 frame, publish it in r13-0x5F50
        // (resume copies [frame, top) into the fiber's buffer) and go back to whoever resumed us.
        Coroutine* co = g_running;
        const uint32_t frame = ctx->gpr[1] - kFrameSize;
        Memory::Write32(frame + 0x00, co->token);
        Memory::Write32(frame + kFramePc, kMarker);
        Memory::Write32(kSwapFramePtrAddr, frame);
        const uint32_t fiberObj = Memory::Read32(kCurrentFiberAddr);
        co->finished = fiberObj != 0 && Memory::Read8(fiberObj) != 0;  // the finish stub 801F1644 set it
        void* back = co->resumer;
        g_running = nullptr;
        Fiber::GuestFiberManager::ExchangeCurrentThreadHostFiber(back);
        SwitchKeepingCpuContext(back);
        return;  // resumed: guest stack image is back in place, registers never left this fiber
    }

    // Resume: r13-0x5F50 points at the frame of the fiber to switch in.
    const uint32_t frame = Memory::Read32(kSwapFramePtrAddr);
    Coroutine* co = nullptr;
    if (Memory::Read32(frame + kFramePc) == kMarker) {
        const uint32_t token = Memory::Read32(frame + 0x00);
        if (token != 0 && token <= g_coroutines.size()) co = g_coroutines[token - 1].get();
        if (co && co->finished) {
            // A finished fiber resumed again would only run the finish stub's yield: leave its frame as it is.
            return;
        }
    }
    if (!co) co = CreateFromFirstFrame(frame, *ctx);

    co->resumer = HostContext::Current();
    g_running = co;
    Fiber::GuestFiberManager::ExchangeCurrentThreadHostFiber(co->fiber);
    SwitchKeepingCpuContext(co->fiber);
    // The fiber yielded (it set r13-0x5F50 and g_running = nullptr); resume continues at 801F1734.
    if (co->finished && co->fiber) {
        HostContext::Destroy(co->fiber);
        co->fiber = nullptr;
    }
}
REGISTER_NATIVE_REPLACEMENT_AS(0x8027BEE8, OpuaFiberSwitch, "OpuaFiberSwitch");
