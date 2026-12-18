// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Tests of machine/v25.cpp:
//
//   v25test suite DIR [-v N] [-s] [OPCODE...]
//       runs the hardware-recorded NEC V20 tests of SingleStepTests (github.com/SingleStepTests/v20, MIT: the
//       v1_native directory with its *.json.gz files and metadata.json). Registers, flags and memory are compared;
//       flags the metadata calls undefined are masked, and the tests that would also pass with every flag compared
//       are counted. -v N prints N failures a file, -s also fails on undefined flags, OPCODE names files ("80.1",
//       "0F28") to run just those.
//   v25test v25
//       small tests of the V25's own parts: register banks, the timers, the interrupt controller, ports.
//
// The V20's tests run on the V25 core with its on-chip memory turned off (the tests have a plain 1 MB of RAM).
#include "../../machine/v25.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace spelunk;

namespace {

// ---- a small JSON reader ----------------------------------------------------------------------------------------

struct Json {
    enum Type { Null, Num, Str, Arr, Obj } type = Null;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;
    int64_t Int() const {
        return static_cast<int64_t>(num);
    }
    const Json *Get(const char *key) const {
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};

struct Parser {
    const char *p;
    const char *end;
    void Ws() {
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) {
            p++;
        }
    }
    std::string String() {
        std::string s;
        p++; // opening quote
        while (p < end && *p != '"') {
            if (*p == '\\') {
                p++;
                switch (*p) {
                case 'n': s += '\n'; break;
                case 't': s += '\t'; break;
                case 'u': p += 4; s += '?'; break;
                default: s += *p; break;
                }
                p++;
            } else {
                s += *p++;
            }
        }
        p++;
        return s;
    }
    // Skips a value without building it
    void Skip() {
        Ws();
        if (*p == '"') {
            String();
        } else if (*p == '[' || *p == '{') {
            const char open = *p, close = open == '[' ? ']' : '}';
            int depth = 0;
            do {
                if (*p == '"') {
                    String();
                    continue;
                }
                if (*p == open) {
                    depth++;
                } else if (*p == close) {
                    depth--;
                }
                p++;
            } while (depth > 0 && p < end);
        } else {
            while (p < end && *p != ',' && *p != ']' && *p != '}') {
                p++;
            }
        }
    }
    Json Value(const char *skipKey = nullptr) {
        Json j;
        Ws();
        if (*p == '{') {
            j.type = Json::Obj;
            p++;
            Ws();
            while (*p != '}') {
                Ws();
                const std::string key = String();
                Ws();
                p++; // colon
                if (skipKey && key == skipKey) {
                    Skip();
                } else {
                    j.obj[key] = Value(skipKey);
                }
                Ws();
                if (*p == ',') {
                    p++;
                }
                Ws();
            }
            p++;
        } else if (*p == '[') {
            j.type = Json::Arr;
            p++;
            Ws();
            while (*p != ']') {
                j.arr.push_back(Value(skipKey));
                Ws();
                if (*p == ',') {
                    p++;
                }
                Ws();
            }
            p++;
        } else if (*p == '"') {
            j.type = Json::Str;
            j.str = String();
        } else {
            char *e;
            j.num = strtod(p, &e);
            if (e == p) { // true, false, null
                while (p < end && *p != ',' && *p != ']' && *p != '}') {
                    p++;
                }
            } else {
                p = e;
            }
            j.type = Json::Num;
        }
        return j;
    }
};

bool ReadFile(const std::string &path, bool gz, std::string &out) {
    std::string cmd = gz ? "gzip -dc '" + path + "'" : "cat '" + path + "'";
    FILE *f = popen(cmd.c_str(), "r");
    if (!f) {
        return false;
    }
    char buf[1 << 16];
    size_t n;
    out.clear();
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
    }
    return pclose(f) == 0;
}

// ---- the test machine: a plain megabyte --------------------------------------------------------------------------

