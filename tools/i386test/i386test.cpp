// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Tests of machine/i386.cpp:
//
//   i386test suite DIR [-v N] [-q] [-u] [OPCODE...]
//       runs the hardware-recorded 80386 (a 386EX in real mode) tests of SingleStepTests (github.com/SingleStepTests/
//       80386, MIT code, public-domain data): DIR holds the *.MOO.gz files of its v1_ex_real_mode folder and the
//       80386.csv. Each test sets the registers and RAM, runs the instruction and the HLT after it, and compares every
//       register (flags with the csv's mask of defined bits) and the RAM the test lists. The bus cycles and the
//       timing are not compared (the 386EX has a 16-bit bus and SMM). -v N prints N failures a file, -q prints only
//       the totals, -u compares the undefined flags too, OPCODE names files ("80.1", "0FA3", "66A5") to run just those.
//   i386test pm
//       hand-made protected mode tests: descriptors, a far jump into a 32-bit segment, the IDT, IRET, faults.
#include "../../machine/i386.h"

#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace spelunk;

namespace {

// ---- the machine: 16 MB of RAM ---------------------------------------------------------------------------------

class TestBus : public I386Bus {
public:
    explicit TestBus(size_t size = 1 << 24)
        : mem(size, 0) {}
    uint8_t Read8(uint32_t a) override {
        return mem[a & (mem.size() - 1)];
    }
    void Write8(uint32_t a, uint8_t v) override {
        a &= static_cast<uint32_t>(mem.size() - 1);
        mem[a] = v;
        dirty.push_back(a);
    }
    uint8_t IrqAcknowledge() override {
        return irqVector;
    }
    void Clear() {
        for (uint32_t a : dirty) {
            mem[a] = 0;
        }
        dirty.clear();
    }
    std::vector<uint8_t> mem;
    std::vector<uint32_t> dirty;
    uint8_t irqVector = 0x20;
};

// ---- MOO files --------------------------------------------------------------------------------------------------

enum { kRegCount = 20 };
const char *const kRegNames[kRegCount] = {"cr0", "cr3", "eax", "ebx", "ecx", "edx", "esi", "edi", "ebp", "esp",
                                          "cs", "ds", "es", "fs", "gs", "ss", "eip", "eflags", "dr6", "dr7"};
enum { R_CR0, R_CR3, R_EAX, R_EBX, R_ECX, R_EDX, R_ESI, R_EDI, R_EBP, R_ESP, R_CS, R_DS, R_ES, R_FS, R_GS, R_SS,
       R_EIP, R_EFLAGS, R_DR6, R_DR7 };

struct RegSet {
    uint32_t mask = 0;
    uint32_t v[kRegCount] = {};
};

struct State {
    RegSet regs;
    RegSet rmask;
    std::vector<std::pair<uint32_t, uint8_t>> ram;
};

struct Test {
    uint32_t idx = 0;
    std::string name;
    std::vector<uint8_t> bytes;
    State init, fina;
    bool hasExc = false;
    uint8_t excNum = 0;
    uint32_t flagAddr = 0;
    std::string hash;
};

uint32_t Rd32(const uint8_t *p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

bool ReadGz(const std::string &path, std::vector<uint8_t> &out) {
    gzFile f = gzopen(path.c_str(), "rb");
    if (!f) {
        return false;
    }
    uint8_t buf[1 << 16];
    int n;
    while ((n = gzread(f, buf, sizeof(buf))) > 0) {
        out.insert(out.end(), buf, buf + n);
    }
    gzclose(f);
    return true;
}

RegSet ParseRegs(const uint8_t *p) {
    RegSet r;
    r.mask = Rd32(p);
    p += 4;
    for (int i = 0; i < kRegCount; i++) {
        if (r.mask & (1u << i)) {
            r.v[i] = Rd32(p);
            p += 4;
        }
    }
    return r;
}

void ParseState(const uint8_t *p, size_t len, State &st) {
    const uint8_t *end = p + len;
    while (p + 8 <= end) {
        const std::string tag(reinterpret_cast<const char *>(p), 4);
        const uint32_t n = Rd32(p + 4);
        const uint8_t *d = p + 8;
        if (tag == "RG32") {
            st.regs = ParseRegs(d);
        } else if (tag == "RM32") {
            st.rmask = ParseRegs(d);
        } else if (tag == "RAM ") {
            const uint32_t count = Rd32(d);
            for (uint32_t i = 0; i < count; i++) {
                st.ram.push_back({Rd32(d + 4 + i * 5), d[4 + i * 5 + 4]});
            }
        }
        p = d + n;
    }
}

bool LoadMoo(const std::string &path, std::vector<Test> &tests, RegSet &fileMask) {
    std::vector<uint8_t> data;
    if (!ReadGz(path, data) || data.size() < 8 || memcmp(data.data(), "MOO ", 4) != 0) {
        return false;
    }
    size_t at = 8 + Rd32(&data[4]);
    while (at + 8 <= data.size()) {
        const std::string tag(reinterpret_cast<const char *>(&data[at]), 4);
        const uint32_t n = Rd32(&data[at + 4]);
        const uint8_t *d = &data[at + 8];
        if (tag == "RM32") {
            fileMask = ParseRegs(d);
        } else if (tag == "TEST") {
            Test t;
            t.idx = Rd32(d);
            const uint8_t *p = d + 4;
            const uint8_t *end = d + n;
            while (p + 8 <= end) {
                const std::string sub(reinterpret_cast<const char *>(p), 4);
                const uint32_t sn = Rd32(p + 4);
                const uint8_t *sd = p + 8;
                if (sub == "NAME") {
                    t.name.assign(reinterpret_cast<const char *>(sd + 4), Rd32(sd));
                } else if (sub == "BYTS") {
                    t.bytes.assign(sd + 4, sd + 4 + Rd32(sd));
                } else if (sub == "INIT") {
                    ParseState(sd, sn, t.init);
                } else if (sub == "FINA") {
                    ParseState(sd, sn, t.fina);
                } else if (sub == "EXCP") {
                    t.hasExc = true;
                    t.excNum = sd[0];
                    t.flagAddr = Rd32(sd + 1);
                } else if (sub == "HASH") {
                    char h[48];
                    for (int i = 0; i < 20; i++) {
                        snprintf(h + i * 2, 3, "%02x", sd[i]);
                    }
                    t.hash = h;
                }
                p = sd + sn;
            }
            tests.push_back(std::move(t));
        }
        at += 8 + n;
    }
    return true;
}

// The csv: for each opcode (and group extension) the flags the chip leaves defined
struct Csv {
    std::map<std::string, uint32_t> umask;
    bool Load(const std::string &path) {
        FILE *f = fopen(path.c_str(), "r");
        if (!f) {
            return false;
        }
        char line[4096];
        std::vector<std::string> header;
        auto split = [](const char *s) {
            std::vector<std::string> out;
            std::string cur;
            for (; *s && *s != '\n' && *s != '\r'; s++) {
                if (*s == ',') {
                    out.push_back(cur);
                    cur.clear();
                } else {
                    cur += *s;
                }
            }
            out.push_back(cur);
            return out;
        };
        int opCol = -1, exCol = -1, maskCol = -1;
        while (fgets(line, sizeof(line), f)) {
            std::vector<std::string> cols = split(line);
            if (header.empty()) {
                header = cols;
                for (size_t i = 0; i < cols.size(); i++) {
                    if (cols[i] == "op") {
                        opCol = static_cast<int>(i);
                    } else if (cols[i] == "ex") {
                        exCol = static_cast<int>(i);
                    } else if (cols[i] == "f_umask") {
                        maskCol = static_cast<int>(i);
                    }
                }
                continue;
            }
            if (static_cast<int>(cols.size()) <= maskCol) {
                continue;
            }
            std::string key = cols[opCol];
            for (char &c : key) {
                c = static_cast<char>(toupper(c));
            }
            if (!cols[exCol].empty()) {
                key += "." + cols[exCol];
            }
            uint32_t mask = 0xFFFFFFFFu;
            if (!cols[maskCol].empty() && cols[maskCol] != "0") {
                mask = 0xFFFF0000u | static_cast<uint32_t>(strtoul(cols[maskCol].c_str(), nullptr, 16));
            }
            umask[key] = mask;
        }
        fclose(f);
        return true;
    }
};

// "676601.MOO.gz" -> "01", "660FBA.4.MOO.gz" -> "0FBA.4"
std::string OpKey(const std::string &file) {
    std::string base = file.substr(0, file.find(".MOO"));
    std::string ext;
    const size_t dot = base.find('.');
    if (dot != std::string::npos) {
        ext = base.substr(dot);
        base = base.substr(0, dot);
    }
    while (base.size() > 2 && (base.compare(0, 2, "66") == 0 || base.compare(0, 2, "67") == 0)) {
        base = base.substr(2);
    }
    return base + ext;
}

// ---- running a test ---------------------------------------------------------------------------------------------

void LoadCpu(I386 &cpu, TestBus &bus, const Test &t) {
    cpu.Reset();
    const uint32_t *v = t.init.regs.v;
    static const int gpr[8] = {R_EAX, R_ECX, R_EDX, R_EBX, R_ESP, R_EBP, R_ESI, R_EDI};
    for (int i = 0; i < 8; i++) {
        cpu.SetReg(i, v[gpr[i]]);
    }
    cpu.SetSegRealMode(I386::CS, static_cast<uint16_t>(v[R_CS]));
    cpu.SetSegRealMode(I386::DS, static_cast<uint16_t>(v[R_DS]));
    cpu.SetSegRealMode(I386::ES, static_cast<uint16_t>(v[R_ES]));
    cpu.SetSegRealMode(I386::FS, static_cast<uint16_t>(v[R_FS]));
    cpu.SetSegRealMode(I386::GS, static_cast<uint16_t>(v[R_GS]));
    cpu.SetSegRealMode(I386::SS, static_cast<uint16_t>(v[R_SS]));
    cpu.SetEip(v[R_EIP]);
    cpu.SetEflags(v[R_EFLAGS]);
    cpu.SetCr(0, v[R_CR0]);
    cpu.SetCr(3, v[R_CR3]);
    cpu.SetDr(6, v[R_DR6]);
    cpu.SetDr(7, v[R_DR7]);
    for (const auto &e : t.init.ram) {
        bus.mem[e.first & (bus.mem.size() - 1)] = e.second;
        bus.dirty.push_back(e.first & static_cast<uint32_t>(bus.mem.size() - 1));
    }
}

struct Result {
    bool pass = true;
    bool passStrict = true;  // also with every flag compared
    std::string why;
};

Result RunTest(I386 &cpu, TestBus &bus, const Test &t, uint32_t flagMask, bool strict, const RegSet &fileMask) {
    LoadCpu(cpu, bus, t);
    Result res;
    // run to the HLT that ends the test; an exception or interrupt taken ends it at the first instruction of the handler
    // (the recordings have a HLT injected there)
    uint32_t before = cpu.deliveries;
    bool injected = false;
    for (int steps = 0; steps < 200000; steps++) {
        cpu.Step();
        if (cpu.Halted()) {
            break;
        }
        if (cpu.deliveries != before) {
            // (the HLT at the handler: it executes, EIP moves past it)
            cpu.SetEip(cpu.Eip() + 1);
            injected = true;
            break;
        }
    }
    (void)injected;
    // expected = initial overlaid with final
    uint32_t e[kRegCount];
    memcpy(e, t.init.regs.v, sizeof(e));
    for (int i = 0; i < kRegCount; i++) {
        if (t.fina.regs.mask & (1u << i)) {
            e[i] = t.fina.regs.v[i];
        }
    }
    uint32_t a[kRegCount];
    static const int gpr[8] = {R_EAX, R_ECX, R_EDX, R_EBX, R_ESP, R_EBP, R_ESI, R_EDI};
    for (int i = 0; i < 8; i++) {
        a[gpr[i]] = cpu.Reg(i);
    }
    a[R_CS] = cpu.Sel(I386::CS);
    a[R_DS] = cpu.Sel(I386::DS);
    a[R_ES] = cpu.Sel(I386::ES);
    a[R_FS] = cpu.Sel(I386::FS);
    a[R_GS] = cpu.Sel(I386::GS);
    a[R_SS] = cpu.Sel(I386::SS);
    a[R_EIP] = cpu.Eip();
    a[R_EFLAGS] = cpu.Eflags();
    a[R_CR0] = cpu.Cr(0);
    a[R_CR3] = cpu.Cr(3);
    a[R_DR6] = cpu.Dr(6);
    a[R_DR7] = cpu.Dr(7);
    uint32_t mask = flagMask;
    if (t.fina.rmask.mask & (1u << R_EFLAGS)) {
        mask &= t.fina.rmask.v[R_EFLAGS];
    }
    if (fileMask.mask & (1u << R_EFLAGS)) {
        mask &= fileMask.v[R_EFLAGS];
    }
    char buf[160];
    for (int i = 0; i < kRegCount; i++) {
        uint32_t x = e[i], y = a[i];
        if (i >= R_CS && i <= R_SS) {
            x &= 0xFFFF;
            y &= 0xFFFF;
        }
        if (i == R_EFLAGS) {
            // (bit 1 is always set; the bits above 17 are not compared; compare the rest)
            const uint32_t strictMask = 0x0003FFFFu;
            if (((x ^ y) & strictMask) != 0) {
                res.passStrict = false;
            }
            const uint32_t m = (strict ? 0xFFFFFFFFu : mask) & strictMask;
            if (((x ^ y) & m) != 0) {
                res.pass = false;
                snprintf(buf, sizeof(buf), " eflags %08x want %08x (diff %08x)", y, x, (x ^ y) & m);
                res.why += buf;
            }
            continue;
        }
        if (x != y) {
            res.pass = false;
            snprintf(buf, sizeof(buf), " %s %08x want %08x", kRegNames[i], y, x);
            res.why += buf;
        }
    }
    // memory
    for (const auto &r : t.fina.ram) {
        uint8_t want = r.second;
        uint8_t got = bus.mem[r.first & (bus.mem.size() - 1)];
        if (t.hasExc && (r.first == t.flagAddr || r.first == t.flagAddr + 1)) {
            const unsigned shift = (r.first - t.flagAddr) * 8;
            const uint8_t m = static_cast<uint8_t>(((strict ? 0xFFFFFFFFu : mask) & 0xFFFF) >> shift);
            want &= m;
            got &= m;
        }
        if (want != got) {
            res.pass = false;
            snprintf(buf, sizeof(buf), " mem[%06x] %02x want %02x", r.first, got, want);
            res.why += buf;
        }
    }
    bus.Clear();
    return res;
}

int RunSuite(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: i386test suite DIR [-v N] [-q] [-u] [OPCODE...]\n");
        return 2;
    }
    const std::string dir = argv[2];
    int verbose = 0;
    bool quiet = false, strict = false;
    int dumpTest = -1;
    std::set<std::string> only;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "-v") && i + 1 < argc) {
            verbose = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "-q")) {
            quiet = true;
        } else if (!strcmp(argv[i], "-u")) {
            strict = true;
        } else if (!strcmp(argv[i], "-t") && i + 1 < argc) {
            dumpTest = atoi(argv[++i]);
        } else {
            only.insert(argv[i]);
        }
    }
    Csv csv;
    if (!csv.Load(dir + "/../80386.csv") && !csv.Load(dir + "/80386.csv")) {
        fprintf(stderr, "no 80386.csv next to %s\n", dir.c_str());
        return 2;
    }
    std::set<std::string> revoked;
    {
        FILE *f = fopen((dir + "/../revocation_list.txt").c_str(), "r");
        char line[256];
        while (f && fgets(line, sizeof(line), f)) {
            if (line[0] != '#' && strlen(line) >= 40) {
                revoked.insert(std::string(line, 40));
            }
        }
        if (f) {
            fclose(f);
        }
    }
    std::vector<std::string> files;
    if (DIR *d = opendir(dir.c_str())) {
        while (dirent *e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() > 7 && n.substr(n.size() - 7) == ".MOO.gz") {
                files.push_back(n);
            }
        }
        closedir(d);
    }
    std::sort(files.begin(), files.end());
    TestBus bus;
    I386 cpu(bus);
    uint64_t totalTests = 0, totalPass = 0, totalStrict = 0, totalRevoked = 0;
    int filesRun = 0, filesFailing = 0;
    for (const std::string &file : files) {
        const std::string name = file.substr(0, file.find(".MOO"));
        if (!only.empty() && !only.count(name)) {
            continue;
        }
        std::vector<Test> tests;
        RegSet fileMask;
        if (!LoadMoo(dir + "/" + file, tests, fileMask)) {
            printf("%-12s cannot read\n", name.c_str());
            continue;
        }
        const std::string key = OpKey(file);
        auto it = csv.umask.find(key);
        const uint32_t mask = it == csv.umask.end() ? 0xFFFFFFFFu : it->second;
        uint64_t pass = 0, strictPass = 0, ran = 0;
        int shown = 0;
        for (const Test &t : tests) {
            if (dumpTest >= 0 && static_cast<int>(t.idx) == dumpTest) {
                printf("test %u %s exc=%d(%u flagaddr %x)\n", t.idx, t.name.c_str(), t.hasExc, t.excNum, t.flagAddr);
                for (int i = 0; i < kRegCount; i++) {
                    printf("  %-7s %08x -> %08x%s\n", kRegNames[i], t.init.regs.v[i],
                           (t.fina.regs.mask >> i & 1) ? t.fina.regs.v[i] : t.init.regs.v[i],
                           (t.fina.regs.mask >> i & 1) ? "" : "  (same)");
                }
                printf("  init ram:");
                for (auto &r : t.init.ram) {
                    printf(" %x=%02x", r.first, r.second);
                }
                printf("\n  final ram:");
                for (auto &r : t.fina.ram) {
                    printf(" %x=%02x", r.first, r.second);
                }
                printf("\n");
            }
            if (revoked.count(t.hash)) {
                totalRevoked++;
                continue;
            }
            ran++;
            Result r = RunTest(cpu, bus, t, mask, strict, fileMask);
            if (r.pass) {
                pass++;
            }
            if (r.passStrict) {
                strictPass++;
            }
            if (!r.pass && shown < verbose) {
                shown++;
                printf("  #%u %s [", t.idx, t.name.c_str());
                for (size_t i = 0; i < t.bytes.size(); i++) {
                    printf("%s%02x", i ? " " : "", t.bytes[i]);
                }
                printf("]%s%s\n", t.hasExc ? " (exc)" : "", r.why.c_str());
            }
        }
        filesRun++;
        totalTests += ran;
        totalPass += pass;
        totalStrict += strictPass;
        if (pass != ran) {
            filesFailing++;
        }
        if (!quiet || pass != ran) {
            printf("%-12s %5llu/%-5llu %s", name.c_str(), static_cast<unsigned long long>(pass),
                   static_cast<unsigned long long>(ran), pass == ran ? "ok" : "FAIL");
            if (strictPass != pass && pass == ran) {
                printf("  (all flags too: %llu)", static_cast<unsigned long long>(strictPass));
            }
            printf("\n");
        }
    }
    printf("files %d (failing %d), tests %llu, passed %llu (%.3f%%), passing with every flag compared %llu, revoked %llu\n",
           filesRun, filesFailing, static_cast<unsigned long long>(totalTests),
           static_cast<unsigned long long>(totalPass), totalTests ? 100.0 * totalPass / totalTests : 0.0,
           static_cast<unsigned long long>(totalStrict), static_cast<unsigned long long>(totalRevoked));
    return filesFailing ? 1 : 0;
}

