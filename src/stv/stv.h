// PrintClubEmu2 - Sega ST-V board (memory map, SMPC, IOGA, SCU, timing)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <memory>
#include <functional>
#include "../core/sh2.h"
#include "eeprom93c46.h"
#include "scsp.h"
#include "vdp2.h"
#include "vdp2async.h"
#include "vdp1.h"

namespace pc2 {

class Stv;

// Bus adapter per CPU (master/slave differ only in interrupt acknowledge)
class StvCpuBus : public Sh2Bus {
public:
    StvCpuBus(Stv& s, bool slave) : stv_(s), slave_(slave) {}
    uint8_t  read8 (uint32_t a) override;
    uint16_t read16(uint32_t a) override;
    uint32_t read32(uint32_t a) override;
    void write8 (uint32_t a, uint8_t  v) override;
    void write16(uint32_t a, uint16_t v) override;
    void write32(uint32_t a, uint32_t v) override;
    uint8_t irqAck(int level) override;
    const uint8_t* fetchPage(uint32_t a) override;
private:
    Stv& stv_;
    bool slave_;
};

// Hook for devices living in the "extension" area 0x00500000-0x005FFFFF and
// the IOGA serial port (Print Club 2 peripherals are attached here).
class StvExtension {
public:
    virtual ~StvExtension() = default;
    virtual uint8_t extRead8(uint32_t a) { (void)a; return 0; }
    virtual void extWrite8(uint32_t a, uint8_t v) { (void)a; (void)v; }
    virtual void frameTick() {}
};

// Chip on the cartridge (315-5838 etc.): gets every access to the last 4KB
// page of each 8MB block of the cartridge area; see setCartIo()
class StvCartIo {
public:
    virtual ~StvCartIo() = default;
    virtual uint16_t read16(uint32_t a) = 0;
    virtual void write16(uint32_t a, uint16_t v) = 0;
};

struct StvInputs {
    uint8_t port[16];      // IOGA input ports (active low), index = register number
    StvInputs() { for (auto& p : port) p = 0xFF; }
};

class Stv {
public:
    Stv();
    ~Stv();

    // ---- loading ----
    bool loadBios(const std::string& path);                     // 512KB, file is word-swapped
    bool loadCartFile(const std::string& path, uint32_t offset, uint32_t size); // word-swapped
    // the same from memory (images as stored in the files, i.e. word-swapped)
    bool loadBiosImage(const uint8_t* p, size_t size);
    bool loadCartImage(const uint8_t* p, uint32_t offset, uint32_t size);
    Eeprom93C46 eeprom;

    // ---- run ----
    void reset();
    void runFrame();               // one video frame (263 lines)
    uint64_t frameCount = 0;

    Sh2 master{"master"};
    Sh2 slave{"slave"};
    StvInputs inputs;
    StvExtension* ext = nullptr;
    StvCartIo* cartIo = nullptr;      // use setCartIo(); routes 0x04FFF000- to the chip
    bool cartIoAll = false;           // debug: route the whole cartridge through cartIo
    void setCartIo(StvCartIo* c, bool all = false)
    {
        // the chip's registers sit in the last 4KB page of every 8MB block of the
        // cartridge area (0x027FFFF0, 0x02FFFFF0, ... 0x04FFFFF0)
        cartIo = c; cartIoAll = all;
        for (uint32_t pg = 0x02000; pg < 0x05000; pg++) {
            bool dev = c && (all || (pg & 0x7FF) == 0x7FF);
            rdPages_[pg] = dev ? nullptr : &cart[(pg << 12) - 0x02000000];
        }
    }
    uint16_t cartIoRead16(uint32_t a);
    void cartIoWrite16(uint32_t a, uint16_t v);
    uint8_t cartIoRead8(uint32_t a);
    void cartIoWrite8(uint32_t a, uint8_t v);

    // ---- light pen (Name Club): position in screen pixels, -1 = off screen ----
    int penX = -1, penY = -1;
    int penHOffset = 28, penVOffset = 0;  // HCNT = (x + 28) * 2 (the game subtracts 56 and halves), VCNT = y
    bool penOnScreen() const { return penX >= 0 && penY >= 0; }

