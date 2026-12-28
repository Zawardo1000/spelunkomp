// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// A NEC V25 (uPD70320): the 16-bit CPU with the instruction set of the V20 (8086 + 80186 + NEC's own: TEST1, CLR1,
// SET1, NOT1, ADD4S, SUB4S, CMP4S, ROL4, ROR4, INS, EXT, REPC, REPNC) and, on the chip, what makes it a
// microcontroller: 256 bytes of internal RAM that hold the register banks, the special function registers (ports,
// timers, interrupt controller, serial units, DMA, time base) and the V25's own instructions for register bank
// switching (BRKCS, RETRBI, TSKSW, MOVSPA, MOVSPB), FINT, BTCLR and STOP.
//
// On Toaplan's Batsugun board it is the sound and control CPU: the 68000 copies its program into the 32 KB of RAM
// they share, and it drives the YM2151 and the OKI through its external memory space. The chip's own timer
// (register bank switching interrupt) is the tempo of the music.
//
// An interpreter: Step runs one instruction (or takes an interrupt) and RunTo runs until `cycles` reaches a time.
// `cycles` are the CPU's own clocks: the oscillator's divided by ClockDivider() (the PRC register: 2, 4 or 8;
// 8 after reset). Where each figure of an instruction's clocks comes from is said in v25.cpp.
//
// The external bus is 8 bits wide: a word is two byte accesses, low byte first. Where the chip's own area is mapped
// (IDB, default FFE00-FFFFF) the bus is not used at all; address FFFFF (the IDB register) is always on the chip.
#pragma once

#include <cstdint>

namespace spelunk {

class Archive;

// What the V25 is connected to
class V25Bus {
public:
    virtual ~V25Bus() = default;
    // External memory: 20-bit addresses
    virtual uint8_t Read8(uint32_t address) = 0;
    virtual void Write8(uint32_t address, uint8_t value) = 0;
    // The IN and OUT instructions (the external I/O space: 16-bit port numbers)
    virtual uint8_t In8(uint16_t port) {
        return 0xFF;
    }
    virtual void Out8(uint16_t port, uint8_t value) {}
    // The on-chip ports: 0 = P0, 1 = P1, 2 = P2, 3 = PT. A read gives the pins; the CPU puts the output latch in
    // place of the bits its mode register makes outputs. (P1's low four bits are the interrupt pins.)
    virtual uint8_t ReadPort(int which) {
        return 0xFF;
    }
    // A write to P0, P1 or P2: the new value of the output latch
    virtual void WritePort(int which, uint8_t value) {}
};

class V25Program;

class V25 {
public:
    explicit V25(V25Bus &bus);

    // The chip's reset: IDB = FFE00, register bank 7, PS:IP = FFFF:0000, interrupts masked, timers stopped
    void Reset();

    // CPU clocks run so far
    uint64_t cycles = 0;
    // The oscillator's clocks run so far (each CPU clock is ClockDivider() of them): the board's time, steady whatever
    // the program sets the divider to
    uint64_t clocks = 0;
    // Runs whole instructions until `clocks` is at least `until`
    void RunToClock(uint64_t until);

    // Runs whole instructions until `cycles` is at least `until`. While halted (HALT, STOP) time just passes, and the
    // timers still run (STOP stops them too), so an interrupt can end the wait.
    void RunTo(uint64_t until);
    // One instruction, or one interrupt taken, or (halted) up to the next event; the CPU clocks it took
    unsigned Step();

    // Its translated code, where the board has given it some (runtime/native_v25.h): RunTo runs that where it can. Not saved.
    V25Program *program = nullptr;

    // The external interrupt pins: lines 0, 1 and 2 are INTP0, INTP1 and INTP2 and line 3 is NMI. The edge the
    // chip wants is set by its INTM register (falling by default); a request is made at that edge.
    void SetIrq(int line, bool on);

    void Serialize(Archive &ar);

    // The oscillator clocks in one CPU clock (2, 4 or 8)
    int ClockDivider() const {
        return m_s.pck;
    }
    bool Halted() const {
        return m_s.halted != 0;
    }