// ---- hand-made protected mode tests -----------------------------------------------------------------------------
//
// The programs are assembled by hand into the byte arrays below. Memory map: real mode start-up code at 1000h, the GDT
// at 500h, the IDT at 600h, 32-bit code at 2000h and handlers above it, data at 3000h, the stack below 8000h.
// GDT: 08 = 32-bit code (base 0, 4 GB), 10 = 32-bit data (base 0, 4 GB), 18 = data with base 100000h and a limit of
// FFFFh pages, 20 = 16-bit code (base 0, 64 KB), 28 = an LDT at 700h, 30 = an expand-down stack segment.

struct Pm {
    TestBus bus{1 << 23};
    I386 cpu{bus};
    int failures = 0;
    int checks = 0;

    void Poke(uint32_t at, std::initializer_list<uint8_t> bytes) {
        for (uint8_t b : bytes) {
            bus.mem[at++] = b;
        }
    }
    void Poke(uint32_t at, const std::vector<uint8_t> &bytes) {
        for (uint8_t b : bytes) {
            bus.mem[at++] = b;
        }
    }
    void Poke32(uint32_t at, uint32_t v) {
        for (int i = 0; i < 4; i++) {
            bus.mem[at + i] = static_cast<uint8_t>(v >> (8 * i));
        }
    }
    uint32_t Peek32(uint32_t at) {
        return Rd32(&bus.mem[at]);
    }
    // A descriptor: base, limit (in the unit the granularity says), access byte, flags (G, D/B in the high nibble)
    void Desc(uint32_t table, int index, uint32_t base, uint32_t limit, uint8_t access, uint8_t flags) {
        uint8_t *d = &bus.mem[table + index * 8];
        d[0] = limit & 0xFF;
        d[1] = (limit >> 8) & 0xFF;
        d[2] = base & 0xFF;
        d[3] = (base >> 8) & 0xFF;
        d[4] = (base >> 16) & 0xFF;
        d[5] = access;
        d[6] = static_cast<uint8_t>(((limit >> 16) & 0xF) | (flags << 4));
        d[7] = (base >> 24) & 0xFF;
    }
    void Gate(int vector, uint16_t sel, uint32_t offset, uint8_t type) {
        uint8_t *d = &bus.mem[0x600 + vector * 8];
        d[0] = offset & 0xFF;
        d[1] = (offset >> 8) & 0xFF;
        d[2] = sel & 0xFF;
        d[3] = sel >> 8;
        d[4] = 0;
        d[5] = static_cast<uint8_t>(0x80 | type);
        d[6] = (offset >> 16) & 0xFF;
        d[7] = (offset >> 24) & 0xFF;
    }
    void Check(const char *what, uint64_t got, uint64_t want) {
        checks++;
        if (got != want) {
            failures++;
            printf("  FAIL %s: got %llx want %llx\n", what, static_cast<unsigned long long>(got),
                   static_cast<unsigned long long>(want));
        }
    }
    void Run(int maxSteps = 5000) {
        for (int i = 0; i < maxSteps && !cpu.Halted(); i++) {
            cpu.Step();
        }
    }
    void Steps(int n) {
        for (int i = 0; i < n; i++) {
            cpu.Step();
        }
    }
    // Real mode start-up at 1000h: LIDT, LGDT, set CR0.PE, far jump to `sel`:`target` (with a 32-bit operand size)
    void Begin(uint16_t sel = 0x08, uint32_t target = 0x2000) {
        bus.Clear();
        std::fill(bus.mem.begin(), bus.mem.begin() + 0x10000, 0);
        std::fill(bus.mem.begin() + 0x100000, bus.mem.begin() + 0x104000, 0);
        std::fill(bus.mem.begin() + 0x200000, bus.mem.begin() + 0x200100, 0);
        cpu.Reset();
        cpu.SetSegRealMode(I386::CS, 0);
        cpu.SetEip(0x1000);
        cpu.SetSegRealMode(I386::SS, 0);
        cpu.SetSegRealMode(I386::DS, 0);
        cpu.SetReg(I386::ESP, 0x7000);
        Desc(0x500, 1, 0, 0xFFFFF, 0x9A, 0xC);
        Desc(0x500, 2, 0, 0xFFFFF, 0x92, 0xC);
        Desc(0x500, 3, 0x100000, 0xFFFF, 0x92, 0x8);
        Desc(0x500, 4, 0, 0xFFFF, 0x9A, 0x0);
        Desc(0x500, 5, 0x700, 0xF, 0x82, 0x0);
        Desc(0x500, 6, 0, 0x0FFF, 0x96, 0x0);
        bus.mem[0x4F0] = 0x37;  // GDTR image: limit 37h, base 500h
        Poke32(0x4F2, 0x500);
        bus.mem[0x4E0] = 0xFF;  // IDTR image: limit 7FFh, base 600h
        bus.mem[0x4E1] = 0x07;
        Poke32(0x4E2, 0x600);
        Poke(0x1000, {0x0F, 0x01, 0x1E, 0xE0, 0x04,                   // lidt [04E0h]
                      0x0F, 0x01, 0x16, 0xF0, 0x04,                   // lgdt [04F0h]
                      0x0F, 0x20, 0xC0,                               // mov eax,cr0
                      0x0C, 0x01,                                     // or al,1
                      0x0F, 0x22, 0xC0,                               // mov cr0,eax
                      0x66, 0xEA, static_cast<uint8_t>(target), static_cast<uint8_t>(target >> 8),
                      static_cast<uint8_t>(target >> 16), static_cast<uint8_t>(target >> 24),
                      static_cast<uint8_t>(sel), static_cast<uint8_t>(sel >> 8)});  // jmp sel:target
    }
};