struct PlainBus : V25Bus {
    std::vector<uint8_t> mem = std::vector<uint8_t>(1 << 20, 0);
    std::vector<uint32_t> touched;
    std::vector<uint32_t> written;
    uint8_t Read8(uint32_t a) override {
        return mem[a & 0xFFFFF];
    }
    void Write8(uint32_t a, uint8_t v) override {
        a &= 0xFFFFF;
        mem[a] = v;
        written.push_back(a);
    }
};

struct RegNames {
    const char *name;
};

const char *const kRegs[] = {"ax", "bx", "cx", "dx", "cs", "ss", "ds", "es", "sp", "bp", "si", "di", "ip", "flags"};

uint16_t GetReg(V25 &cpu, const std::string &n) {
    if (n == "ax") return cpu.Reg(V25::AW);
    if (n == "bx") return cpu.Reg(V25::BW);
    if (n == "cx") return cpu.Reg(V25::CW);
    if (n == "dx") return cpu.Reg(V25::DW);
    if (n == "sp") return cpu.Reg(V25::SP);
    if (n == "bp") return cpu.Reg(V25::BP);
    if (n == "si") return cpu.Reg(V25::IX);
    if (n == "di") return cpu.Reg(V25::IY);
    if (n == "cs") return cpu.Seg(V25::PS);
    if (n == "ss") return cpu.Seg(V25::SS);
    if (n == "ds") return cpu.Seg(V25::DS0);
    if (n == "es") return cpu.Seg(V25::DS1);
    if (n == "ip") return cpu.ip();
    return cpu.Psw();
}

void SetRegByName(V25 &cpu, const std::string &n, uint16_t v) {
    if (n == "ax") cpu.SetReg(V25::AW, v);
    else if (n == "bx") cpu.SetReg(V25::BW, v);
    else if (n == "cx") cpu.SetReg(V25::CW, v);
    else if (n == "dx") cpu.SetReg(V25::DW, v);
    else if (n == "sp") cpu.SetReg(V25::SP, v);
    else if (n == "bp") cpu.SetReg(V25::BP, v);
    else if (n == "si") cpu.SetReg(V25::IX, v);
    else if (n == "di") cpu.SetReg(V25::IY, v);
    else if (n == "cs") cpu.SetSeg(V25::PS, v);
    else if (n == "ss") cpu.SetSeg(V25::SS, v);
    else if (n == "ds") cpu.SetSeg(V25::DS0, v);
    else if (n == "es") cpu.SetSeg(V25::DS1, v);
    else if (n == "ip") cpu.SetIp(v);
    else cpu.SetPsw(v);
}

struct Result {
    int total = 0, pass = 0, strictPass = 0;
};

