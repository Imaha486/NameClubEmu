// PrintClubEmu2 - Yamaha SCSP (YMF292) : 32-slot PCM sound generator + DSP
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Written from the SCSP user's manual register description. Produces 44.1kHz
// stereo samples into an output queue that the front-end drains.
#pragma once
#include <cstdint>
#include <vector>
#include "../core/m68k.h"

namespace pc2 {

class Scsp : public M68kBus {
public:
    explicit Scsp(std::vector<uint8_t>& soundRam) : ram_(soundRam) { cpu.setBus(this); }
    M68k cpu;
    void reset();

    // main CPU side (0x05B00000-0x05B00FFF)
    uint16_t regRead16(uint32_t off);
    void regWrite16(uint32_t off, uint16_t v, uint16_t mask = 0xFFFF);

    // 68000 bus
    uint8_t  read8 (uint32_t a) override;
    uint16_t read16(uint32_t a) override;
    void write8 (uint32_t a, uint8_t v) override;
    void write16(uint32_t a, uint16_t v) override;
    int irqAck(int level) override { (void)level; return -1; }   // autovector

    // generate `samples` 44.1kHz samples (also advances timers)
    void tickSamples(int samples);
    // true while main-CPU interrupt request is pending (SCU "sound request")
    bool mainIrq() const { return (mcipd_ & mcieb_) != 0; }

    void setSoundCpuRunning(bool on) { if (on) { cpu.reset(); cpu.halted = false; } else cpu.halted = true; }

    // generated audio: interleaved L/R 16-bit, 44100Hz. The front-end takes it.
    std::vector<int16_t> out;
    bool generate = true;
    uint32_t writes68k = 0;        // writes by the sound CPU (lets parked SH-2s notice changes)          // false: skip synthesis (timers still run)

private:
    enum EgPhase { EG_ATTACK, EG_DECAY1, EG_DECAY2, EG_RELEASE, EG_OFF };
    struct Slot {
        bool on = false;           // key state
        EgPhase eg = EG_OFF;
        int att = 0x3FF;           // envelope attenuation, 0 = loudest, 0x3FF = silent
        double egFrac = 0;
        uint64_t pos = 0;          // sample position, 18 fraction bits
        bool backward = false;     // ping-pong / reverse direction
        bool passedLoop = false;   // reached the loop start once (LPSLNK)
        uint32_t lfoPhase = 0;
        int16_t prevOut = 0;
    };
    std::vector<uint8_t>& ram_;
    uint8_t regs_[0x1000]{};
    uint16_t scieb_ = 0, scipd_ = 0, mcieb_ = 0, mcipd_ = 0;
    uint16_t scilv_[3]{};
    int timerCnt_[3]{};       // current 8-bit counts
    int timerPre_[3]{};       // prescaler accumulators (samples)
    Slot slot_[32];
    int16_t stack_[64]{};     // last slot outputs (FM modulation source)
    int stackPos_ = 0;
    uint32_t noise_ = 1;

    // DSP state
    int32_t temp_[128]{}, mems_[32]{}, mixs_[16]{};
    int32_t efreg_[16]{};
    uint32_t dec_ = 0;
    struct DspStep { uint16_t w0, w1, w2, w3; };
    std::vector<DspStep> prog_;    // non-empty MPRO steps, rebuilt after MPRO writes
    bool progDirty_ = true;

    void raise(int bit);
    void updateIpl();
    uint16_t rawReg(uint32_t off) const { return (uint16_t)(regs_[off] << 8 | regs_[off + 1]); }
    uint16_t sreg(int s, int r) const { return rawReg((uint32_t)(s * 0x20 + r)); }
    void keyOnEx();
    int16_t slotSample(int s);
    void egStep(int s);
    int egRate(int s, int r) const;
    void runDsp();
    void sampleOut(int32_t& l, int32_t& r);
};

} // namespace pc2