// The usual start of 32-bit code: ds = 10h, ss = 10h, es = 10h, esp = 8000h
const std::vector<uint8_t> kPrologue = {
    0xB8, 0x10, 0x00, 0x00, 0x00,  // mov eax,10h
    0x8E, 0xD8,                    // mov ds,eax
    0x8E, 0xC0,                    // mov es,eax
    0x8E, 0xD0,                    // mov ss,eax
    0xBC, 0x00, 0x80, 0x00, 0x00,  // mov esp,8000h
};

void TestEnter(Pm &pm) {
    printf("far jump into a 32-bit code segment; descriptor base, limit, granularity; a limit fault\n");
    pm.Begin();
    std::vector<uint8_t> code = kPrologue;
    const std::vector<uint8_t> body = {
        0xB8, 0x18, 0x00, 0x00, 0x00,                                 // mov eax,18h
        0x8E, 0xD8,                                                   // mov ds,eax   (base 100000h)
        0xA1, 0x00, 0x30, 0x00, 0x00,                                 // mov eax,[ds:3000h]   (physical 103000h)
        0xC7, 0x05, 0x04, 0x30, 0x00, 0x00, 0x78, 0x56, 0x34, 0x12,   // mov dword [ds:3004h],12345678h
        0x50,                                                         // push eax
        0xBB, 0x00, 0x00, 0x00, 0x70,                                 // mov ebx,70000000h
    };
    code.insert(code.end(), body.begin(), body.end());
    const uint32_t faulting = 0x2000 + static_cast<uint32_t>(code.size());
    code.insert(code.end(), {0x8B, 0x0B, 0xF4});                      // mov ecx,[ds:ebx]: past the limit (10000000h)
    pm.Poke(0x2000, code);
    pm.Poke32(0x103000, 0xCAFEF00D);
    pm.Gate(13, 0x08, 0x2100, 0xE);
    pm.Poke(0x2100, {0x5A, 0x59, 0x5B, 0x58, 0xF4});                  // pop edx (error), ecx (eip), ebx (cs), eax (flags)
    pm.Run();
    pm.Check("cr0.PE", pm.cpu.Cr(0) & 1, 1);
    pm.Check("cs selector", pm.cpu.Sel(I386::CS), 0x08);
    pm.Check("cs base 0, limit 4 GB", pm.cpu.SegLimit(I386::CS), 0xFFFFFFFFu);
    pm.Check("ds base", pm.cpu.SegBase(I386::DS), 0x100000);
    pm.Check("ds limit (granular)", pm.cpu.SegLimit(I386::DS), 0x0FFFFFFF);
    pm.Check("pushed on ss (32-bit)", pm.Peek32(0x7FFC), 0xCAFEF00D);
    pm.Check("write through ds base", pm.Peek32(0x103004), 0x12345678);
    pm.Check("accessed bit set", pm.bus.mem[0x500 + 3 * 8 + 5] & 1, 1);
    pm.Check("#GP error code", pm.cpu.Reg(I386::EDX), 0);
    pm.Check("#GP frame eip = the faulting instruction", pm.cpu.Reg(I386::ECX), faulting);
    pm.Check("#GP frame cs", pm.cpu.Reg(I386::EBX), 0x08);
    pm.Check("#GP interrupt gate: IF clear in the handler", pm.cpu.Eflags() & 0x200, 0);
    pm.Check("halted in the handler", pm.cpu.Eip(), 0x2105);
    pm.Check("esp back to before the frame", pm.cpu.Reg(I386::ESP), 0x7FFC);
}