// Runs the tests in `tests` (a parsed array); `mask` is the flags the test checks
Result RunTests(const Json &tests, uint16_t mask, int verbose, bool strict, const std::string &label) {
    PlainBus bus;
    V25 cpu(bus);
    cpu.SetPlainMemory(true);
    Result res;
    int shown = 0;
    for (const Json &t : tests.arr) {
        res.total++;
        // clear the last test's memory
        for (uint32_t a : bus.touched) {
            bus.mem[a] = 0;
        }
        bus.touched.clear();
        bus.written.clear();
        const Json &init = *t.Get("initial");
        const Json &fin = *t.Get("final");
        cpu.Reset();
        cpu.SetPlainMemory(true);
        cpu.SetBank(7);
        std::map<uint32_t, uint8_t> initRam, finRam;
        for (const Json &e : init.Get("ram")->arr) {
            const uint32_t a = static_cast<uint32_t>(e.arr[0].Int());
            bus.mem[a] = static_cast<uint8_t>(e.arr[1].Int());
            bus.touched.push_back(a);
            initRam[a] = static_cast<uint8_t>(e.arr[1].Int());
        }
        std::map<std::string, uint16_t> expect;
        for (const char *r : kRegs) {
            const Json *v = init.Get("regs")->Get(r);
            if (v) {
                SetRegByName(cpu, r, static_cast<uint16_t>(v->Int()));
                expect[r] = static_cast<uint16_t>(v->Int());
            }
        }
        for (const auto &kv : fin.Get("regs")->obj) {
            expect[kv.first] = static_cast<uint16_t>(kv.second.Int());
        }
        for (const Json &e : fin.Get("ram")->arr) {
            finRam[static_cast<uint32_t>(e.arr[0].Int())] = static_cast<uint8_t>(e.arr[1].Int());
        }
        const uint16_t ssBefore = expect["ss"], spBefore = cpu.Reg(V25::SP);
        const bool exception = initRam.count(0) && initRam.count(1) && initRam.count(2) && initRam.count(3);
        (void)ssBefore;

        cpu.Step();

        std::string why;
        uint16_t flagsGot = cpu.Psw();
        for (const char *r : kRegs) {
            const std::string n = r;
            const uint16_t got = GetReg(cpu, n);
            if (n == "flags") {
                if ((got & mask) != (expect[n] & mask)) {
                    char b[96];
                    snprintf(b, sizeof(b), " flags %04X != %04X (mask %04X);", got, expect[n], mask);
                    why += b;
                }
            } else if (got != expect[n]) {
                char b[64];
                snprintf(b, sizeof(b), " %s %04X != %04X;", r, got, expect[n]);
                why += b;
            }
        }
        // the flags word an exception pushes holds undefined bits: it is compared with the mask only
        uint32_t flagsAddr = 0xFFFFFFFF;
        if (exception) {
            flagsAddr = ((static_cast<uint32_t>(expect["ss"]) << 4) + static_cast<uint16_t>(spBefore - 2)) & 0xFFFFF;
        }
        auto cmpByte = [&](uint32_t a, uint8_t got, uint8_t want) {
            uint8_t m = 0xFF;
            if (a == flagsAddr) {
                m = static_cast<uint8_t>(mask);
            } else if (a == flagsAddr + 1) {
                m = static_cast<uint8_t>(mask >> 8);
            }
            return (got & m) == (want & m);
        };
        for (const auto &kv : finRam) {
            const uint8_t got = bus.mem[kv.first];
            if (!cmpByte(kv.first, got, kv.second)) {
                char b[64];
                snprintf(b, sizeof(b), " mem[%05X] %02X != %02X;", kv.first, got, kv.second);
                why += b;
            }
        }
        for (uint32_t a : bus.written) {
            if (finRam.count(a)) {
                continue;
            }
            auto it = initRam.find(a);
            const uint8_t want = it == initRam.end() ? 0 : it->second;
            if (bus.mem[a] != want) {
                char b[64];
                snprintf(b, sizeof(b), " stray write mem[%05X] %02X (was %02X);", a, bus.mem[a], want);
                why += b;
            }
            bus.touched.push_back(a);
        }
        for (const auto &kv : finRam) {
            bus.touched.push_back(kv.first);
        }
        bool ok = why.empty();
        // would it also pass with undefined flags compared?
        const bool strictOk = ok && ((flagsGot == expect["flags"]) || !strict);
        if (ok && flagsGot == expect["flags"]) {
            res.strictPass++;
        }
        if (strict && !strictOk) {
            ok = false;
            char b[64];
            snprintf(b, sizeof(b), " (strict flags %04X != %04X, differ %04X)", flagsGot, expect["flags"],
                     static_cast<unsigned>(flagsGot ^ expect["flags"]));
            why += b;
        }
        if (ok) {
            res.pass++;
        } else if (shown < verbose) {
            shown++;
            const Json *name = t.Get("name");
            printf("  FAIL %s #%d %s:%s\n", label.c_str(), static_cast<int>(t.Get("idx")->Int()),
                   name ? name->str.c_str() : "", why.c_str());
            std::string bytes;
            for (const Json &b : t.Get("bytes")->arr) {
                char x[8];
                snprintf(x, sizeof(x), "%02X ", static_cast<int>(b.Int()));
                bytes += x;
            }
            std::string regs;
            for (const char *r : kRegs) {
                char x[32];
                auto it = init.Get("regs")->Get(r);
                snprintf(x, sizeof(x), "%s=%04X ", r, it ? static_cast<int>(it->Int()) : 0);
                regs += x;
            }
            printf("       bytes %s\n       init  %s\n", bytes.c_str(), regs.c_str());
        }
    }
    return res;
}

