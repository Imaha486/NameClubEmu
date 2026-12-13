// PrintClubEmu2 - Hitachi SH-2 (SH7604) interpreter
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Written from the SH-1/SH-2 programming manual and SH7604 hardware manual
// descriptions. No code from other emulators is used.
#pragma once
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>

namespace pc2 {

// External bus seen by one SH-2 (addresses already stripped of the
// SH-2 internal area bits, i.e. 0x00000000-0x07FFFFFF).
class Sh2Bus {
public:
    virtual ~Sh2Bus() = default;
    virtual uint8_t  read8 (uint32_t a) = 0;
    virtual uint16_t read16(uint32_t a) = 0;
    virtual uint32_t read32(uint32_t a) = 0;
    virtual void write8 (uint32_t a, uint8_t  v) = 0;
    virtual void write16(uint32_t a, uint16_t v) = 0;
    virtual void write32(uint32_t a, uint32_t v) = 0;
    // External interrupt vector fetch (IRL acknowledge). Returns vector number.
    virtual uint8_t irqAck(int level) = 0;
    // Optional fast path for instruction fetch: a direct pointer to the 4KB page
    // at physical address a (4KB aligned) when it is plain memory, else nullptr.
    virtual const uint8_t* fetchPage(uint32_t a) { (void)a; return nullptr; }
};

class Sh2 {
public:
    explicit Sh2(const char* name);
    void setBus(Sh2Bus* b) { bus_ = b; }

    void reset();               // power-on reset: PC=@0, SP=@4
    // Run until at least `cycles` cycles have been consumed. Returns cycles used.
    int64_t run(int64_t cycles);

    // External interrupt request line (IRL 0..15). 0 = none.
    void setIrl(int level) { irl_ = level; }
    void nmi() { nmiPending_ = true; }
    // Free-running-timer input capture edge (MINIT/SINIT on Saturn/ST-V).
    void frtInputCapture();

    std::string debugState();
    bool halted() const { return halted_; }
    void setHalted(bool h) { halted_ = h; }

    // Trace hook: called before each executed instruction (including delay slots).
    std::function<void(Sh2&, uint32_t pc, uint16_t op)> traceHook;

    // Registers (public for debugging/tracing)
    uint32_t R[16]{};
    uint32_t PC = 0, PR = 0, GBR = 0, VBR = 0, MACH = 0, MACL = 0;
    uint32_t SR = 0;     // bits: T=0 S=1 I=4..7 Q=8 M=9

    uint64_t totalCycles = 0;

    // Idle-loop skip: a short backward loop that writes nothing (but its own
    // stack pushes) and comes back
    // with identical registers is waiting for something outside this CPU, so
    // the rest of the current time slice is skipped (cycles still elapse).
    bool idleSkip = true;
    // optional direct page tables (4KB pages of the 29-bit bus) for plain
    // memory; nullptr entries go through the bus interface
    uint8_t* const* rdPages = nullptr;
    uint8_t* const* wrPages = nullptr;
    uint64_t idleSkipped = 0;           // statistics
    uint64_t instructions = 0;
    bool idleParked = false;            // the last run() ended in a detected idle loop
    uint32_t writeCount() const { return writes_; }
    bool irqPossible() const { return interruptMaybe(); }
    // let `cycles` pass without executing (used while parked in an idle loop)
    void skip(int64_t cycles) { totalCycles += cycles; idleSkipped += (uint64_t)cycles; }
    const char* name;
    bool isSlave = false;   // BCR1 MASTER bit (read-only, set by board)

    // Memory access as seen by the CPU (handles on-chip areas).
    uint8_t  rd8 (uint32_t a);
    uint16_t rd16(uint32_t a);
    uint16_t fetch16(uint32_t a);
    uint32_t rd32(uint32_t a);
    void wr8 (uint32_t a, uint8_t  v);
    void wr16(uint32_t a, uint16_t v);
    void wr32(uint32_t a, uint32_t v);

private:
    Sh2Bus* bus_ = nullptr;
    int irl_ = 0;
    uint32_t writes_ = 0;                // incremented by every write (except dead stack pushes, see wr32)
    static uint32_t watchAddr_;
    void watchHit(uint32_t a, uint32_t v, int size);
    struct IdleSnap { uint32_t branchPc, writes, R[16], SR, MACH, MACL, PR, GBR; } idle_{};
    bool idleHit_ = false;
    void idleCheck(uint32_t branchPc);
    uint32_t fetchTag_ = 0xFFFFFFFFu;        // page cached in fetchPtr_
    const uint8_t* fetchPtr_ = nullptr;
    bool interruptMaybe() const;
    bool nmiPending_ = false;
    bool halted_ = false;
    bool sleeping_ = false;
    int64_t cyc_ = 0;      // cycles consumed in current run() call

    // ---- execution ----
    void step();
    void exec(uint16_t op);
    void delaySlot(uint32_t slotPc);
    bool checkInterrupts();
    void exception(uint32_t vecNum, uint32_t newLevel, bool setLevel);
    void illegal(uint16_t op, bool inSlot);
    bool inDelaySlot_ = false;

    inline bool T() const { return SR & 1; }
    inline void setT(bool t) { SR = (SR & ~1u) | (t ? 1u : 0u); }

    // ---- on-chip peripherals (0xFFFFFE00-0xFFFFFFFF) ----
    uint8_t  regs_[0x200]{};       // raw byte storage for simple registers
    uint8_t  onRead8(uint32_t off);
    uint16_t onRead16(uint32_t off);
    uint32_t onRead32(uint32_t off);
    void onWrite8(uint32_t off, uint8_t v);
    void onWrite16(uint32_t off, uint16_t v);
    void onWrite32(uint32_t off, uint32_t v);

    // Cache RAM (two-way mode data array) and address array
    uint8_t cacheData_[0x1000]{};

    // FRT
    uint8_t  frt_tier = 0x01, frt_ftcsr = 0, frt_tcr = 0, frt_tocr = 0xE0;
    uint16_t frt_frc = 0, frt_ocra = 0xFFFF, frt_ocrb = 0xFFFF, frt_icr = 0;
    uint8_t  frt_tmp = 0;          // TEMP register for 16-bit byte access
    int64_t  frt_lastCycle = 0;    // totalCycles at last FRC sync
    void frtSync();
    int  frtDivShift() const;
    void frtCheckCompare(uint16_t before, uint32_t ticks);

    // DIVU
    uint32_t div_dvsr = 0, div_dvdnth = 0, div_dvdntl = 0, div_dvcr = 0, div_vcrdiv = 0;
    void divu32();
    void divu64();

    // DMAC
    struct DmaCh { uint32_t sar = 0, dar = 0, tcr = 0, chcr = 0, vcr = 0; uint8_t drcr = 0; };
    DmaCh dma_[2];
    uint32_t dmaor = 0;
    void dmaKick(int ch);

    // INTC
    uint16_t ipra = 0, iprb = 0, vcra = 0, vcrb = 0, vcrc = 0, vcrd = 0, vcrwdt = 0, icr = 0;

    // WDT
    uint8_t wdt_wtcsr = 0x18, wdt_wtcnt = 0, wdt_rstcsr = 0x1F;

    // BSC / misc
    uint32_t bsc_[8]{};
    uint8_t ccr = 0, sbycr = 0;

    // Pending on-chip interrupt
    int pendingOnChip(uint32_t& vec);
};

} // namespace pc2