void TestIntIret(Pm &pm) {
    printf("INT through interrupt, trap and 16-bit gates, IRETD and IRETW\n");
    pm.Begin();
    std::vector<uint8_t> code = kPrologue;
    const std::vector<uint8_t> body = {
        0xFB,                                    // sti
        0x31, 0xDB,                              // xor ebx,ebx
        0xCD, 0x30,                              // int 30h
        0x89, 0xE5,                              // mov ebp,esp   (esp restored)
        0xCD, 0x31,                              // int 31h
        0x89, 0xE6,                              // mov esi,esp
        0xCD, 0x33,                              // int 33h (a 16-bit gate: words are pushed)
        0x89, 0xE7,                              // mov edi,esp
        0xF4,
    };
    code.insert(code.end(), body.begin(), body.end());
    pm.Poke(0x2000, code);
    pm.Gate(0x30, 0x08, 0x2100, 0xE);  // 32-bit interrupt gate
    pm.Gate(0x31, 0x08, 0x2200, 0xF);  // 32-bit trap gate
    pm.Gate(0x33, 0x08, 0x2300, 0x6);  // 16-bit interrupt gate
    pm.Poke(0x2100, {0x9C, 0x59, 0xB8, 0xEF, 0xBE, 0x00, 0x00, 0xCF});  // pushfd; pop ecx; mov eax,0BEEFh; iretd
    pm.Poke(0x2200, {0x9C, 0x5A, 0xCF});                                 // pushfd; pop edx; iretd
    pm.Poke(0x2300, {0x43, 0x89, 0xE0, 0x66, 0xCF});                     // inc ebx; mov eax,esp; iretw
    pm.Run();
    pm.Check("int 30h handler ran", pm.cpu.Reg(I386::EAX) & 0xFFFF, (0x8000 - 6) & 0xFFFF); // esp in the 16-bit handler
    pm.Check("interrupt gate cleared IF", pm.cpu.Reg(I386::ECX) & 0x200, 0);
    pm.Check("esp after iretd", pm.cpu.Reg(I386::EBP), 0x8000);
    pm.Check("trap gate keeps IF", pm.cpu.Reg(I386::EDX) & 0x200, 0x200);
    pm.Check("esp after trap gate iretd", pm.cpu.Reg(I386::ESI), 0x8000);
    pm.Check("16-bit gate handler ran", pm.cpu.Reg(I386::EBX), 1);
    pm.Check("16-bit gate pushed three words", pm.cpu.Reg(I386::EAX), 0x8000 - 6);
    pm.Check("esp after the 16-bit iret", pm.cpu.Reg(I386::EDI), 0x8000);
    pm.Check("IF restored by iret", pm.cpu.Eflags() & 0x200, 0x200);
}