int RunSuite(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: v25test suite DIR [-v N] [-s] [OPCODE...]\n");
        return 2;
    }
    const std::string dir = argv[2];
    int verbose = 0;
    bool strict = false;
    std::vector<std::string> only;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "-v") && i + 1 < argc) {
            verbose = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "-s")) {
            strict = true;
        } else {
            only.push_back(argv[i]);
        }
    }
    std::string metaText;
    Json meta;
    if (ReadFile(dir + "/metadata.json", false, metaText)) {
        Parser mp{metaText.data(), metaText.data() + metaText.size()};
        meta = mp.Value();
    }
    // the file names
    std::string listing;
    FILE *ls = popen(("ls '" + dir + "' | grep '\\.json\\.gz$' | sort").c_str(), "r");
    std::vector<std::string> files;
    char line[256];
    while (ls && fgets(line, sizeof(line), ls)) {
        std::string n = line;
        while (!n.empty() && (n.back() == '\n' || n.back() == '\r')) {
            n.pop_back();
        }
        files.push_back(n.substr(0, n.size() - strlen(".json.gz")));
    }
    if (ls) {
        pclose(ls);
    }
    int grandTotal = 0, grandPass = 0, grandStrict = 0, filesBelow = 0;
    for (const std::string &name : files) {
        if (!only.empty()) {
            bool want = false;
            for (const std::string &o : only) {
                want = want || o == name;
            }
            if (!want) {
                continue;
            }
        }
        std::string text;
        if (!ReadFile(dir + "/" + name + ".json.gz", true, text)) {
            printf("%-6s cannot read\n", name.c_str());
            continue;
        }
        Parser p{text.data(), text.data() + text.size()};
        const Json tests = p.Value("cycles");
        // the mask of undefined flags
        uint16_t mask = 0xFFFF;
        const size_t dot = name.find('.');
        const std::string op = name.substr(0, dot);
        const Json *opcodes = meta.Get("opcodes");
        const Json *entry = opcodes ? opcodes->Get(op.c_str()) : nullptr;
        if (entry && dot != std::string::npos) {
            const Json *regs = entry->Get("reg");
            const Json *sub = regs ? regs->Get(name.substr(dot + 1).c_str()) : nullptr;
            if (sub) {
                entry = sub;
            }
        }
        if (entry && entry->Get("flags-mask")) {
            mask = static_cast<uint16_t>(entry->Get("flags-mask")->Int());
        }
        const Result r = RunTests(tests, mask, verbose, strict, name);
        printf("%-6s %5d/%-5d%s  (all flags: %d)\n", name.c_str(), r.pass, r.total, r.pass == r.total ? "" : "  <--",
               r.strictPass);
        fflush(stdout);
        grandTotal += r.total;
        grandPass += r.pass;
        grandStrict += r.strictPass;
        if (r.pass != r.total) {
            filesBelow++;
        }
    }
    printf("TOTAL %d/%d passed (%d with every flag compared), %d files below 100%%\n", grandPass, grandTotal,
           grandStrict, filesBelow);
    return grandPass == grandTotal ? 0 : 1;
}

// ---- tests of the V25's own parts ---------------------------------------------------------------------------------