    // ---- memory (public for debugging tools) ----
    std::vector<uint8_t> bios, wramL, wramH, cart, backup, soundRam,
                         vdp1Vram, vdp2Vram, vdp2Cram;
    uint8_t vdp2Regs[0x200]{};
public:
    // lets the CPUs read and write plain memory of an expansion device directly
    // (size a multiple of 4KB)
    void mapMemory(uint32_t base, uint8_t* p, uint32_t size)
    {
        for (uint32_t o = 0; o < size; o += 0x1000) { rdPages_[(base + o) >> 12] = p + o; wrPages_[(base + o) >> 12] = p + o; }
    }
    std::vector<uint8_t*> rdPages_, wrPages_;    // 4KB page tables of plain memory (SH-2 fast path)
    Scsp scsp{soundRam};
    Vdp2 vdp2{vdp2Vram, vdp2Cram, vdp2Regs};
    Vdp1 vdp1{vdp1Vram};
    // when set, VDP2 renders on a worker thread (picture one frame later);
    // the picture to show is then displayFrame()/displayWidth()/displayHeight()
    Vdp2Async* vdp2Async = nullptr;
    // VDP2 external video input (camera on Print Club 2), 0x00RRGGBB; width 0 = none
    std::vector<uint32_t> extVideo; int extVideoW = 0, extVideoH = 0;
    const std::vector<uint32_t>& displayFrame() const { return vdp2Async ? vdp2Async->frame() : vdp2.frame; }
    int displayWidth() const { return vdp2Async ? vdp2Async->width : vdp2.width; }
    int displayHeight() const { return vdp2Async ? vdp2Async->height : vdp2.height; }

    // bus access (address = SH-2 external address, 29 bits)
    uint8_t  read8 (uint32_t a);
    uint16_t read16(uint32_t a);
    uint32_t read32(uint32_t a);
    void write8 (uint32_t a, uint8_t v);
    void write16(uint32_t a, uint16_t v);
    void write32(uint32_t a, uint32_t v);

    uint8_t masterIrqAck(int level);
    uint8_t slaveIrqAck(int level);

    // Called for unmapped accesses (debug)
    std::function<void(const char* what, uint32_t a, uint32_t v)> onUnmapped;

    // video timing state
    int line = 0;
    int linesPerFrame = 263;
    int cyclesPerLine = 1820;
    int visibleLines() const;
    bool inVblank = false, inHblank = false, oddField = false;

private:
    StvCpuBus masterBus_{*this, false};
    StvCpuBus slaveBus_{*this, true};

    // ---- SMPC ----
    uint8_t smpcIreg[7]{}, smpcOreg[32]{}, smpcComreg = 0, smpcSr = 0, smpcSf = 0;
    uint8_t smpcPdr1 = 0, smpcPdr2 = 0, smpcDdr1 = 0, smpcDdr2 = 0, smpcIosel = 0, smpcExle = 0;
    uint8_t smpcSmem[4]{};
    bool smpcResetDisabled = true;
    bool slaveOn = false;
    int  smpcBusy = 0;             // cycles until command completes
    uint16_t smpcPendingCmd = 0;
    uint8_t smpcRead(int reg);
    void smpcWrite(int reg, uint8_t v);
    void smpcExecute(uint8_t cmd);
    void smpcEepromUpdate();

    // ---- IOGA (315-5649) ----
    uint8_t iogaOut[16]{};
    uint8_t iogaRead(int reg);
    void iogaWrite(int reg, uint8_t v);

    // ---- SCU ----
    uint32_t scuIms = 0xBFFF, scuIst = 0, scuT0c = 0, scuT1s = 0, scuT1md = 0;
    uint32_t scuDma[3][6]{};       // R, W, C, AD, EN, MD
    uint32_t scuAsr0 = 0, scuAsr1 = 0, scuAref = 0, scuRsel = 0, scuDsta = 0;
    uint32_t scuPpaf = 0, scuPda = 0;
    int t0Counter = 0;
    uint32_t scuRead(uint32_t off);
    void scuWrite(uint32_t off, uint32_t v, uint32_t mask);
    void scuRaise(int bit);
    void scuUpdateIrl();
    void scuDmaStart(int lvl);
    void scuDmaFactor(int factor);

    // slave interrupt lines
    bool slaveVblankIrq = false, slaveHblankIrq = false;
    void slaveUpdateIrl();

    // VDP2 registers helpers
public:
    uint16_t vdp2Reg(int off) const { return (uint16_t)(vdp2Regs[off] << 8 | vdp2Regs[off + 1]); }
    uint16_t vdp2ReadReg(int off);

    // generic helpers
    static uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
    static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
    static void wbe16(uint8_t* p, uint16_t v) { p[0] = v >> 8; p[1] = (uint8_t)v; }
    static void wbe32(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

    friend class StvCpuBus;
    void runLineCpus(int64_t cycles);
    double m68kAcc_ = 0, sampleAcc_ = 0;
public:
    // optional profiling: when profClock is set, time spent per part is added
    // to prof[] in profClock units (0 CPUs, 1 VDP2 render, 2 VDP1, 3 sound)
    uint64_t (*profClock)() = nullptr;
    uint64_t prof[4]{};
private:
    bool soundIrqPrev_ = false;
    uint16_t latchH_ = 0, latchV_ = 0; bool latched_ = false;
};

} // namespace pc2