void TestSizes(Pm &pm) {
    printf("16-bit code segment default sizes, the LDT, a null selector, an expand-down segment\n");
    pm.Begin(0x20, 0x2000);
    pm.Desc(0x700, 1, 0x200000, 0xFF, 0x92, 0);  // the LDT's entry 1
    const std::vector<uint8_t> code = {
        0x66, 0xB8, 0xFF, 0xFF, 0x01, 0x00,    // mov eax,0001FFFFh (66: 32-bit operand in 16-bit code)
        0x40,                                  // inc ax (a 16-bit increment here)
        0x66, 0x89, 0xC1,                      // mov ecx,eax
        0x66, 0xBB, 0x11, 0x22, 0x33, 0x44,    // mov ebx,44332211h
        0xB8, 0x28, 0x00,                      // mov ax,28h
        0x0F, 0x00, 0xD0,                      // lldt ax
        0xB8, 0x0C, 0x00,                      // mov ax,0Ch (LDT entry 1)
        0x8E, 0xD8,                            // mov ds,ax
        0xA0, 0x10, 0x00,                      // mov al,[ds:10h]
        0x8C, 0xDA,                            // mov dx,ds
        0x89, 0xC6,                            // mov si,ax   (the byte read)
        0xB8, 0x30, 0x00,                      // mov ax,30h (the expand-down segment: offsets 1000h and up are valid)
        0x8E, 0xD0,                            // mov ss,ax
        0xBC, 0x00, 0x20,                      // mov sp,2000h
        0x68, 0x34, 0x12,                      // push 1234h (at 1FFEh)
        0xF4,
    };
    pm.Poke(0x2000, code);
    pm.Poke(0x200010, {0x5A});
    pm.Run();
    pm.Check("16-bit code: inc ax leaves the upper half", pm.cpu.Reg(I386::ECX), 0x00010000);
    pm.Check("66 prefix gives a 32-bit operand", pm.cpu.Reg(I386::EBX), 0x44332211);
    pm.Check("ldt: ds = 0Ch", pm.cpu.Reg(I386::EDX) & 0xFFFF, 0x0C);
    pm.Check("ldt: ds base", pm.cpu.SegBase(I386::DS), 0x200000);
    pm.Check("ldt: ds limit", pm.cpu.SegLimit(I386::DS), 0xFF);
    pm.Check("ldt: byte read", pm.cpu.Reg(I386::ESI) & 0xFFFF, 0x5A);
    pm.Check("expand-down ss: push at 1FFEh", pm.bus.mem[0x1FFE] | (pm.bus.mem[0x1FFF] << 8), 0x1234);
    pm.Check("halted at the end", pm.cpu.Halted(), 1);
}