struct Rig : V25Bus {
    std::vector<uint8_t> mem = std::vector<uint8_t>(1 << 20, 0);
    uint8_t portIn[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    uint8_t portOut[4] = {0, 0, 0, 0};
    int portWrites = 0;
    uint8_t Read8(uint32_t a) override {
        return mem[a & 0xFFFFF];
    }
    void Write8(uint32_t a, uint8_t v) override {
        mem[a & 0xFFFFF] = v;
    }
    uint8_t ReadPort(int w) override {
        return portIn[w];
    }
    void WritePort(int w, uint8_t v) override {
        portOut[w] = v;
        portWrites++;
    }
    void Load(uint32_t at, std::initializer_list<uint8_t> bytes) {
        for (uint8_t b : bytes) {
            mem[at++ & 0xFFFFF] = b;
        }
    }
};

int g_failures = 0;
#define CHECK(cond, ...)                                                                                              \
    do {                                                                                                              \
        if (!(cond)) {                                                                                                \
            g_failures++;                                                                                             \
            printf("  FAIL line %d: %s  ", __LINE__, #cond);                                                          \
            printf(__VA_ARGS__);                                                                                      \
            printf("\n");                                                                                             \
        }                                                                                                             \
    } while (0)

// A program at 0000:1000 with the registers set up the way Batsugun's does: IDB relocated, PS = DS = SS = 0
void Boot(V25 &cpu, Rig &rig, uint32_t at = 0x1000) {
    cpu.Reset();
    cpu.SetSeg(V25::PS, 0);
    cpu.SetSeg(V25::DS0, 0);
    cpu.SetSeg(V25::SS, 0);
    cpu.SetSeg(V25::DS1, 0);
    cpu.SetIp(static_cast<uint16_t>(at));
    cpu.SetReg(V25::SP, 0x8000);
    (void)rig;
}

void TestBanks() {
    printf("register banks\n");
    Rig rig;
    V25 cpu(rig);
    cpu.Reset();
    // registers live in the internal RAM at IDB:E0h (bank 7) after reset
    cpu.SetReg(V25::AW, 0x1234);
    CHECK(cpu.ReadMem8(0xFFEFE) == 0x34 && cpu.ReadMem8(0xFFEFF) == 0x12, "AW at FFEFE");
    CHECK(cpu.Bank() == 7, "bank 7 after reset");
    cpu.SetSeg(V25::DS0, 0xABCD);
    CHECK(cpu.ReadMem8(0xFFEE8) == 0xCD && cpu.ReadMem8(0xFFEE9) == 0xAB, "DS0 at +8");
    // a program writing the internal RAM changes the registers
    cpu.WriteMem8(0xFFEFE, 0x78);
    CHECK((cpu.Reg(V25::AW) & 0xFF) == 0x78, "write to RAM changes AL");
    // other banks are distinct
    cpu.SetBank(2);
    CHECK(cpu.Reg(V25::AW) == 0, "bank 2 is separate");
    cpu.SetReg(V25::AW, 0x5555);
    CHECK(cpu.ReadMem8(0xFFE5E) == 0x55, "bank 2 AW at FFE5E (20h*2+1Eh)");
    cpu.SetBank(7);
    CHECK((cpu.Reg(V25::AW) & 0xFF) == 0x78, "bank 7 kept");

    // BRKCS: switch to bank 3 and come back with RETRBI
    Boot(cpu, rig);
    cpu.SetBank(7);
    cpu.SetSeg(V25::PS, 0);
    cpu.SetIp(0x1000);
    // bank 3: vector PC 2000h, PS 0
    cpu.SetBank(3);
    cpu.SetSeg(V25::PS, 0x0000);
    cpu.SetBank(7);
    cpu.WriteMem8(0xFFE60 + 2, 0x00);
    cpu.WriteMem8(0xFFE60 + 3, 0x20);
    rig.Load(0x1000, {0xB8, 0x03, 0x00,          // MOV AX,3
                      0x0F, 0x2D, 0xC0,          // BRKCS AX
                      0x90});                    // NOP (after the return)
    rig.Load(0x2000, {0xB8, 0x77, 0x00,          // MOV AX,77h (in bank 3)
                      0x0F, 0x91});              // RETRBI
    cpu.Step();
    CHECK(cpu.Reg(V25::AW) == 3, "AX = 3");
    cpu.Step();
    CHECK(cpu.Bank() == 3, "BRKCS switched to bank 3, got %d", cpu.Bank());
    CHECK(cpu.ip() == 0x2000, "ip = vector PC, got %04X", cpu.ip());
    cpu.Step();
    CHECK(cpu.Reg(V25::AW) == 0x77, "AX in bank 3");
    cpu.Step();
    CHECK(cpu.Bank() == 7, "RETRBI back to bank 7");
    CHECK(cpu.ip() == 0x1006, "ip after the BRKCS, got %04X", cpu.ip());
    CHECK(cpu.Reg(V25::AW) == 3, "AX still 3 in bank 7");

    // IDB: relocating the area moves the registers' window
    Boot(cpu, rig);
    cpu.SetBank(7);
    cpu.WriteMem8(0xFFFFF, 0x40);
    CHECK(cpu.IdbBase() == 0x40E00, "IDB moved, got %05X", cpu.IdbBase());
    cpu.SetReg(V25::BW, 0xBEEF);
    CHECK(cpu.ReadMem8(0x40E00 + 0xE0 + 0x18) == 0xEF, "BW in the moved area");
    CHECK(cpu.ReadMem8(0xFFFFF) == 0x40, "IDB register still at FFFFF");
    rig.mem[0xFFEFE] = 0x99;
    CHECK(cpu.ReadMem8(0xFFEFE) == 0x99, "old window is the bus now");
}

void TestTimer() {
    printf("timer 1, interrupt controller, register bank interrupt\n");
    Rig rig;
    V25 cpu(rig);
    // The program of Batsugun's init: PRC = 4Ch (clock /2), TMIC0 = 43h, TMIC2 = 17h (bank switching, unmasked),
    // MD1 = 100, TMC1 = C0h (start, /128). IE set.
    Boot(cpu, rig);
    cpu.SetBank(7);
    // bank 3 handler: INC byte [3000h]; FINT; RETRBI
    cpu.SetBank(3);
    cpu.SetSeg(V25::PS, 0);
    cpu.SetBank(7);
    cpu.WriteMem8(0xFFE60 + 2, 0x00);
    cpu.WriteMem8(0xFFE60 + 3, 0x20);
    rig.Load(0x2000, {0xFE, 0x06, 0x00, 0x30,   // INC BYTE [3000h]
                      0x0F, 0x92,               // FINT
                      0x0F, 0x91});             // RETRBI
    rig.Load(0x1000, {0xC6, 0x06, 0xEB, 0xFF, 0x4C,   // MOV BYTE [FFEEBh] ... (PRC) -- via absolute: uses DS=FFFF below
                      });
    // simpler: poke the registers directly (the program would use DS:offset into the area)
    cpu.WriteMem8(0xFFFFF, 0x00); // IDB = 00 -> area at 00E00
    CHECK(cpu.IdbBase() == 0x00E00, "IDB 00");
    cpu.WriteMem8(0xFFFFF, 0xFF); // back (via FFFFF always on chip)
    CHECK(cpu.IdbBase() == 0xFFE00, "IDB FF");
    cpu.WriteMem8(0xFFF00 + 0xEB, 0x4C);
    CHECK(cpu.ClockDivider() == 2, "PCK 2");
    CHECK(cpu.PeekSfr(0xEB) == 0x4C, "PRC reads back");
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x9C, 0x43);
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x9E, 0x17);
    CHECK(cpu.PeekSfr(0x9C) == 0x43, "TMIC0 %02X", cpu.PeekSfr(0x9C));
    CHECK((cpu.PeekSfr(0x9E) & 0xF0) == 0x10, "TMIC2 %02X: bank switching, unmasked, no request", cpu.PeekSfr(0x9E));
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x9C, 0x03); // unmask TU group priority 3 (TMIC0 unmasked too)
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x8A, 100);
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x8B, 0);
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x91, 0xC0);
    CHECK(cpu.PeekSfr(0x88) == 100, "TM1 loaded from MD1");
    // main program: spin
    rig.Load(0x1000, {0xFB,         // STI
                      0xEB, 0xFE}); // JMP $
    cpu.SetIp(0x1000);
    const uint64_t period = 101 * 128;
    const uint64_t t0 = cpu.cycles;
    cpu.RunTo(t0 + period - 10);
    CHECK(rig.mem[0x3000] == 0, "no interrupt before the timer's period");
    cpu.RunTo(t0 + period + 40);
    CHECK(rig.mem[0x3000] == 1, "one interrupt after the period (count %d)", rig.mem[0x3000]);
    CHECK(cpu.Bank() == 7, "returned to bank 7");
    CHECK(cpu.PeekSfr(0xFC) == 0, "ISPR cleared by FINT, %02X", cpu.PeekSfr(0xFC));
    cpu.RunTo(t0 + 5 * period + 40);
    CHECK(rig.mem[0x3000] == 5, "five interrupts after five periods (%d)", rig.mem[0x3000]);
    // TM1 read-back counts down
    const uint16_t a = cpu.PeekSfr(0x88) | (cpu.PeekSfr(0x89) << 8);
    CHECK(a <= 100, "TM1 counts down inside the period, %u", a);
    // a masked source does not interrupt
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x9E, 0x57); // masked
    cpu.RunTo(cpu.cycles + 3 * period);
    CHECK(rig.mem[0x3000] == 5, "masked: still 5 (%d)", rig.mem[0x3000]);
    CHECK(cpu.PeekSfr(0x9E) & 0x80, "request flag set while masked");
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x9E, 0x97); // unmask, keeping the request: it is taken
    cpu.RunTo(cpu.cycles + 200);
    CHECK(rig.mem[0x3000] == 6, "taken once unmasked (%d)", rig.mem[0x3000]);
}

