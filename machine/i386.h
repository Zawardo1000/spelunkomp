// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// An Intel 80386 (386DX): the 32-bit CPU of Seibu's SPI board (Raiden Fighters, 1996: a 386DX at 25 MHz).
//
// An interpreter: Step runs one instruction (or takes an interrupt, or one iteration of a REP string instruction) and
// RunTo runs until `cycles` reaches a time. `cycles` are the CPU's own clocks (the 386DX's CLK2 divided by two), counted
// as the 386DX datasheet's instruction clock table gives them with no wait states (see i386_ops.cpp); the board adds
// its own waits.
//
// What is implemented: the whole 386 integer instruction set with 16 and 32-bit operand and address sizes, real mode
// (the reset state), and protected mode as a game uses it: segment descriptors from the GDT and LDT (base, limit,
// granularity, D/B bit, expand-down, present, read/write checks), far jumps/calls/returns to code segments, interrupts
// and exceptions through the IDT's interrupt and trap gates, IRET, LGDT/LIDT/SGDT/SIDT/LLDT/LTR/SLDT/STR/LMSW/SMSW/
// LAR/LSL/VERR/VERW/ARPL, the control, debug and test registers (stored, not acted on).
//
// What is not: paging (CR0.PG is stored and addresses are not translated), task switching and task gates, call gates,
// virtual 8086 mode, the TSS (LTR keeps the selector and the descriptor), I/O permission checks, alignment checks, the
// x87 (ESC opcodes and WAIT raise #NM, as a 386 without a coprocessor does with CR0.EM set), and every privilege
// check: the CPU is always at ring 0, so interrupts never switch stacks and descriptor privilege fields are ignored.
// Instructions only the 486 and later have (BSWAP, XADD, CMPXCHG, INVD, CPUID...) raise #UD, as the 386 does.
//
// Memory is the bus's own: the board maps physical addresses (the 386DX has a 32-bit bus with 4 GB of address space).
// Where each clock count comes from is said in i386_ops.cpp.
#pragma once

#include <cstdint>
#include <vector>

namespace spelunk {

class Archive;
class I386Program;

// What the 386 is connected to
class I386Bus {
public:
    virtual ~I386Bus() = default;
    // Memory: 32-bit physical addresses. A 16 or 32-bit access is one call (not two or four byte accesses), so a board
    // can map devices at those widths; the defaults make them out of byte accesses, low byte first (little endian).
    virtual uint8_t Read8(uint32_t address) = 0;
    virtual void Write8(uint32_t address, uint8_t value) = 0;
    virtual uint16_t Read16(uint32_t address) {
        return static_cast<uint16_t>(Read8(address) | (Read8(address + 1) << 8));
    }
    virtual uint32_t Read32(uint32_t address) {
        return static_cast<uint32_t>(Read16(address)) | (static_cast<uint32_t>(Read16(address + 2)) << 16);
    }
    virtual void Write16(uint32_t address, uint16_t value) {
        Write8(address, static_cast<uint8_t>(value));
        Write8(address + 1, static_cast<uint8_t>(value >> 8));
    }
    virtual void Write32(uint32_t address, uint32_t value) {
        Write16(address, static_cast<uint16_t>(value));
        Write16(address + 2, static_cast<uint16_t>(value >> 16));
    }
    // The IN and OUT instructions (I/O space: 16-bit port numbers; a read of nothing gives all ones)
    virtual uint8_t In8(uint16_t) {
        return 0xFF;
    }
    virtual uint16_t In16(uint16_t) {
        return 0xFFFF;
    }
    virtual uint32_t In32(uint16_t) {
        return 0xFFFFFFFFu;
    }
    virtual void Out8(uint16_t, uint8_t) {}
    virtual void Out16(uint16_t, uint16_t) {}
    virtual void Out32(uint16_t, uint32_t) {}
    // The interrupt acknowledge cycle of the INTR line: the vector the interrupt controller puts on the bus
    virtual uint8_t IrqAcknowledge() {
        return 0;
    }
};

class I386 {
public:
    explicit I386(I386Bus &bus);