void TestFaults(Pm &pm) {
    printf("faults and error codes, a trap gate, NMI and INTR waking a HLT\n");
    pm.Begin();
    std::vector<uint8_t> code = kPrologue;
    const std::vector<uint8_t> body = {
        0x31, 0xD2,                              // xor edx,edx
        0x31, 0xC0,                              // xor eax,eax
        0x8E, 0xE0,                              // mov fs,eax   (a null selector loads)
        0x64, 0x8B, 0x1D, 0x00, 0x01, 0x00, 0x00, // mov ebx,[fs:100h]  -> #GP(0): handler adds 7 to the return eip
        0xB8, 0x38, 0x00, 0x00, 0x00,            // mov eax,38h  (beyond the GDT)
        0x8E, 0xC0,                              // mov es,eax -> #GP(38h): handler adds 2
        0xB8, 0x28, 0x00, 0x00, 0x00,            // mov eax,28h  (the LDT descriptor: not a data segment)
        0x8E, 0xC0,                              // mov es,eax -> #GP(28h)
        0xBE, 0x01, 0x00, 0x00, 0x00,            // mov esi,1
        0x31, 0xC0,                              // xor eax,eax
        0xF7, 0xF0,                              // div eax -> #DE (a trap gate: its handler adds 2)
        0xBF, 0x02, 0x00, 0x00, 0x00,            // mov edi,2
        0xFB, 0xF4,                              // sti; hlt   (wait for the NMI)
        0xBA, 0x03, 0x00, 0x00, 0x00,            // mov edx,3
        0xFB, 0xF4,                              // sti; hlt   (wait for INTR)
        0xB9, 0x04, 0x00, 0x00, 0x00,            // mov ecx,4
        0xF4,
    };
    code.insert(code.end(), body.begin(), body.end());
    pm.Poke(0x2000, code);
    pm.Gate(13, 0x08, 0x2400, 0xE);
    pm.Gate(0, 0x08, 0x2800, 0xF);
    pm.Gate(0x20, 0x08, 0x2600, 0xE);
    pm.Gate(2, 0x08, 0x2700, 0xE);
    // #GP: pop eax (the error code) -> [3000h + 4 * count]; add the length of the instruction to the saved eip: the
    // handler reads it from the first byte of its own table (2400h + 40h + ...): 7, 2, 2
    pm.Poke(0x2440, {7, 2, 2});
    pm.Poke(0x2400, {0x58,                                                       // pop eax
                     0x8B, 0x1D, 0x00, 0x30, 0x00, 0x00,                         // mov ebx,[3000h]  (count)
                     0x89, 0x04, 0x9D, 0x04, 0x30, 0x00, 0x00,                   // mov [ebx*4+3004h],eax
                     0x0F, 0xB6, 0x83, 0x40, 0x24, 0x00, 0x00,                   // movzx eax,byte [ebx+2440h]
                     0x01, 0x04, 0x24,                                           // add [esp],eax
                     0xFF, 0x05, 0x00, 0x30, 0x00, 0x00,                         // inc dword [3000h]
                     0xCF});                                                     // iretd
    pm.Poke(0x2600, {0xFF, 0x05, 0x08, 0x31, 0x00, 0x00, 0xCF});               // inc dword [3108h]; iretd
    pm.Poke(0x2700, {0xFF, 0x05, 0x0C, 0x31, 0x00, 0x00, 0xCF});               // inc dword [310Ch]; iretd
    pm.Poke(0x2800, {0x83, 0x04, 0x24, 0x02, 0xCF});                             // add dword [esp],2; iretd
    pm.Run(3000);
    pm.Check("three #GPs taken", pm.Peek32(0x3000), 3);
    pm.Check("#GP error code (null selector use: 0)", pm.Peek32(0x3004), 0);
    pm.Check("#GP error code (selector 38h)", pm.Peek32(0x3008), 0x38);
    pm.Check("#GP error code (selector 28h)", pm.Peek32(0x300C), 0x28);
    pm.Check("resumed after the #GPs", pm.cpu.Reg(I386::ESI), 1);
    pm.Check("resumed after #DE (trap gate)", pm.cpu.Reg(I386::EDI), 2);
    pm.Check("halted at the first hlt", pm.cpu.Halted(), 1);
    pm.Check("not run past it", pm.cpu.Reg(I386::EDX), 0);
    pm.cpu.SetIrq(1, true);
    pm.cpu.SetIrq(1, false);
    pm.Steps(100);
    pm.Check("NMI ran its handler", pm.Peek32(0x310C), 1);
    pm.Check("execution went on after the first hlt", pm.cpu.Reg(I386::EDX), 3);
    pm.Check("halted at the second hlt", pm.cpu.Halted(), 1);
    pm.bus.irqVector = 0x20;
    pm.cpu.SetIrq(0, true);
    pm.Steps(60);
    pm.cpu.SetIrq(0, false);
    pm.Steps(100);
    pm.Check("INTR taken (IF set by sti)", pm.Peek32(0x3108) >= 1, 1);
    pm.Check("execution went on after the second hlt", pm.cpu.Reg(I386::ECX), 4);
}

int RunPm() {
    Pm pm;
    TestEnter(pm);
    TestIntIret(pm);
    TestSizes(pm);
    TestFaults(pm);
    printf("%d checks, %d failed\n", pm.checks, pm.failures);
    return pm.failures ? 1 : 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc >= 2 && !strcmp(argv[1], "suite")) {
        return RunSuite(argc, argv);
    }
    if (argc >= 2 && !strcmp(argv[1], "pm")) {
        return RunPm();
    }
    fprintf(stderr, "usage: i386test suite DIR [-v N] [-q] [-u] [OPCODE...] | i386test pm\n");
    return 2;
}
