// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include "core/hle/kernel/wait_trace.h"

#ifdef CITRA_ENABLE_TRACE_MARKERS

#include <atomic>
#include <bit>
#include <cstdio>
#include <deque>
#include <iterator>
#include <map>
#include <vector>
#include <fmt/format.h>
#include "common/hitch_tracker.h"
#include "common/logging/log.h"
#include "core/arm/arm_interface.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/process.h"
#include "core/hle/kernel/thread.h"
#include "core/memory.h"

namespace Kernel::WaitTrace {

namespace {

struct State {
    std::atomic<bool> active{false};
    u32 vblanks_left{};
    u32 vblank{};
    s64 vblank_ticks{};
    std::string dir;
    std::string text;
};

State& GetState() {
    static State state;
    return state;
}

/// Trace points (see ArmPoints)
struct PointState {
    std::atomic<bool> armed{false};
    bool with_waits{};
    std::string dir;
    std::map<VAddr, u32> originals;
    std::deque<std::string> lines;
    u64 dropped{};
    u32 vblank{};
    s64 vblank_ticks{};
};

PointState& GetPointState() {
    static PointState state;
    return state;
}

/// Whether the instruction before `address` calls (ARM: BL, BLX with an immediate or a register)
bool FollowsCall(Memory::MemorySystem& memory, const Kernel::Process& process, VAddr address) {
    if ((address & 1) != 0) {
        // Thumb: a return address with its bit set is taken as it is
        return true;
    }
    const u32 insn = memory.Read32(process, address - 4);
    return (insn & 0x0F000000) == 0x0B000000 || (insn & 0xFE000000) == 0xFA000000 ||
           (insn & 0x0FFFFFF0) == 0x012FFF30;
}

void DumpCode(Core::System& system, const std::string& dir) {
    auto process = system.Kernel().GetCurrentProcess();
    if (!process || !process->codeset) {
        return;
    }
    const Kernel::CodeSet& codeset = *process->codeset;
    constexpr const char* names[3] = {"text", "rodata", "data"};
    for (u32 i = 0; i < 3; i++) {
        const Kernel::CodeSet::Segment& segment = codeset.segments[i];
        if (segment.size == 0) {
            continue;
        }
        std::vector<u8> bytes(segment.size);
        system.Memory().ReadBlock(*process, segment.addr, bytes.data(), bytes.size());
        const std::string path = fmt::format("{}/code-{:016X}-{}-{:08X}.bin", dir,
                                             codeset.program_id, names[i], segment.addr);
        if (std::FILE* const file = std::fopen(path.c_str(), "wb")) {
            std::fwrite(bytes.data(), 1, bytes.size(), file);
            std::fclose(file);
        }
    }
    LOG_INFO(Kernel, "Wait trace: the code of {:016X} written to {}", codeset.program_id, dir);
}

void Finish() {
    State& state = GetState();
    state.active.store(false, std::memory_order_relaxed);
    const std::string path = state.dir + "/wait-trace.txt";
    if (std::FILE* const file = std::fopen(path.c_str(), "w")) {
        std::fwrite(state.text.data(), 1, state.text.size(), file);
        std::fclose(file);
    }
    LOG_INFO(Kernel, "Wait trace written to {} ({} bytes)", path, state.text.size());
    state.text.clear();
    state.text.shrink_to_fit();
}

} // Anonymous namespace

void Start(Core::System& system, u32 vblanks, const std::string& dir) {
    State& state = GetState();
    if (state.active.load(std::memory_order_relaxed) || vblanks == 0) {
        return;
    }
    state.dir = dir;
    state.text.clear();
    state.vblanks_left = vblanks;
    state.vblank = 0;
    state.vblank_ticks = system.CoreTiming().GetGlobalTicks();
    DumpCode(system, dir);
    auto process = system.Kernel().GetCurrentProcess();
    if (process && process->codeset) {
        const auto& text = process->codeset->CodeSegment();
        state.text += fmt::format("# title {:016X}, text {:08X}+{:X}; columns: VBlank, ms into "
                                  "it, game frame, thread, priority, kind, details, pc, lr, "
                                  "return addresses on the stack\n",
                                  process->codeset->program_id, text.addr, text.size);
    }
    state.active.store(true, std::memory_order_relaxed);
    LOG_INFO(Kernel, "Wait trace of {} VBlanks started", vblanks);
}

bool Active() {
    const PointState& points = GetPointState();
    return GetState().active.load(std::memory_order_relaxed) ||
           (points.with_waits && points.armed.load(std::memory_order_relaxed));
}

void NoteVBlank(Core::System& system) {
    PointState& points = GetPointState();
    if (points.armed.load(std::memory_order_relaxed)) {
        points.vblank++;
        points.vblank_ticks = system.CoreTiming().GetGlobalTicks();
    }
    State& state = GetState();
    if (!state.active.load(std::memory_order_relaxed)) {
        return;
    }
    state.vblank++;
    state.vblank_ticks = system.CoreTiming().GetGlobalTicks();
    if (--state.vblanks_left == 0) {
        Finish();
    }
}

namespace {

/// One line: the thread running now, `kind` and `details`, with its registers and callers.
/// Empty when no thread of a game runs, unless `without_thread`: then a line with the times only
/// (an entry from a timed event, when the processor may be idle).
std::string FormatEntry(Core::System& system, const char* kind, const std::string& details,
                        u32 vblank, s64 vblank_ticks, bool with_total,
                        bool without_thread = false) {
    auto& kernel = system.Kernel();
    const auto process = kernel.GetCurrentProcess();
    const Kernel::Thread* const thread = kernel.GetCurrentThreadManager().GetCurrentThread();
    if (without_thread && (!process || !process->codeset || !thread)) {
        const s64 at = system.CoreTiming().GetGlobalTicks();
        constexpr double per_ms = BASE_CLOCK_RATE_ARM11 / 1000.0;
        return fmt::format("v{} {:.3f} T{:.3f} f{} th0 pr0 {} {} pc=0 lr=0 sp=0 st= r=0\n", vblank,
                           static_cast<double>(at - vblank_ticks) / per_ms,
                           static_cast<double>(at) / per_ms, Common::Hitches::CurrentGameFrame(),
                           kind, details);
    }
    if (!process || !process->codeset || !thread) {
        return {};
    }
    auto& core = system.GetRunningCore();
    auto& memory = system.Memory();
    const auto& text = process->codeset->CodeSegment();
    const u32 sp = core.GetReg(13);
    std::string chain;
    u32 found = 0;
    for (u32 i = 0; i < 512 && found < 10; i++) {
        const VAddr at = sp + i * 4;
        if (!memory.IsValidVirtualAddress(*process, at)) {
            break;
        }
        const u32 value = memory.Read32(*process, at);
        if (value < text.addr + 4 || value >= text.addr + text.size) {
            continue;
        }
        if (FollowsCall(memory, *process, value)) {
            fmt::format_to(std::back_inserter(chain), " {:08X}", value);
            found++;
        }
    }
    const s64 now = system.CoreTiming().GetGlobalTicks();
    constexpr double ticks_per_ms = BASE_CLOCK_RATE_ARM11 / 1000.0;
    std::string regs;
    for (int i = 0; i < 8; i++) {
        fmt::format_to(std::back_inserter(regs), "{}{:08X}", i == 0 ? "" : ",", core.GetReg(i));
    }
    std::string line = fmt::format("v{} {:.3f} ", vblank,
                                   static_cast<double>(now - vblank_ticks) / ticks_per_ms);
    if (with_total) {
        fmt::format_to(std::back_inserter(line), "T{:.3f} ",
                       static_cast<double>(now) / ticks_per_ms);
    }
    fmt::format_to(std::back_inserter(line),
                   "f{} th{} pr{} {} {} pc={:08X} lr={:08X} sp={:08X} st={} r={}\n",
                   Common::Hitches::CurrentGameFrame(), thread->GetThreadId(),
                   thread->GetPriority(), kind, details, core.GetPC(), core.GetReg(14), sp, chain,
                   regs);
    return line;
}

/// The most lines kept (the latest)
constexpr std::size_t MAX_POINT_LINES = 400000;

constexpr u32 POINT_SVC = 0xEF0000FE;

void AddPointLine(std::string line) {
    PointState& state = GetPointState();
    if (line.empty()) {
        return;
    }
    if (state.lines.size() >= MAX_POINT_LINES) {
        state.lines.pop_front();
        state.dropped++;
    }
    state.lines.push_back(std::move(line));
}

u32 RotateRight(u32 value, u32 amount) {
    amount &= 31;
    return amount == 0 ? value : (value >> amount) | (value << (32 - amount));
}

/// Whether the kernel can carry out `insn` for a trace point: nop, push (not of sp), mov of an
/// immediate or a register (not to pc, no flags), and ldr/str/ldrb/strb with an immediate
/// offset and no write-back (not to pc); always executed
bool CanCarryOut(u32 insn) {
    if (insn == 0xE320F000) {
        return true;
    }
    if ((insn >> 28) != 0xE) {
        return false;
    }
    const u32 rd = (insn >> 12) & 0xF;
    if ((insn & 0x0F200000) == 0x05000000) {
        return rd != 15 || (insn & (1u << 20)) == 0;
    }
    if ((insn & 0x0FFF0000) == 0x092D0000) {
        return (insn & (1u << 13)) == 0 && (insn & 0xFFFF) != 0;
    }
    if ((insn & 0x0FEF0000) == 0x03A00000 || (insn & 0x0FEF0FF0) == 0x01A00000) {
        return rd != 15;
    }
    return false;
}

void CarryOut(u32 insn, VAddr at, Core::ARM_Interface& core, Memory::MemorySystem& memory,
              const Kernel::Process& process) {
    if (insn == 0xE320F000) {
        return;
    }
    const auto reg = [&](u32 n) { return n == 15 ? at + 8 : core.GetReg(static_cast<int>(n)); };
    const u32 rd = (insn >> 12) & 0xF;
    if ((insn & 0x0F200000) == 0x05000000) {
        const u32 offset = insn & 0xFFF;
        const u32 base = reg((insn >> 16) & 0xF);
        const VAddr address = (insn & (1u << 23)) ? base + offset : base - offset;
        const bool byte = (insn & (1u << 22)) != 0;
        if (insn & (1u << 20)) {
            core.SetReg(static_cast<int>(rd), byte ? memory.Read8(process, address)
                                                   : memory.Read32(process, address));
        } else if (byte) {
            memory.Write8(process, address, static_cast<u8>(reg(rd)));
        } else {
            memory.Write32(process, address, reg(rd));
        }
        return;
    }
    if ((insn & 0x0FFF0000) == 0x092D0000) {
        const u32 list = insn & 0xFFFF;
        u32 sp = core.GetReg(13) - 4 * static_cast<u32>(std::popcount(list));
        core.SetReg(13, sp);
        for (u32 n = 0; n < 16; n++) {
            if (list & (1u << n)) {
                memory.Write32(process, sp, reg(n));
                sp += 4;
            }
        }
        return;
    }
    if ((insn & 0x0FEF0000) == 0x03A00000) {
        core.SetReg(static_cast<int>(rd), RotateRight(insn & 0xFF, ((insn >> 8) & 0xF) * 2));
        return;
    }
    core.SetReg(static_cast<int>(rd), reg(insn & 0xF));
}

void InvalidateWord(Core::System& system, VAddr address) {
    for (u32 core = 0; core < system.GetNumCores(); core++) {
        system.GetCore(core).InvalidateCacheRange(address, 4);
    }
}

} // Anonymous namespace

void Record(Core::System& system, const char* kind, const std::string& details) {
    State& state = GetState();
    if (state.active.load(std::memory_order_relaxed)) {
        state.text += FormatEntry(system, kind, details, state.vblank, state.vblank_ticks, false);
    }
    PointState& points = GetPointState();
    if (points.armed.load(std::memory_order_relaxed) && points.with_waits) {
        AddPointLine(FormatEntry(system, kind, details, points.vblank, points.vblank_ticks, true));
    }
}

void ArmPoints(Core::System& system, const std::vector<VAddr>& addresses, bool with_waits,
               const std::string& dir) {
    PointState& state = GetPointState();
    if (state.armed.load(std::memory_order_relaxed)) {
        DisarmPoints(system);
    }
    const auto process = system.Kernel().GetCurrentProcess();
    if (!process) {
        return;
    }
    auto& memory = system.Memory();
    state.dir = dir;
    state.with_waits = with_waits;
    state.lines.clear();
    state.dropped = 0;
    state.vblank = 0;
    state.vblank_ticks = system.CoreTiming().GetGlobalTicks();
    state.originals.clear();
    for (const VAddr address : addresses) {
        if ((address & 3) != 0 || !memory.IsValidVirtualAddress(*process, address)) {
            LOG_WARNING(Kernel, "Trace point {:08X}: not an address of the game's code", address);
            continue;
        }
        const u32 insn = memory.Read32(*process, address);
        if (!CanCarryOut(insn)) {
            LOG_WARNING(Kernel, "Trace point {:08X}: {:08X} is not an instruction it can carry out",
                        address, insn);
            continue;
        }
        state.originals[address] = insn;
        memory.Write32(*process, address, POINT_SVC);
        InvalidateWord(system, address);
        LOG_INFO(Kernel, "Trace point {:08X} ({:08X})", address, insn);
    }
    state.armed.store(!state.originals.empty(), std::memory_order_relaxed);
}

void DisarmPoints(Core::System& system) {
    PointState& state = GetPointState();
    if (!state.armed.load(std::memory_order_relaxed)) {
        return;
    }
    state.armed.store(false, std::memory_order_relaxed);
    if (const auto process = system.Kernel().GetCurrentProcess()) {
        auto& memory = system.Memory();
        for (const auto& [address, insn] : state.originals) {
            if (memory.Read32(*process, address) == POINT_SVC) {
                memory.Write32(*process, address, insn);
                InvalidateWord(system, address);
            }
        }
    }
    state.originals.clear();
    const std::string path = state.dir + "/trace-points.txt";
    if (std::FILE* const file = std::fopen(path.c_str(), "w")) {
        const std::string head = fmt::format(
            "# {} lines, {} older ones dropped; columns: VBlank, ms into it, T = ms of emulated "
            "time, game frame, thread, priority, kind, details, pc, lr, sp, return addresses "
            "on the stack, r0-r7\n",
            state.lines.size(), state.dropped);
        std::fwrite(head.data(), 1, head.size(), file);
        for (const std::string& line : state.lines) {
            std::fwrite(line.data(), 1, line.size(), file);
        }
        std::fclose(file);
    }
    LOG_INFO(Kernel, "Trace points out; {} lines written to {}", state.lines.size(), path);
    state.lines.clear();
    state.lines.shrink_to_fit();
}

bool PointsArmed() {
    return GetPointState().armed.load(std::memory_order_relaxed);
}

bool HitPoint(Core::System& system) {
    PointState& state = GetPointState();
    if (!state.armed.load(std::memory_order_relaxed)) {
        return false;
    }
    auto& core = system.GetRunningCore();
    const u32 pc = core.GetPC();
    // (The recompiler has moved the pc past the call; an interpreter may not have)
    auto it = state.originals.find(pc - 4);
    if (it == state.originals.end()) {
        it = state.originals.find(pc);
        if (it == state.originals.end()) {
            return false;
        }
    }
    const auto process = system.Kernel().GetCurrentProcess();
    if (!process) {
        return false;
    }
    AddPointLine(FormatEntry(system, "TP", fmt::format("{:08X}", it->first), state.vblank,
                             state.vblank_ticks, true));
    CarryOut(it->second, it->first, core, system.Memory(), *process);
    return true;
}

void NotePoint(Core::System& system, const char* kind, const std::string& details) {
    PointState& state = GetPointState();
    if (!state.armed.load(std::memory_order_relaxed)) {
        return;
    }
    AddPointLine(FormatEntry(system, kind, details, state.vblank, state.vblank_ticks, true, true));
}

} // namespace Kernel::WaitTrace

#endif