    // The chip's reset: real mode, CS:IP = F000:FFF0 with the code segment's base at FFFF0000 as the 386 starts (the
    // first fetch is at FFFFFFF0; the first far jump gives CS a normal base), interrupts masked, EDX = the component
    // identifier (0300h plus the stepping)
    void Reset();

    // CPU clocks run so far
    uint64_t cycles = 0;
    // Interrupts and exceptions delivered so far (for tests)
    uint32_t deliveries = 0;
    // Runs whole instructions until `cycles` is at least `until`. While halted time just passes (one clock a step)
    // until an interrupt ends the wait.
    void RunTo(uint64_t until);
    // One instruction, or one interrupt taken, or one iteration of a REP string instruction, or one halted clock;
    // the CPU clocks it took
    unsigned Step();

    // The interrupt lines: line 0 is INTR (level: the CPU takes the interrupt while the line is high and IF is set,
    // asking the bus for the vector), line 1 is NMI (a rising edge makes one request; vector 2)
    void SetIrq(int line, bool on);

    void Serialize(Archive &ar);

    // Hooks (for a game's training features): `fn` is called just before the instruction at the linear address
    // `eip` (the code of a game here is flat: segment bases 0) runs, with the CPU as it is then (registers can be read
    // and changed). Not part of the saved state: whoever makes the board puts them again. Not for a REP string
    // instruction (it would be called at each iteration). With none set, a step costs nothing more.
    using Hook = void (*)(I386 &cpu, void *context);
    void SetHook(uint32_t eip, Hook fn, void *context);
    void ClearHooks();

    bool Halted() const {
        return m_s.halted != 0;
    }
    // The CPU stopped for good: a fault while taking a double fault (the shutdown cycle; the board's reset logic
    // decides what that does, here only Reset ends it)
    bool ShutDown() const {
        return m_s.shutdown != 0;
    }

    // ---- for tests and debugging ----
    enum Reg32 { EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI };    // (the encoding's order)
    enum SegReg { ES, CS, SS, DS, FS, GS };
    uint32_t Reg(int r) const {
        return m_s.r[r];
    }
    void SetReg(int r, uint32_t value) {
        m_s.r[r] = value;
    }
    uint32_t Eip() const {
        return m_s.eip;
    }
    void SetEip(uint32_t value) {
        m_s.eip = value;
    }
    uint32_t Eflags() const {
        return m_s.eflags;
    }
    // Sets all of the flags register (bit 1 stays set, the bits the 386 does not have stay clear)
    void SetEflags(uint32_t value) {
        m_s.eflags = (value & kFlagsKept) | 2;
    }
    uint16_t Sel(int s) const {
        return m_s.seg[s].sel;
    }
    // A segment register as a real-mode load makes it (base = selector * 16, the limit and attributes kept) or, in
    // protected mode, as the descriptor says (faults throw nothing here: a bad selector gives a null segment)
    void SetSegRealMode(int s, uint16_t sel);
    uint32_t SegBase(int s) const {
        return m_s.seg[s].base;
    }
    uint32_t SegLimit(int s) const {
        return m_s.seg[s].limit;
    }
    uint32_t Cr(int n) const {
        return m_s.cr[n];
    }
    void SetCr(int n, uint32_t value) {
        m_s.cr[n] = value;
    }
    uint32_t Dr(int n) const {
        return m_s.dr[n];
    }
    void SetDr(int n, uint32_t value) {
        m_s.dr[n] = value;
    }
    uint32_t GdtBase() const {
        return m_s.gdtr.base;
    }
    uint32_t IdtBase() const {
        return m_s.idtr.base;
    }
    bool Protected() const {
        return (m_s.cr[0] & 1) != 0;
    }
    // The flags register's bits
    enum Flag : uint32_t {
        kCF = 0x1, kPF = 0x4, kAF = 0x10, kZF = 0x40, kSF = 0x80, kTF = 0x100, kIF = 0x200, kDF = 0x400, kOF = 0x800,
        kIOPL = 0x3000, kNT = 0x4000, kRF = 0x10000, kVM = 0x20000,
    };
    // Stops a REP string instruction that a test wants run through (the tests' flows end at a HLT)
    bool InRep() const {
        return m_s.repCont != 0;
    }