    // ---- for tests and debugging ----
    enum Reg16 { AW, CW, DW, BW, SP, BP, IX, IY }; // (the order of the 8086's AX, CX, DX, BX, SP, BP, SI, DI)
    enum SegReg { DS1, PS, SS, DS0 };                // (ES, CS, SS, DS)
    // The registers of the current register bank
    uint16_t Reg(int r) const;
    void SetReg(int r, uint16_t value);
    uint16_t Seg(int s) const;
    void SetSeg(int s, uint16_t value);
    uint16_t ip() const {
        return m_s.ip;
    }
    void SetIp(uint16_t value) {
        m_s.ip = value;
    }
    // The program status word as the chip pushes it (bits 12-14: register bank, 15: mode)
    uint16_t Psw() const;
    // Sets all the flags (and the mode bit) but not the register bank
    void SetPsw(uint16_t value);
    void SetBank(int bank);
    int Bank() const {
        return m_s.rb;
    }
    uint32_t IdbBase() const {
        return m_s.idb;
    }
    // Reads and writes as the CPU does (the chip's own area, then the bus)
    uint8_t ReadMem8(uint32_t address);
    void WriteMem8(uint32_t address, uint8_t value);
    // A test rig that wants the V20's plain memory (no on-chip RAM and special function registers in the address
    // space; the registers are still in the register banks)
    void SetPlainMemory(bool plain) {
        m_plain = plain;
    }
    // The board's chip with its opcodes scrambled (Toaplan's V25s): in its secure mode, which it starts in and goes
    // back to at each interrupt, every opcode byte (prefixes too, not the bytes after them) is read through this
    // 256-byte table; BRKN (63) calls a vector in the native mode, BRKS (F1) in the secure one, and the mode is the
    // program status word's bit 15 (0: secure). nullptr: none, always native (the reset's state)
    void SetDecryption(const uint8_t *table) {
        m_opTable = table;
    }
    // Reads a special function register (offset 0-255 from the IDB area's 100h) as a program would, without effect
    // on the chip where it can be avoided
    uint8_t PeekSfr(uint8_t offset);

private:
    friend class V25Program;
    friend struct V25Native;
    friend struct V25Test; // (tests/v25_native_test.cpp)
    // (translated code leaves after an instruction that ends at or past this: the time it was given, the timers' next event, or 0
    // where something happened that has to be looked at between two instructions)
    uint64_t m_budget = 0;
    // All the state that is saved
    struct State {
        uint8_t iram[256]; // the internal RAM: register banks 0-7, 32 bytes each, are at 0, 20h, ... E0h
        uint16_t ip, prevIp;
        uint8_t cf, pf, af, zf, sf, of, ie, df, tf, ibrk, f0, f1, md;
        uint8_t rb;      // register bank in use
        uint8_t halted;  // 1: HALT, 2: STOP
        uint8_t shadow;  // interrupts are held off for this many more instructions
        uint8_t ramen;
        uint8_t tb;      // time base: 2^tb clocks (10, 13, 16 or 20)
        uint8_t pck;     // oscillator clocks per CPU clock
        uint8_t pad0;
        uint32_t idb;    // base of the chip's 512-byte area in the address space
        uint16_t wtc;
        uint8_t rfm, prcPad;

        // interrupt controller
        uint32_t request;      // requests, a bit for each source
        uint32_t unmasked;     // sources not masked
        uint32_t macroService; // xxMS bit of the xxIC registers (kept; macro service itself is not done)
        uint32_t bankSwitch;   // sources that switch register banks
        uint8_t prioTU, prioD, prioP, prioS0, prioS1;
        uint8_t ispr, irqs;
        uint8_t intm;
        uint8_t pins;          // INTP0-2 and NMI pin levels
        uint8_t ems[3], srms[2], stms[2], tmms[3];

        // timers
        uint16_t tm0, md0, tm1, md1; // TM0 and TM1 as last loaded
        uint8_t tmc0, tmc1;
        uint64_t t0Start, t0End;     // interval: when TM0 last loaded, when it underflows (0: stopped)
        uint64_t t0bEnd;             // one-shot MD0 timer: when it expires (0: stopped)
        uint64_t t1Start, t1End;
        uint16_t t1Load;             // what TM1 was loaded with at t1Start
        uint16_t t0Load;
        uint64_t tbEnd;              // the time base counter's next overflow
        uint64_t lastSync;           // peripherals are brought up to this time

        // ports
        uint8_t port[4];   // output latches P0, P1, P2, (PT unused)
        uint8_t pm[4];     // mode registers (1: input)
        uint8_t pmc[3];

        // serial units 0 and 1: the registers (no shifting is done)
        uint8_t scm[2], scc[2], brg[2], sce[2], txb[2], rxb[2];
        // DMA control and mode
        uint8_t dmac[2], dmam[2];
    };

    enum Source {
        kNmi = 1u << 1,
        kTU0 = 1u << 2,
        kTU1 = 1u << 3,
        kTU2 = 1u << 4,
        kD0 = 1u << 5,
        kD1 = 1u << 6,
        kP0 = 1u << 7,
        kP1 = 1u << 8,
        kP2 = 1u << 9,
        kSER0 = 1u << 10,
        kSR0 = 1u << 11,
        kST0 = 1u << 12,
        kSER1 = 1u << 13,
        kSR1 = 1u << 14,
        kST1 = 1u << 15,
        kTB = 1u << 16,
    };