// A plain vectored interrupt: priorities, ISPR blocking an equal or lower one, IE
void TestVectors() {
    printf("vectored interrupts and priorities\n");
    Rig rig;
    V25 cpu(rig);
    Boot(cpu, rig);
    cpu.SetBank(7);
    // vectors: INTTU0 is 28 at 70h, INTTU2 is 30 at 78h, INTP0 24 at 60h
    auto vec = [&](unsigned n, uint16_t ip) {
        rig.mem[n * 4] = ip & 0xFF;
        rig.mem[n * 4 + 1] = ip >> 8;
        rig.mem[n * 4 + 2] = 0;
        rig.mem[n * 4 + 3] = 0;
    };
    vec(28, 0x2000);
    vec(24, 0x2100);
    // handlers: increment a counter, no FINT, IRET
    rig.Load(0x2000, {0xFE, 0x06, 0x00, 0x30, 0xCF});
    rig.Load(0x2100, {0xFE, 0x06, 0x01, 0x30, 0xCF});
    rig.Load(0x1000, {0xFB, 0xEB, 0xFE});
    cpu.SetIp(0x1000);
    cpu.SetReg(V25::SP, 0x8000);
    // TU group priority 4, INTP priority 2; both unmasked
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x9C, 0x04);
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x4C, 0x02);
    cpu.RunTo(cpu.cycles + 20);
    // raise INTTU0 by program (write the request bit) and INTP0 by the pin (falling edge)
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x9C, 0x84);
    cpu.RunTo(cpu.cycles + 200);
    CHECK(rig.mem[0x3000] == 1, "TU0 taken, count %d", rig.mem[0x3000]);
    CHECK(cpu.PeekSfr(0xFC) == 0x10, "ISPR holds priority 4 (no FINT yet): %02X", cpu.PeekSfr(0xFC));
    // a request of lower priority (TU group again, same level): blocked
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x9C, 0x84);
    cpu.RunTo(cpu.cycles + 200);
    CHECK(rig.mem[0x3000] == 1, "same level blocked while in service, count %d", rig.mem[0x3000]);
    // a higher-priority one (INTP0, level 2) goes through
    cpu.SetIrq(0, true);
    cpu.SetIrq(0, false);
    cpu.RunTo(cpu.cycles + 200);
    CHECK(rig.mem[0x3001] == 1, "INTP0 preempts, count %d", rig.mem[0x3001]);
    CHECK(cpu.PeekSfr(0xFC) == 0x14, "ISPR 4 and 2: %02X", cpu.PeekSfr(0xFC));
    // FINT clears the highest priority first (2)
    rig.Load(0x1000, {0x0F, 0x92, 0xEB, 0xFE});
    cpu.SetIp(0x1000);
    cpu.RunTo(cpu.cycles + 40);
    CHECK(cpu.PeekSfr(0xFC) == 0x10, "FINT cleared level 2: %02X", cpu.PeekSfr(0xFC));
    rig.Load(0x1000, {0xFA, 0x0F, 0x92, 0xEB, 0xFE}); // DI; FINT
    cpu.SetIp(0x1000);
    cpu.RunTo(cpu.cycles + 40);
    CHECK(cpu.PeekSfr(0xFC) == 0x00, "FINT cleared level 4: %02X", cpu.PeekSfr(0xFC));
    cpu.RunTo(cpu.cycles + 400);
    CHECK(rig.mem[0x3000] == 1, "IE clear: the waiting request is not taken (%d)", rig.mem[0x3000]);
    rig.Load(0x1000, {0xFB, 0xEB, 0xFE}); // EI
    cpu.SetIp(0x1000);
    cpu.RunTo(cpu.cycles + 300);
    CHECK(rig.mem[0x3000] == 2, "IE set: the blocked request is taken (%d)", rig.mem[0x3000]);
}