    // ---- the inside, open to the translated code (runtime/native_i386.h) and the loop that runs it (runtime/recomp_i386.cpp) ----
    // RunTo is this function when a translation is attached (I386Program), and the interpreter's loop when none is
    void (*m_runner)(I386 &, uint64_t) = nullptr;
    I386Program *m_program = nullptr;
    uint64_t m_limit = 0;    // the translated code leaves once `cycles` is here
    bool m_hooksNew = true;  // (hooks put or cleared since the program looked)

    struct HookEntry {
        uint32_t eip;
        Hook fn;
        void *context;
    };
    std::vector<HookEntry> m_hooks;
    uint64_t m_hookBits = 0; // (bit n: some hook's address has n in its low six bits: a quick test before the list)
    void RunHooks();

    // A descriptor's cached form (the 386 keeps one for each segment register)
    struct SegCache {
        uint32_t base;
        uint32_t limit;  // in bytes, granularity applied; for an expand-down segment the limit of the invalid range
        uint16_t sel;
        uint8_t flags;   // kSeg... bits
        uint8_t access;  // the descriptor's access byte (type, S, DPL, P)
    };
    enum SegFlags : uint8_t {
        kSegUsable = 1,     // loaded with something that can be used (not a null selector)
        kSegBig = 2,        // the D/B bit: 32-bit default operand and address size (code), 32-bit stack pointer (stack)
        kSegWrite = 4,
        kSegRead = 8,
        kSegExpandDown = 0x10,
        kSegCode = 0x20,
    };
    struct Table {
        uint32_t base;
        uint32_t limit;
    };

    // All the state that is saved
    struct State {
        uint32_t r[8];
        uint32_t eip;
        uint32_t eflags;
        SegCache seg[6];
        SegCache ldtr, tr;
        Table gdtr, idtr;
        uint32_t cr[4];
        uint32_t dr[8];
        uint32_t tr67[2];  // the test registers TR6 and TR7 (only stored)
        uint8_t halted;
        uint8_t shutdown;
        uint8_t shadow;    // interrupts are held off for this many more instructions (after STI, MOV SS, POP SS)
        uint8_t irqLine;   // INTR pin level
        uint8_t nmiPending;
        uint8_t nmiPin;
        // a REP string instruction between its iterations: the decoded instruction (so overwriting its own bytes does
        // not change it) and where the next instruction is
        uint8_t repCont, repOp, repOp32, repAddr32, repKind;
        int8_t repSeg;
        uint8_t pad[2];
        uint32_t repNext;
    };

    // Raised by anything that faults: the instruction is abandoned and the exception taken
    struct Fault {
        uint8_t vector;
        bool hasError;
        uint32_t error;
    };
    [[noreturn]] static void Raise(uint8_t vector, bool hasError = false, uint32_t error = 0);
    [[noreturn]] void RaiseGp(uint32_t error = 0) {
        Raise(13, true, error);
    }
    [[noreturn]] void RaiseUd() {
        Raise(6);
    }

    // memory
    uint32_t CheckAccess(int seg, uint32_t offset, unsigned size, bool write);
    uint32_t Rd(int seg, uint32_t offset, unsigned size);
    void Wr(int seg, uint32_t offset, uint32_t value, unsigned size);
    uint32_t RdPhys(uint32_t address, unsigned size);
    void WrPhys(uint32_t address, uint32_t value, unsigned size);
    uint8_t Fetch8();
    uint16_t Fetch16();
    uint32_t Fetch32();
    uint32_t FetchImm(unsigned size);  // size 1, 2, 4; the 8-bit form is not extended here
    void Push(uint32_t value, unsigned size);
    uint32_t Pop(unsigned size);
    uint32_t StackPtr() const;
    void SetStackPtr(uint32_t value);

    // registers
    uint32_t GetReg(int i, unsigned size) const;
    void SetRegSz(int i, unsigned size, uint32_t v);

    // operands
    void DecodeModrm();
    uint32_t GetRm(unsigned size);
    // The memory operand's offset plus `add` (the second part of a far pointer): 16-bit addressing wraps at 64 KB
    uint32_t EaPlus(unsigned add) const {
        return m_addr32 ? m_eaOff + add : ((m_eaOff + add) & 0xFFFF);
    }
    void PutRm(unsigned size, uint32_t v);