    // an operand decoded from a ModR/M byte
    struct Rm {
        uint8_t modrm;
        bool isReg;
        uint8_t reg;      // the register field
        uint8_t rm;       // the register, if isReg
        uint32_t addr;    // the linear address, if not
    uint32_t base;    // the segment's linear base (with any prefix)
        uint16_t off;     // the offset it was made from
        uint8_t seg;      // the segment register it is relative to
    };

    // memory
    bool OnChip(uint32_t a) const;
    uint8_t Rd8(uint32_t a);
    void Wr8(uint32_t a, uint8_t v);
    uint16_t Rd16(uint32_t a);
    void Wr16(uint32_t a, uint16_t v);
    uint16_t Rd16S(uint32_t base, uint16_t off);
    void Wr16S(uint32_t base, uint16_t off, uint16_t v);
    uint32_t Lin(int seg, uint16_t off) const;
    uint8_t Fetch8();
    uint16_t Fetch16();
    void Push(uint16_t v);
    uint16_t Pop();

    // registers of the current bank
    uint16_t W(int i) const;
    void SetW(int i, uint16_t v);
    uint8_t B(int i) const;
    void SetB(int i, uint8_t v);
    uint16_t Sg(int i) const;
    void SetSg(int i, uint16_t v);
    uint16_t Bank16(int bank, int offset) const;
    void SetBank16(int bank, int offset, uint16_t v);

    // operands
    struct FetchLive;
    template <class F> Rm DecodeRm(F &f, bool fetchEa = true);
    template <class F> void ComputeEa(F &f, Rm &m);
    uint8_t GetRm8(const Rm &m);
    uint16_t GetRm16(const Rm &m);
    void PutRm8(const Rm &m, uint8_t v);
    void PutRm16(const Rm &m, uint16_t v);
    uint16_t GetRmNext16(const Rm &m);

    // flags
    static bool Parity8(uint32_t v);
    void SetSzp8(uint32_t r);
    void SetSzp16(uint32_t r);
    uint32_t Alu8(int op, uint32_t d, uint32_t s);
    uint32_t Alu16(int op, uint32_t d, uint32_t s);
    uint32_t ShiftRotate(int op, uint32_t v, unsigned count, bool word, bool countIsOne);
    void ExpandFlags(uint16_t f);
    bool Condition(int cc) const;

    // instructions
    void Execute();
    template <int OP, class F> void ExecuteOp(F &f, uint8_t live, int repKind);
    template <int OP, class F> void ExecuteGroup0F(F &f);
    template <class F> void Group80(F &f, uint8_t opcode);
    template <class F> void GroupF6(F &f, bool word);
    template <class F> void GroupFE(F &f);
    template <class F> void GroupFF(F &f);
    void StringOp(uint8_t op, int repKind, int segOverride);
    void StringStep(uint8_t op, int segOverride);
    void DivideError();
    void Div8(const Rm &m, bool isSigned);
    void Div16(const Rm &m, bool isSigned);
    void Bcd4s(int kind);
    template <class F> void BitField(F &f, bool insert, bool immediate);

    // interrupts and bank switching
    void Interrupt(unsigned vector);
    void BankSwitch(unsigned bank);
    bool TakeInterrupt();
    bool Acceptable(uint32_t &source, unsigned &priority, unsigned &vector) const;
    void WakeCheck();
    bool Asleep(uint64_t until);

    // the chip's peripherals
    void Catchup();
    uint64_t NextEvent() const;
    void TimerEvents(uint64_t now);
    uint8_t SfrRead(uint8_t off);
    void SfrWrite(uint8_t off, uint8_t v);
    uint8_t IcRead(uint32_t source, uint8_t priority) const;
    void IcWrite(uint32_t source, uint8_t v);
    uint16_t Tm1Now() const;
    uint16_t Tm0Now() const;
    void StartTimer1();
    void ApplyTmc0(uint8_t v);
    void ApplyPrc(uint8_t v);
    uint8_t PinsP1() const;
    void ResetPeripherals();
    uint8_t ReadPortReg(int which);

    void Clk(unsigned n) {
        cycles += n;
        clocks += static_cast<uint64_t>(n) * static_cast<uint64_t>(m_s.pck);
    }

    V25Bus &m_bus;
    State m_s;
    bool m_plain = false;
    const uint8_t *m_opTable = nullptr;
    // (an opcode byte, through the table in the secure mode)
    uint8_t FetchOp();
    uint8_t StartMode() const {
        return m_opTable ? 0 : 1;
    }
    // for the instruction being run (not saved: an instruction runs in one step)
    int m_segOverride = -1; // the register (DS1, PS, SS, DS0) a prefix chose, or -1
    uint16_t m_startIp = 0; // where the instruction (with its prefixes) began
    bool m_irqStop = false; // a REP instruction ended to take an interrupt
};

} // namespace spelunk