void TestHaltTimeBase() {
    printf("HALT, time base, ports\n");
    Rig rig;
    V25 cpu(rig);
    Boot(cpu, rig);
    cpu.SetBank(7);
    rig.mem[31 * 4] = 0x00;
    rig.mem[31 * 4 + 1] = 0x20;
    rig.Load(0x2000, {0xFE, 0x06, 0x00, 0x30, 0x0F, 0x92, 0xCF}); // count, FINT, IRET
    rig.Load(0x1000, {0xFB, 0xF4, 0xEB, 0xFD});  // STI; HLT; JMP back to HLT
    cpu.SetIp(0x1000);
    // PRC: time base 2^10 CPU clocks (bits 3-2 = 0), divider 2
    cpu.WriteMem8(0xFFE00 + 0x100 + 0xEB, 0x40);
    CHECK(cpu.ClockDivider() == 2, "divider 2");
    cpu.WriteMem8(0xFFE00 + 0x100 + 0xEC, 0x00); // unmask TBIC
    const uint64_t t0 = cpu.cycles;
    cpu.RunTo(t0 + 3 * 1024 + 100);
    CHECK(rig.mem[0x3000] == 3, "time base interrupts while halted: %d", rig.mem[0x3000]);
    // ports: P0, P1, PT read the pins when the mode register says input; P2 writes reach the bus
    rig.portIn[0] = 0xA5;
    rig.portIn[1] = 0x50;
    rig.portIn[3] = 0x3C;
    CHECK(cpu.PeekSfr(0x00) == 0xA5, "P0 reads pins %02X", cpu.PeekSfr(0x00));
    CHECK(cpu.PeekSfr(0x38) == 0x3C, "PT");
    CHECK((cpu.PeekSfr(0x08) & 0xF0) == 0x50, "P1 upper pins");
    CHECK((cpu.PeekSfr(0x08) & 0x0F) == 0x0F, "P1 lower pins are the interrupt lines, high when idle: %02X",
          cpu.PeekSfr(0x08));
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x11, 0x00); // PM2: all outputs
    cpu.WriteMem8(0xFFE00 + 0x100 + 0x10, 0x5A);
    CHECK(rig.portOut[2] == 0x5A, "P2 written");
    CHECK(cpu.PeekSfr(0x10) == 0x5A, "P2 reads the latch");
}

int RunV25() {
    TestBanks();
    TestTimer();
    TestVectors();
    TestHaltTimeBase();
    printf("%s: %d failures\n", g_failures ? "FAILED" : "ok", g_failures);
    return g_failures ? 1 : 0;
}

} // namespace

// (the Archive of the real build is runtime/state.h; this driver never saves a state)
int main(int argc, char **argv) {
    if (argc >= 2 && !strcmp(argv[1], "suite")) {
        return RunSuite(argc, argv);
    }
    if (argc >= 2 && !strcmp(argv[1], "v25")) {
        return RunV25();
    }
    fprintf(stderr, "usage: v25test suite DIR [-v N] [-s] [OPCODE...] | v25test v25\n");
    return 2;
}
