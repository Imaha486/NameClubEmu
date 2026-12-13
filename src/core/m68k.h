// PrintClubEmu2 - Motorola 68000 interpreter (used as the ST-V sound CPU)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Written from the M68000 Programmer's Reference Manual. No code from other
// emulators is used.
#pragma once
#include <cstdint>
#include <functional>

namespace pc2 {

class M68kBus {
public:
    virtual ~M68kBus() = default;
    virtual uint8_t  read8 (uint32_t a) = 0;
    virtual uint16_t read16(uint32_t a) = 0;
    virtual void write8 (uint32_t a, uint8_t v) = 0;
    virtual void write16(uint32_t a, uint16_t v) = 0;
    // Interrupt acknowledge: return vector number, or -1 for autovector.
    virtual int irqAck(int level) { (void)level; return -1; }
};

class M68k {
public:
    void setBus(M68kBus* b) { bus_ = b; }
    void reset();
    int64_t run(int64_t cycles);
    void setIpl(int level) { ipl_ = level; }
    bool halted = false;

    uint32_t D[8]{}, A[8]{};   // A[7] is the active stack pointer
    uint32_t PC = 0, USP = 0, SSP = 0;
    uint16_t SR = 0x2700;
    uint64_t totalCycles = 0;
    std::function<void(M68k&, uint32_t pc, uint16_t op)> traceHook;

private:
    M68kBus* bus_ = nullptr;
    int ipl_ = 0;
    int64_t cyc_ = 0;
    bool stopped_ = false;

    // memory helpers (24-bit address bus)
    // every bus cycle (byte or word) takes 4 clocks
    uint8_t  rb(uint32_t a) { cyc_ += 4; return bus_->read8(a & 0xFFFFFF); }
    uint16_t rw(uint32_t a) { cyc_ += 4; return bus_->read16(a & 0xFFFFFE); }
    uint32_t rl(uint32_t a) { return (uint32_t)rw(a) << 16 | rw(a + 2); }
    void wb(uint32_t a, uint8_t v)  { cyc_ += 4; bus_->write8(a & 0xFFFFFF, v); }
    void ww(uint32_t a, uint16_t v) { cyc_ += 4; bus_->write16(a & 0xFFFFFE, v); }
    void wl(uint32_t a, uint32_t v) { ww(a, (uint16_t)(v >> 16)); ww(a + 2, (uint16_t)v); }
    uint16_t fetch16() { uint16_t v = rw(PC); PC += 2; return v; }
    uint32_t fetch32() { uint32_t v = rl(PC); PC += 4; return v; }

    // status register helpers
    bool fC() const { return SR & 1; }
    bool fV() const { return SR & 2; }
    bool fZ() const { return SR & 4; }
    bool fN() const { return SR & 8; }
    bool fX() const { return SR & 16; }
    void setSR(uint16_t v);
    bool cond(int cc) const;

    // effective addresses
    struct EA { int kind; uint32_t addr; uint32_t imm; int reg; };   // kind 0=D 1=A 2=mem 3=imm
    EA decodeEA(int mode, int reg, int size);
    uint32_t readEA(const EA& e, int size);
    void writeEA(const EA& e, int size, uint32_t v);

    void push16(uint16_t v) { A[7] -= 2; ww(A[7], v); }
    void push32(uint32_t v) { A[7] -= 4; wl(A[7], v); }
    uint16_t pop16() { uint16_t v = rw(A[7]); A[7] += 2; return v; }
    uint32_t pop32() { uint32_t v = rl(A[7]); A[7] += 4; return v; }

    void exception(int vec);
    void interrupt(int level);
    void step();
    void execute(uint16_t op);
    void illegal(int vec = 4);

    // flag helpers
    void flagsLogic(uint32_t r, int size);
    uint32_t doAdd(uint32_t s, uint32_t d, int size, bool withX, bool setX);
    uint32_t doSub(uint32_t s, uint32_t d, int size, bool withX, bool setX, bool isCmp);

    void opGroup0(uint16_t op);
    void opMove(uint16_t op);
    void opGroup4(uint16_t op);
    void opGroup5(uint16_t op);
    void opGroup6(uint16_t op);
    void opGroup8(uint16_t op);
    void opGroup9D(uint16_t op, bool add);
    void opGroupB(uint16_t op);
    void opGroupC(uint16_t op);
    void opGroupE(uint16_t op);
    void opMovem(uint16_t op);
};

} // namespace pc2