    // flags
    void SetSzp(uint32_t result, unsigned size);
    void SetFlag(uint32_t mask, bool on) {
        m_s.eflags = on ? (m_s.eflags | mask) : (m_s.eflags & ~mask);
    }
    bool GetFlag(uint32_t mask) const {
        return (m_s.eflags & mask) != 0;
    }
    uint32_t Alu(int op, uint32_t a, uint32_t b, unsigned size);
    uint32_t Inc(uint32_t v, unsigned size);
    uint32_t Dec(uint32_t v, unsigned size);
    uint32_t Shift(int op, uint32_t v, unsigned count, unsigned size);
    uint32_t DoubleShift(bool right, uint32_t dst, uint32_t src, unsigned count, unsigned size);
    bool Condition(int cc) const;

    // instruction groups
    void Execute();
    void ExecuteOp0F();
    void Group1(uint8_t opcode);
    void GroupShift(uint8_t opcode);
    void GroupF6F7(uint8_t opcode);
    void GroupFEFF(uint8_t opcode);
    void Group0F00();
    void Group0F01();
    void Group0FBA();
    void StringOp(uint8_t opcode);
    void Mul(uint32_t src, unsigned size, bool isSigned);
    void Div(uint32_t src, unsigned size, bool isSigned);
    uint32_t Imul3(uint32_t a, uint32_t b, unsigned size);
    void BitTest(int op, uint32_t bitOffset, bool immediate);
    void Daa(bool sub);
    void Aaa(bool sub);
    void Pusha();
    void Popa();
    void Enter();
    void Bound();
    void Ret(bool far, bool pop);
    void PopSeg(int seg);
    void IntN(uint8_t vector, uint32_t returnEip);
    void Iret();
    void LoadCsFar(uint16_t selector, uint32_t eip);
    void FarTransfer(uint16_t selector, uint32_t offset, bool call);
    void Jump(uint32_t target);
    void JumpRel(int32_t disp);
    void Call(uint32_t target);
    void Movcr(bool toReg, bool debug);
    void Esc();
    void Arpl();
    void LarLsl(bool lsl);
    void VerrVerw(bool write);
    void Lxs(int seg);
    void Clk(unsigned n) {
        cycles += n;
    }

    // segments, descriptors, interrupts
    void LoadSeg(int seg, uint16_t selector);
    bool ReadDescriptor(uint16_t selector, uint32_t &lo, uint32_t &hi, bool &ok, bool forSs);
    SegCache MakeCache(uint16_t selector, uint32_t lo, uint32_t hi) const;
    void LoadCsDescriptor(uint16_t selector);
    void SetRealSeg(int seg, uint16_t sel);
    void DeliverInterrupt(uint8_t vector, uint32_t returnEip, bool hasError, uint32_t error);
    void TakeFault(const Fault &f);
    bool CheckInterrupts();
    bool Is32Stack() const {
        return (m_s.seg[SS].flags & kSegBig) != 0;
    }

    static constexpr uint32_t kFlagsKept = 0x0003FFD5u | 0x2u;  // the bits the 386 has: to VM (bit 17); bit 1 is always 1

    I386Bus &m_bus;
    State m_s;
    // for the instruction being run (not saved: an instruction runs in one step, or a REP string one iteration at a
    // time with what it needs in the registers)
    uint32_t m_startEip = 0;
    uint32_t m_savedR[8];
    uint32_t m_savedFlags = 0;
    bool m_op32 = false, m_addr32 = false;
    int m_segOverride = -1;
    int m_rep = 0;       // 0, 0xF2 (REPNE) or 0xF3 (REP/REPE)
    bool m_lock = false;
    unsigned m_insnLen = 0;
    // the ModR/M operand
    uint8_t m_modrm = 0;
    bool m_rmIsReg = false;
    uint32_t m_eaOff = 0;
    int m_eaSeg = DS;
    bool m_inFault = false;
    bool m_inDoubleFault = false;
};

} // namespace spelunk
