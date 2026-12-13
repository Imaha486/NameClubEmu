// PrintClubEmu2 - Motorola 68000 interpreter
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "m68k.h"

namespace pc2 {

static inline uint32_t szMask(int s) { return s == 1 ? 0xFFu : s == 2 ? 0xFFFFu : 0xFFFFFFFFu; }
static inline uint32_t szMsb(int s)  { return s == 1 ? 0x80u : s == 2 ? 0x8000u : 0x80000000u; }
static inline int32_t sx8(uint32_t v)  { return (int32_t)(int8_t)v; }
static inline int32_t sx16(uint32_t v) { return (int32_t)(int16_t)v; }
static inline uint32_t sxs(uint32_t v, int s) { return s == 1 ? (uint32_t)sx8(v) : s == 2 ? (uint32_t)sx16(v) : v; }

void M68k::reset()
{
    SR = 0x2700;
    stopped_ = false;
    halted = false;
    SSP = rl(0);
    A[7] = SSP;
    PC = rl(4);
}

void M68k::setSR(uint16_t v)
{
    v &= 0xA71F;
    bool oldS = (SR & 0x2000) != 0, newS = (v & 0x2000) != 0;
    if (oldS && !newS) { SSP = A[7]; A[7] = USP; }
    else if (!oldS && newS) { USP = A[7]; A[7] = SSP; }
    SR = v;
}

bool M68k::cond(int cc) const
{
    switch (cc) {
    case 0: return true;
    case 1: return false;
    case 2: return !fC() && !fZ();
    case 3: return fC() || fZ();
    case 4: return !fC();
    case 5: return fC();
    case 6: return !fZ();
    case 7: return fZ();
    case 8: return !fV();
    case 9: return fV();
    case 10: return !fN();
    case 11: return fN();
    case 12: return fN() == fV();
    case 13: return fN() != fV();
    case 14: return !fZ() && fN() == fV();
    default: return fZ() || fN() != fV();
    }
}

void M68k::exception(int vec)
{
    uint16_t old = SR;
    setSR((uint16_t)((SR | 0x2000) & ~0x8000));
    push32(PC);
    push16(old);
    PC = rl((uint32_t)vec * 4);
    cyc_ += 34;
}

void M68k::illegal(int vec)
{
    PC -= 2;                       // stacked PC points at the offending opcode
    exception(vec);
}

void M68k::interrupt(int level)
{
    stopped_ = false;
    uint16_t old = SR;
    setSR((uint16_t)(((SR | 0x2000) & ~0x8000 & ~0x0700) | (level << 8)));
    push32(PC);
    push16(old);
    int v = bus_->irqAck(level);
    if (v < 0) v = 24 + level;
    PC = rl((uint32_t)v * 4);
    cyc_ += 44;
}

int64_t M68k::run(int64_t cycles)
{
    cyc_ = 0;
    if (halted) { totalCycles += cycles; return cycles; }
    while (cyc_ < cycles) {
        int mask = (SR >> 8) & 7;
        if (ipl_ > mask) { interrupt(ipl_); continue; }
        if (stopped_) { cyc_ = cycles; break; }
        step();
    }
    totalCycles += cyc_;
    return cyc_;
}

void M68k::step()
{
    uint32_t pc = PC;
    uint16_t op = rw(pc);
    if (traceHook) traceHook(*this, pc, op);
    PC = pc + 2;                 // the opcode fetch counted its 4 clocks in rw()
    execute(op);
}

// ---------------------------------------------------------------------------
// Effective addresses
// ---------------------------------------------------------------------------
M68k::EA M68k::decodeEA(int mode, int reg, int size)
{
    EA e{2, 0, 0, reg};
    switch (mode) {
    case 0: e.kind = 0; return e;
    case 1: e.kind = 1; return e;
    case 2: e.addr = A[reg]; return e;
    case 3: e.addr = A[reg]; A[reg] += (size == 1 && reg == 7) ? 2 : size; return e;
    case 4: A[reg] -= (size == 1 && reg == 7) ? 2 : size; e.addr = A[reg]; cyc_ += 2; return e;
    case 5: e.addr = A[reg] + (uint32_t)sx16(fetch16()); return e;
    case 6: {
        uint16_t ext = fetch16();
        uint32_t idx = (ext & 0x8000) ? A[(ext >> 12) & 7] : D[(ext >> 12) & 7];
        if (!(ext & 0x800)) idx = (uint32_t)sx16(idx);
        e.addr = A[reg] + idx + (uint32_t)sx8(ext);
        cyc_ += 2;
        return e;
    }
    default:
        switch (reg) {
        case 0: e.addr = (uint32_t)sx16(fetch16()); return e;
        case 1: e.addr = fetch32(); return e;
        case 2: { uint32_t base = PC; e.addr = base + (uint32_t)sx16(fetch16()); return e; }
        case 3: {
            uint32_t base = PC;
            uint16_t ext = fetch16();
            uint32_t idx = (ext & 0x8000) ? A[(ext >> 12) & 7] : D[(ext >> 12) & 7];
            if (!(ext & 0x800)) idx = (uint32_t)sx16(idx);
            e.addr = base + idx + (uint32_t)sx8(ext);
            cyc_ += 2;
            return e;
        }
        case 4:
            e.kind = 3;
            if (size == 4) e.imm = fetch32();
            else { e.imm = fetch16(); if (size == 1) e.imm &= 0xFF; }
            return e;
        }
    }
    e.kind = 3; e.imm = 0;
    return e;
}

uint32_t M68k::readEA(const EA& e, int size)
{
    switch (e.kind) {
    case 0: return D[e.reg] & szMask(size);
    case 1: return A[e.reg] & szMask(size);
    case 3: return e.imm;
    default:
        if (size == 1) return rb(e.addr);
        if (size == 2) return rw(e.addr);
        return rl(e.addr);
    }
}

void M68k::writeEA(const EA& e, int size, uint32_t v)
{
    switch (e.kind) {
    case 0: D[e.reg] = (D[e.reg] & ~szMask(size)) | (v & szMask(size)); return;
    case 1: A[e.reg] = v; return;
    case 3: return;
    default:
        if (size == 1) wb(e.addr, (uint8_t)v);
        else if (size == 2) ww(e.addr, (uint16_t)v);
        else wl(e.addr, v);
    }
}

// ---------------------------------------------------------------------------
// Flags
// ---------------------------------------------------------------------------
void M68k::flagsLogic(uint32_t r, int size)
{
    r &= szMask(size);
    uint16_t f = SR & ~0x0Fu;
    if (r == 0) f |= 4;
    if (r & szMsb(size)) f |= 8;
    SR = f;
}

uint32_t M68k::doAdd(uint32_t s, uint32_t d, int size, bool withX, bool setX)
{
    uint32_t m = szMask(size), msb = szMsb(size);
    s &= m; d &= m;
    uint64_t r64 = (uint64_t)s + d + ((withX && fX()) ? 1 : 0);
    uint32_t r = (uint32_t)r64 & m;
    bool c = (r64 >> (size * 8)) & 1;
    bool v = ((s ^ r) & (d ^ r) & msb) != 0;
    uint16_t f = SR & ~(setX ? 0x1Fu : 0x0Fu);
    if (withX) { if (r == 0) f |= (SR & 4); } else if (r == 0) f |= 4;
    if (r & msb) f |= 8;
    if (v) f |= 2;
    if (c) { f |= 1; if (setX) f |= 0x10; }
    SR = f;
    return r;
}

uint32_t M68k::doSub(uint32_t s, uint32_t d, int size, bool withX, bool setX, bool isCmp)
{
    (void)isCmp;
    uint32_t m = szMask(size), msb = szMsb(size);
    s &= m; d &= m;
    uint64_t r64 = (uint64_t)d - s - ((withX && fX()) ? 1 : 0);
    uint32_t r = (uint32_t)r64 & m;
    bool c = (r64 >> (size * 8)) & 1;
    bool v = ((s ^ d) & (r ^ d) & msb) != 0;
    uint16_t f = SR & ~(setX ? 0x1Fu : 0x0Fu);
    if (withX) { if (r == 0) f |= (SR & 4); } else if (r == 0) f |= 4;
    if (r & msb) f |= 8;
    if (v) f |= 2;
    if (c) { f |= 1; if (setX) f |= 0x10; }
    SR = f;
    return r;
}

static const int kSizeFromBits[4] = { 1, 2, 4, 0 };

// ---------------------------------------------------------------------------
// Dispatcher
// ---------------------------------------------------------------------------
void M68k::execute(uint16_t op)
{
    switch (op >> 12) {
    case 0x0: opGroup0(op); return;
    case 0x1: case 0x2: case 0x3: opMove(op); return;
    case 0x4: opGroup4(op); return;
    case 0x5: opGroup5(op); return;
    case 0x6: opGroup6(op); return;
    case 0x7: {
        if (op & 0x100) { illegal(); return; }
        uint32_t v = (uint32_t)sx8(op & 0xFF);
        D[(op >> 9) & 7] = v;
        flagsLogic(v, 4);
        return; }
    case 0x8: opGroup8(op); return;
    case 0x9: opGroup9D(op, false); return;
    case 0xA: illegal(10); return;
    case 0xB: opGroupB(op); return;
    case 0xC: opGroupC(op); return;
    case 0xD: opGroup9D(op, true); return;
    case 0xE: opGroupE(op); return;
    default: illegal(11); return;
    }
}

// ---- group 0: immediate ops, bit ops, MOVEP ----
void M68k::opGroup0(uint16_t op)
{
    int mode = (op >> 3) & 7, reg = op & 7;
    if ((op & 0x138) == 0x108) {                       // MOVEP
        int dreg = (op >> 9) & 7;
        uint32_t addr = A[reg] + (uint32_t)sx16(fetch16());
        switch ((op >> 6) & 7) {
        case 4: D[dreg] = (D[dreg] & 0xFFFF0000u) | (uint32_t)rb(addr) << 8 | rb(addr + 2); break;
        case 5: D[dreg] = (uint32_t)rb(addr) << 24 | (uint32_t)rb(addr + 2) << 16 | (uint32_t)rb(addr + 4) << 8 | rb(addr + 6); break;
        case 6: wb(addr, (uint8_t)(D[dreg] >> 8)); wb(addr + 2, (uint8_t)D[dreg]); break;
        case 7: wb(addr, (uint8_t)(D[dreg] >> 24)); wb(addr + 2, (uint8_t)(D[dreg] >> 16));
                wb(addr + 4, (uint8_t)(D[dreg] >> 8)); wb(addr + 6, (uint8_t)D[dreg]); break;
        }
        return;
    }
    bool bitop = (op & 0x100) || ((op >> 9) & 7) == 4;
    if (bitop) {
        uint32_t bit;
        if (op & 0x100) bit = D[(op >> 9) & 7];
        else bit = fetch16() & 0xFF;
        int type = (op >> 6) & 3;          // 0 BTST 1 BCHG 2 BCLR 3 BSET
        if (mode == 0) {
            bit &= 31;
            uint32_t m = 1u << bit;
            SR = (uint16_t)((SR & ~4u) | ((D[reg] & m) ? 0 : 4));
            if (type == 1) D[reg] ^= m; else if (type == 2) D[reg] &= ~m; else if (type == 3) D[reg] |= m;
            cyc_ += 2;
        } else {
            bit &= 7;
            EA e = decodeEA(mode, reg, 1);
            uint8_t v = (uint8_t)readEA(e, 1);
            uint8_t m = (uint8_t)(1u << bit);
            SR = (uint16_t)((SR & ~4u) | ((v & m) ? 0 : 4));
            if (type == 1) writeEA(e, 1, v ^ m);
            else if (type == 2) writeEA(e, 1, v & ~m);
            else if (type == 3) writeEA(e, 1, v | m);
        }
        return;
    }
    int kind = (op >> 9) & 7;
    int sz = (op >> 6) & 3;
    // to CCR / SR
    if ((op & 0xFF) == 0x3C || (op & 0xFF) == 0x7C) {
        uint16_t imm = fetch16();
        bool toSR = (op & 0xFF) == 0x7C;
        if (toSR && !(SR & 0x2000)) { illegal(8); return; }
        uint16_t cur = SR;
        uint16_t v;
        switch (kind) {
        case 0: v = cur | imm; break;
        case 1: v = cur & imm; break;
        case 5: v = cur ^ imm; break;
        default: illegal(); return;
        }
        if (toSR) setSR(v); else SR = (uint16_t)((cur & 0xFF00) | (v & 0x1F));
        return;
    }
    if (sz == 3) { illegal(); return; }
    int size = kSizeFromBits[sz];
    uint32_t imm = size == 4 ? fetch32() : (fetch16() & szMask(size));
    EA e = decodeEA(mode, reg, size);
    uint32_t d = readEA(e, size);
    switch (kind) {
    case 0: { uint32_t r = d | imm; flagsLogic(r, size); writeEA(e, size, r); break; }   // ORI
    case 1: { uint32_t r = d & imm; flagsLogic(r, size); writeEA(e, size, r); break; }   // ANDI
    case 2: writeEA(e, size, doSub(imm, d, size, false, true, false)); break;            // SUBI
    case 3: writeEA(e, size, doAdd(imm, d, size, false, true)); break;                   // ADDI
    case 5: { uint32_t r = d ^ imm; flagsLogic(r, size); writeEA(e, size, r); break; }   // EORI
    case 6: doSub(imm, d, size, false, false, true); break;                              // CMPI
    default: illegal(); break;
    }
}

// ---- MOVE / MOVEA ----
void M68k::opMove(uint16_t op)
{
    int size = (op >> 12) == 1 ? 1 : (op >> 12) == 3 ? 2 : 4;
    EA s = decodeEA((op >> 3) & 7, op & 7, size);
    uint32_t v = readEA(s, size);
    int dmode = (op >> 6) & 7, dreg = (op >> 9) & 7;
    if (dmode == 1) {                                   // MOVEA
        if (size == 1) { illegal(); return; }
        A[dreg] = size == 2 ? (uint32_t)sx16(v) : v;
        return;
    }
    EA d = decodeEA(dmode, dreg, size);
    flagsLogic(v, size);
    writeEA(d, size, v);
}

// ---- MOVEM ----
void M68k::opMovem(uint16_t op)
{
    uint16_t mask = fetch16();
    int size = (op & 0x40) ? 4 : 2;
    int mode = (op >> 3) & 7, reg = op & 7;
    if (op & 0x400) {                                   // memory -> registers
        uint32_t addr;
        if (mode == 3) addr = A[reg];
        else { EA e = decodeEA(mode, reg, size); addr = e.addr; }
        for (int i = 0; i < 16; i++) {
            if (!(mask & (1 << i))) continue;
            uint32_t v = size == 2 ? (uint32_t)sx16(rw(addr)) : rl(addr);
            if (i < 8) D[i] = v; else A[i - 8] = v;
            addr += size;
        }
        if (mode == 3) A[reg] = addr;
    } else {                                            // registers -> memory
        if (mode == 4) {
            uint32_t addr = A[reg];
            for (int i = 0; i < 16; i++) {
                if (!(mask & (1 << i))) continue;
                int r = 15 - i;
                uint32_t v = r < 8 ? D[r] : A[r - 8];
                addr -= size;
                if (size == 2) ww(addr, (uint16_t)v); else wl(addr, v);
            }
            A[reg] = addr;
        } else {
            EA e = decodeEA(mode, reg, size);
            uint32_t addr = e.addr;
            for (int i = 0; i < 16; i++) {
                if (!(mask & (1 << i))) continue;
                uint32_t v = i < 8 ? D[i] : A[i - 8];
                if (size == 2) ww(addr, (uint16_t)v); else wl(addr, v);
                addr += size;
            }
        }
    }
}

// ---- group 4: miscellaneous ----
void M68k::opGroup4(uint16_t op)
{
    int mode = (op >> 3) & 7, reg = op & 7;
    if ((op & 0x1C0) == 0x1C0) {                        // LEA
        EA e = decodeEA(mode, reg, 4);
        A[(op >> 9) & 7] = e.addr;
        return;
    }
    if ((op & 0x1C0) == 0x180) {                        // CHK.W
        EA e = decodeEA(mode, reg, 2);
        int16_t bound = (int16_t)readEA(e, 2);
        int16_t v = (int16_t)D[(op >> 9) & 7];
        if (v < 0) { SR |= 8; exception(6); }
        else if (v > bound) { SR &= ~8u; exception(6); }
        return;
    }
    int sz = (op >> 6) & 3;
    switch ((op >> 8) & 0xF) {
    case 0x0:
        if (sz == 3) {                                  // MOVE from SR
            EA e = decodeEA(mode, reg, 2);
            writeEA(e, 2, SR);
        } else {                                        // NEGX
            int size = kSizeFromBits[sz];
            EA e = decodeEA(mode, reg, size);
            writeEA(e, size, doSub(readEA(e, size), 0, size, true, true, false));
        }
        return;
    case 0x2:
        if (sz == 3) { illegal(); return; }
        {   int size = kSizeFromBits[sz];               // CLR
            EA e = decodeEA(mode, reg, size);
            writeEA(e, size, 0);
            SR = (uint16_t)((SR & ~0x0Fu) | 4);
        }
        return;
    case 0x4:
        if (sz == 3) {                                  // MOVE to CCR
            EA e = decodeEA(mode, reg, 2);
            SR = (uint16_t)((SR & 0xFF00) | (readEA(e, 2) & 0x1F));
        } else {                                        // NEG
            int size = kSizeFromBits[sz];
            EA e = decodeEA(mode, reg, size);
            writeEA(e, size, doSub(readEA(e, size), 0, size, false, true, false));
        }
        return;
    case 0x6:
        if (sz == 3) {                                  // MOVE to SR
            if (!(SR & 0x2000)) { illegal(8); return; }
            EA e = decodeEA(mode, reg, 2);
            setSR((uint16_t)readEA(e, 2));
        } else {                                        // NOT
            int size = kSizeFromBits[sz];
            EA e = decodeEA(mode, reg, size);
            uint32_t r = ~readEA(e, size);
            flagsLogic(r, size);
            writeEA(e, size, r);
        }
        return;
    case 0x8:
        switch (sz) {
        case 0: {                                       // NBCD
            EA e = decodeEA(mode, reg, 1);
            uint8_t d = (uint8_t)readEA(e, 1);
            int x = fX() ? 1 : 0;
            int lo = -(d & 0xF) - x, hi = -(d >> 4);
            if (lo < 0) { lo += 10; hi -= 1; }
            bool c = false;
            if (hi < 0) { hi += 10; c = true; }
            uint8_t r = (uint8_t)(((hi & 0xF) << 4) | (lo & 0xF));
            if (d == 0 && x == 0) { r = 0; c = false; }
            uint16_t f = SR & ~0x11u;
            if (c) f |= 0x11;
            if (r) f &= ~4u;
            SR = f;
            writeEA(e, 1, r);
            return; }
        case 1:
            if (mode == 0) {                            // SWAP
                D[reg] = (D[reg] << 16) | (D[reg] >> 16);
                flagsLogic(D[reg], 4);
            } else {                                    // PEA
                EA e = decodeEA(mode, reg, 4);
                push32(e.addr);
            }
            return;
        case 2:
            if (mode == 0) {                            // EXT.W
                D[reg] = (D[reg] & 0xFFFF0000u) | ((uint32_t)sx8(D[reg]) & 0xFFFF);
                flagsLogic(D[reg], 2);
            } else opMovem(op);
            return;
        case 3:
            if (mode == 0) {                            // EXT.L
                D[reg] = (uint32_t)sx16(D[reg]);
                flagsLogic(D[reg], 4);
            } else opMovem(op);
            return;
        }
        return;
    case 0xA:
        if (op == 0x4AFC) { illegal(); return; }
        if (sz == 3) {                                  // TAS
            EA e = decodeEA(mode, reg, 1);
            uint8_t v = (uint8_t)readEA(e, 1);
            flagsLogic(v, 1);
            writeEA(e, 1, v | 0x80);
        } else {                                        // TST
            int size = kSizeFromBits[sz];
            EA e = decodeEA(mode, reg, size);
            flagsLogic(readEA(e, size), size);
        }
        return;
    case 0xC:
        if (sz >= 2) { opMovem(op); return; }
        illegal();
        return;
    case 0xE:
        if ((op & 0xF0) == 0x40) { exception(32 + (op & 15)); return; }      // TRAP
        if ((op & 0xF8) == 0x50) {                                          // LINK
            int16_t d = (int16_t)fetch16();
            push32(A[reg]);
            A[reg] = A[7];
            A[7] += (uint32_t)(int32_t)d;
            return;
        }
        if ((op & 0xF8) == 0x58) { A[7] = A[reg]; A[reg] = pop32(); return; } // UNLK
        if ((op & 0xF0) == 0x60) {                                          // MOVE USP
            if (!(SR & 0x2000)) { illegal(8); return; }
            if (op & 8) A[reg] = USP; else USP = A[reg];
            return;
        }
        switch (op) {
        case 0x4E70: if (!(SR & 0x2000)) { illegal(8); return; } cyc_ += 128; return;  // RESET
        case 0x4E71: return;                                                 // NOP
        case 0x4E72: {                                                       // STOP
            if (!(SR & 0x2000)) { illegal(8); return; }
            uint16_t v = fetch16();
            setSR(v);
            stopped_ = true;
            return; }
        case 0x4E73: {                                                       // RTE
            if (!(SR & 0x2000)) { illegal(8); return; }
            uint16_t s = pop16();
            uint32_t p = pop32();
            setSR(s); PC = p;
            return; }
        case 0x4E75: PC = pop32(); return;                                   // RTS
        case 0x4E76: if (fV()) exception(7); return;                         // TRAPV
        case 0x4E77: { uint16_t c = pop16(); SR = (uint16_t)((SR & 0xFF00) | (c & 0x1F)); PC = pop32(); return; } // RTR
        }
        if ((op & 0xC0) == 0x80) { EA e = decodeEA(mode, reg, 4); push32(PC); PC = e.addr; return; }  // JSR
        if ((op & 0xC0) == 0xC0) { EA e = decodeEA(mode, reg, 4); PC = e.addr; return; }              // JMP
        illegal();
        return;
    default:
        illegal();
        return;
    }
}

// ---- group 5: ADDQ/SUBQ/Scc/DBcc ----
void M68k::opGroup5(uint16_t op)
{
    int mode = (op >> 3) & 7, reg = op & 7;
    int sz = (op >> 6) & 3;
    if (sz == 3) {
        int cc = (op >> 8) & 15;
        if (mode == 1) {                                // DBcc
            int16_t disp = (int16_t)fetch16();
            if (!cond(cc)) {
                uint16_t w = (uint16_t)(D[reg] - 1);
                D[reg] = (D[reg] & 0xFFFF0000u) | w;
                if (w != 0xFFFF) PC = PC - 2 + (uint32_t)(int32_t)disp;
                cyc_ += 2;
            }
        } else {                                        // Scc
            EA e = decodeEA(mode, reg, 1);
            writeEA(e, 1, cond(cc) ? 0xFF : 0x00);
        }
        return;
    }
    int size = kSizeFromBits[sz];
    uint32_t data = (op >> 9) & 7; if (data == 0) data = 8;
    if (mode == 1) {                                    // address register: no flags, full width
        if (op & 0x100) A[reg] -= data; else A[reg] += data;
        return;
    }
    EA e = decodeEA(mode, reg, size);
    uint32_t d = readEA(e, size);
    writeEA(e, size, (op & 0x100) ? doSub(data, d, size, false, true, false) : doAdd(data, d, size, false, true));
}

// ---- group 6: Bcc/BRA/BSR ----
void M68k::opGroup6(uint16_t op)
{
    int cc = (op >> 8) & 15;
    uint32_t base = PC;
    int32_t disp = sx8(op & 0xFF);
    if ((op & 0xFF) == 0) disp = sx16(fetch16());
    if (cc == 1) {                                      // BSR
        push32(PC);
        PC = base + (uint32_t)disp;
        return;
    }
    if (cond(cc)) { PC = base + (uint32_t)disp; cyc_ += 2; }
}

// ---- group 8: OR/DIVU/DIVS/SBCD ----
void M68k::opGroup8(uint16_t op)
{
    int mode = (op >> 3) & 7, reg = op & 7, dreg = (op >> 9) & 7;
    int opm = (op >> 6) & 7;
    if (opm == 3 || opm == 7) {                         // DIVU / DIVS
        EA e = decodeEA(mode, reg, 2);
        uint32_t src = readEA(e, 2);
        if (src == 0) { exception(5); return; }
        cyc_ += 136;
        if (opm == 3) {
            uint32_t q = D[dreg] / src, r = D[dreg] % src;
            if (q > 0xFFFF) { SR = (uint16_t)((SR & ~0x0Fu) | 2); return; }
            D[dreg] = (r << 16) | q;
            flagsLogic(q, 2);
        } else {
            int32_t dv = (int32_t)D[dreg], sv = sx16(src);
            if (dv == INT32_MIN && sv == -1) { SR = (uint16_t)((SR & ~0x0Fu) | 2); return; }
            int32_t q = dv / sv, r = dv % sv;
            if (q > 32767 || q < -32768) { SR = (uint16_t)((SR & ~0x0Fu) | 2); return; }
            D[dreg] = ((uint32_t)(r & 0xFFFF) << 16) | ((uint32_t)q & 0xFFFF);
            flagsLogic((uint32_t)q, 2);
        }
        return;
    }
    if ((op & 0x1F0) == 0x100) {                        // SBCD
        uint8_t s, d; uint32_t addr = 0;
        if (op & 8) { A[reg] -= (reg == 7) ? 2 : 1; s = rb(A[reg]); A[dreg] -= (dreg == 7) ? 2 : 1; addr = A[dreg]; d = rb(addr); }
        else { s = (uint8_t)D[reg]; d = (uint8_t)D[dreg]; }
        int x = fX() ? 1 : 0;
        int lo = (d & 0xF) - (s & 0xF) - x, hi = (d >> 4) - (s >> 4);
        if (lo < 0) { lo += 10; hi -= 1; }
        bool c = false;
        if (hi < 0) { hi += 10; c = true; }
        uint8_t r = (uint8_t)(((hi & 0xF) << 4) | (lo & 0xF));
        uint16_t f = SR & ~0x11u;
        if (c) f |= 0x11;
        if (r) f &= ~4u;
        SR = f;
        if (op & 8) wb(addr, r); else D[dreg] = (D[dreg] & 0xFFFFFF00u) | r;
        return;
    }
    int size = kSizeFromBits[opm & 3];
    EA e = decodeEA(mode, reg, size);
    if (opm & 4) {                                      // Dn | <ea> -> <ea>
        uint32_t r = readEA(e, size) | D[dreg];
        flagsLogic(r, size);
        writeEA(e, size, r);
    } else {
        uint32_t r = readEA(e, size) | D[dreg];
        flagsLogic(r, size);
        D[dreg] = (D[dreg] & ~szMask(size)) | (r & szMask(size));
    }
}

// ---- group 9/D: SUB/ADD ----
void M68k::opGroup9D(uint16_t op, bool add)
{
    int mode = (op >> 3) & 7, reg = op & 7, dreg = (op >> 9) & 7;
    int opm = (op >> 6) & 7;
    if (opm == 3 || opm == 7) {                         // SUBA / ADDA
        int size = opm == 3 ? 2 : 4;
        EA e = decodeEA(mode, reg, size);
        uint32_t v = sxs(readEA(e, size), size);
        if (add) A[dreg] += v; else A[dreg] -= v;
        return;
    }
    int size = kSizeFromBits[opm & 3];
    if ((op & 0x130) == 0x100) {                        // SUBX / ADDX
        if (op & 8) {
            A[reg] -= (size == 1 && reg == 7) ? 2 : size;
            uint32_t s = size == 1 ? rb(A[reg]) : size == 2 ? rw(A[reg]) : rl(A[reg]);
            A[dreg] -= (size == 1 && dreg == 7) ? 2 : size;
            uint32_t a = A[dreg];
            uint32_t d = size == 1 ? rb(a) : size == 2 ? rw(a) : rl(a);
            uint32_t r = add ? doAdd(s, d, size, true, true) : doSub(s, d, size, true, true, false);
            if (size == 1) wb(a, (uint8_t)r); else if (size == 2) ww(a, (uint16_t)r); else wl(a, r);
        } else {
            uint32_t r = add ? doAdd(D[reg], D[dreg], size, true, true) : doSub(D[reg], D[dreg], size, true, true, false);
            D[dreg] = (D[dreg] & ~szMask(size)) | r;
        }
        return;
    }
    EA e = decodeEA(mode, reg, size);
    if (opm & 4) {                                      // <ea> op Dn -> <ea>
        uint32_t d = readEA(e, size);
        uint32_t r = add ? doAdd(D[dreg], d, size, false, true) : doSub(D[dreg], d, size, false, true, false);
        writeEA(e, size, r);
    } else {
        uint32_t s = readEA(e, size);
        uint32_t r = add ? doAdd(s, D[dreg], size, false, true) : doSub(s, D[dreg], size, false, true, false);
        D[dreg] = (D[dreg] & ~szMask(size)) | r;
    }
}

// ---- group B: CMP/CMPA/CMPM/EOR ----
void M68k::opGroupB(uint16_t op)
{
    int mode = (op >> 3) & 7, reg = op & 7, dreg = (op >> 9) & 7;
    int opm = (op >> 6) & 7;
    if (opm == 3 || opm == 7) {                         // CMPA
        int size = opm == 3 ? 2 : 4;
        EA e = decodeEA(mode, reg, size);
        doSub(sxs(readEA(e, size), size), A[dreg], 4, false, false, true);
        return;
    }
    int size = kSizeFromBits[opm & 3];
    if (opm & 4) {
        if (mode == 1) {                                // CMPM (Ay)+,(Ax)+
            uint32_t sa = A[reg]; A[reg] += (size == 1 && reg == 7) ? 2 : size;
            uint32_t da = A[dreg]; A[dreg] += (size == 1 && dreg == 7) ? 2 : size;
            uint32_t s = size == 1 ? rb(sa) : size == 2 ? rw(sa) : rl(sa);
            uint32_t d = size == 1 ? rb(da) : size == 2 ? rw(da) : rl(da);
            doSub(s, d, size, false, false, true);
            return;
        }
        EA e = decodeEA(mode, reg, size);               // EOR
        uint32_t r = readEA(e, size) ^ D[dreg];
        flagsLogic(r, size);
        writeEA(e, size, r);
        return;
    }
    EA e = decodeEA(mode, reg, size);                   // CMP
    doSub(readEA(e, size), D[dreg], size, false, false, true);
}

// ---- group C: AND/MULU/MULS/ABCD/EXG ----
void M68k::opGroupC(uint16_t op)
{
    int mode = (op >> 3) & 7, reg = op & 7, dreg = (op >> 9) & 7;
    int opm = (op >> 6) & 7;
    if (opm == 3 || opm == 7) {                         // MULU / MULS
        EA e = decodeEA(mode, reg, 2);
        uint32_t s = readEA(e, 2);
        uint32_t r = opm == 3 ? (uint32_t)(uint16_t)D[dreg] * (uint16_t)s
                              : (uint32_t)(sx16(D[dreg]) * sx16(s));
        D[dreg] = r;
        flagsLogic(r, 4);
        cyc_ += 34;
        return;
    }
    if ((op & 0x1F0) == 0x100) {                        // ABCD
        uint8_t s, d; uint32_t addr = 0;
        if (op & 8) { A[reg] -= (reg == 7) ? 2 : 1; s = rb(A[reg]); A[dreg] -= (dreg == 7) ? 2 : 1; addr = A[dreg]; d = rb(addr); }
        else { s = (uint8_t)D[reg]; d = (uint8_t)D[dreg]; }
        int x = fX() ? 1 : 0;
        int lo = (d & 0xF) + (s & 0xF) + x, hi = (d >> 4) + (s >> 4);
        if (lo > 9) { lo -= 10; hi += 1; }
        bool c = false;
        if (hi > 9) { hi -= 10; c = true; }
        uint8_t r = (uint8_t)(((hi & 0xF) << 4) | (lo & 0xF));
        uint16_t f = SR & ~0x11u;
        if (c) f |= 0x11;
        if (r) f &= ~4u;
        SR = f;
        if (op & 8) wb(addr, r); else D[dreg] = (D[dreg] & 0xFFFFFF00u) | r;
        return;
    }
    if ((op & 0x1F8) == 0x140) { uint32_t t = D[dreg]; D[dreg] = D[reg]; D[reg] = t; return; }   // EXG Dx,Dy
    if ((op & 0x1F8) == 0x148) { uint32_t t = A[dreg]; A[dreg] = A[reg]; A[reg] = t; return; }   // EXG Ax,Ay
    if ((op & 0x1F8) == 0x188) { uint32_t t = D[dreg]; D[dreg] = A[reg]; A[reg] = t; return; }   // EXG Dx,Ay
    int size = kSizeFromBits[opm & 3];
    EA e = decodeEA(mode, reg, size);
    uint32_t r = readEA(e, size) & D[dreg];
    flagsLogic(r, size);
    if (opm & 4) writeEA(e, size, r);
    else D[dreg] = (D[dreg] & ~szMask(size)) | (r & szMask(size));
}

// ---- group E: shifts and rotates ----
void M68k::opGroupE(uint16_t op)
{
    int sz = (op >> 6) & 3;
    bool left = (op & 0x100) != 0;
    int type, size, count;
    EA e{0, 0, 0, op & 7};
    uint32_t v;
    if (sz == 3) {                                      // memory, shift by one, word
        type = (op >> 9) & 3;
        size = 2; count = 1;
        e = decodeEA((op >> 3) & 7, op & 7, 2);
        v = readEA(e, 2);
    } else {
        type = (op >> 3) & 3;
        size = kSizeFromBits[sz];
        if (op & 0x20) count = (int)(D[(op >> 9) & 7] & 63);
        else { count = (op >> 9) & 7; if (count == 0) count = 8; }
        e.kind = 0; e.reg = op & 7;
        v = D[op & 7] & szMask(size);
    }
    uint32_t m = szMask(size), msb = szMsb(size);
    int bits = size * 8;
    uint16_t f = SR & 0x10;                            // keep X by default
    bool c = false, vflag = false;
    cyc_ += 2 + 2 * count;
    switch (type) {
    case 0:                                            // AS
        if (count == 0) { c = false; break; }
        if (left) {
            for (int i = 0; i < count; i++) {
                c = (v & msb) != 0;
                uint32_t nv = (v << 1) & m;
                if ((nv & msb) != (v & msb)) vflag = true;
                v = nv;
            }
        } else {
            for (int i = 0; i < count; i++) {
                c = (v & 1) != 0;
                v = ((v >> 1) | (v & msb)) & m;
            }
        }
        f = c ? 0x10 : 0;
        break;
    case 1:                                            // LS
        if (count == 0) { c = false; break; }
        for (int i = 0; i < count; i++) {
            if (left) { c = (v & msb) != 0; v = (v << 1) & m; }
            else { c = (v & 1) != 0; v >>= 1; }
        }
        f = c ? 0x10 : 0;
        break;
    case 2: {                                          // ROX
        bool x = fX();
        if (count == 0) { c = x; break; }
        for (int i = 0; i < count; i++) {
            if (left) { bool out = (v & msb) != 0; v = ((v << 1) | (x ? 1 : 0)) & m; x = out; }
            else { bool out = (v & 1) != 0; v = (v >> 1) | (x ? msb : 0); x = out; }
        }
        c = x;
        f = x ? 0x10 : 0;
        break; }
    case 3:                                            // RO
        if (count == 0) { c = false; break; }
        for (int i = 0; i < count; i++) {
            if (left) { c = (v & msb) != 0; v = ((v << 1) | (c ? 1 : 0)) & m; }
            else { c = (v & 1) != 0; v = (v >> 1) | (c ? msb : 0); }
        }
        break;
    }
    (void)bits;
    uint16_t nf = (uint16_t)((SR & 0xFF00) | f);
    if ((v & m) == 0) nf |= 4;
    if (v & msb) nf |= 8;
    if (vflag) nf |= 2;
    if (c) nf |= 1;
    SR = nf;
    if (sz == 3) writeEA(e, 2, v);
    else D[op & 7] = (D[op & 7] & ~m) | (v & m);
}

} // namespace pc2
