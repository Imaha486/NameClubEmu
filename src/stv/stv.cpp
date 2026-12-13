// PrintClubEmu2 - Sega ST-V board (memory map, SMPC, IOGA, SCU, timing)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Memory map, register layouts and interrupt assignments follow the public
// Sega Saturn / ST-V hardware documentation and observation of the real
// BIOS. No code from other emulators is used.
#include "stv.h"
#include "../util/fileio.h"
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cstdlib>
#include <utility>

namespace pc2 {

// ===========================================================================
// CPU bus adapters
// ===========================================================================
uint8_t  StvCpuBus::read8 (uint32_t a) { return stv_.read8(a); }
uint16_t StvCpuBus::read16(uint32_t a) { return stv_.read16(a); }
uint32_t StvCpuBus::read32(uint32_t a) { return stv_.read32(a); }
void StvCpuBus::write8 (uint32_t a, uint8_t v)  { stv_.write8(a, v); }
void StvCpuBus::write16(uint32_t a, uint16_t v) { stv_.write16(a, v); }
void StvCpuBus::write32(uint32_t a, uint32_t v) { stv_.write32(a, v); }
uint8_t StvCpuBus::irqAck(int level) { return slave_ ? stv_.slaveIrqAck(level) : stv_.masterIrqAck(level); }

// ===========================================================================
// Construction / loading
// ===========================================================================
static bool smpcLog() { static const bool v = getenv("PC2_SMPCLOG") != nullptr; return v; }

static inline uint8_t* memPtr(Stv& s, uint32_t a, bool& ro);

Stv::Stv()
    : bios(0x80000, 0xFF), wramL(0x100000, 0), wramH(0x100000, 0), cart(0x3000000, 0xFF),
      backup(0x10000, 0), soundRam(0x80000, 0), vdp1Vram(0x80000, 0),
      vdp2Vram(0x80000, 0), vdp2Cram(0x1000, 0)
{
    master.setBus(&masterBus_);
    vdp2.vdp1 = &vdp1;
    vdp1.onDrawEnd = [this]() { scuRaise(13); scuDmaFactor(6); };
    slave.setBus(&slaveBus_);
    slave.isSlave = true;
    // page tables: every memory region mirrors with at least 4KB granularity
    rdPages_.assign(0x20000, nullptr); wrPages_.assign(0x20000, nullptr);
    for (uint32_t pg = 0; pg < 0x20000; pg++) {
        bool ro; uint8_t* p = memPtr(*this, pg << 12, ro);
        if (!p) continue;
        rdPages_[pg] = p;
        if (!ro) wrPages_[pg] = p;
    }
    master.rdPages = slave.rdPages = rdPages_.data();
    master.wrPages = slave.wrPages = wrPages_.data();
}
Stv::~Stv() = default;

static void copySwapped(uint8_t* dst, const uint8_t* src, uint32_t size)
{
    for (uint32_t i = 0; i + 1 < size; i += 2) { dst[i] = src[i + 1]; dst[i + 1] = src[i]; }
}

static bool loadSwapped(const std::string& path, uint8_t* dst, uint32_t size)
{
    std::vector<uint8_t> tmp;
    if (!pc2::readFile(path, tmp) || tmp.size() != size) return false;
    copySwapped(dst, tmp.data(), size);
    return true;
}

bool Stv::loadBios(const std::string& path) { return loadSwapped(path, bios.data(), 0x80000); }

bool Stv::loadCartFile(const std::string& path, uint32_t offset, uint32_t size)
{
    if (offset + size > cart.size()) return false;
    return loadSwapped(path, cart.data() + offset, size);
}

bool Stv::loadBiosImage(const uint8_t* p, size_t size)
{
    if (size != 0x80000) return false;
    copySwapped(bios.data(), p, 0x80000);
    return true;
}

bool Stv::loadCartImage(const uint8_t* p, uint32_t offset, uint32_t size)
{
    if ((uint64_t)offset + size > cart.size()) return false;
    copySwapped(cart.data() + offset, p, size);
    return true;
}

void Stv::reset()
{
    std::fill(wramL.begin(), wramL.end(), 0);
    std::fill(wramH.begin(), wramH.end(), 0);
    vdp1.reset();
    std::memset(vdp2Regs, 0, sizeof vdp2Regs);
    scsp.reset();
    scuIms = 0xBFFF; scuIst = 0; scuT0c = scuT1s = scuT1md = 0;
    std::memset(scuDma, 0, sizeof scuDma);
    smpcSf = 0; smpcSr = 0; smpcComreg = 0; smpcBusy = 0; smpcPendingCmd = 0;
    smpcPdr1 = smpcPdr2 = smpcDdr1 = smpcDdr2 = 0;
    slaveOn = false;
    slaveVblankIrq = slaveHblankIrq = false;
    line = 0; frameCount = 0;
    master.reset();
    slave.reset();
    slave.setHalted(true);
    master.setHalted(false);
}

// ===========================================================================
// Bus decoding
// ===========================================================================
// Returns pointer to plain memory backing address `a`, or nullptr for devices.
// `ro` is set for ROM areas (writes ignored).
static inline uint8_t* memPtr(Stv& s, uint32_t a, bool& ro)
{
    ro = false;
    if (a < 0x00100000) { ro = true; return &s.bios[a & 0x7FFFF]; }
    if (a >= 0x00180000 && a < 0x00200000) return &s.backup[a & 0xFFFF];
    if (a >= 0x00200000 && a < 0x00400000) return &s.wramL[a & 0xFFFFF];
    if (s.cartIo && a >= 0x02000000 && a < 0x05000000 && (s.cartIoAll || (a & 0x7FF000) == 0x7FF000)) return nullptr;   // cartridge chip registers
    if (a >= 0x02000000 && a < 0x05000000) { ro = true; return &s.cart[a - 0x02000000]; }
    if (a >= 0x05A00000 && a < 0x05B00000) return &s.soundRam[a & 0x7FFFF];
    if (a >= 0x05C00000 && a < 0x05C80000) return &s.vdp1Vram[a & 0x7FFFF];
    if (a >= 0x05E00000 && a < 0x05F00000) return &s.vdp2Vram[a & 0x7FFFF];
    if (a >= 0x05F00000 && a < 0x05F80000) return &s.vdp2Cram[a & 0xFFF];
    if (a >= 0x06000000 && a < 0x08000000) return &s.wramH[a & 0xFFFFF];
    return nullptr;
}

const uint8_t* StvCpuBus::fetchPage(uint32_t a)
{
    // every memory region mirrors with at least 4KB granularity, so the page
    // starting at a is contiguous; only plain memory (not I/O) gets a pointer
    bool ro;
    uint8_t* p = memPtr(stv_, a, ro);
    if (!p) return nullptr;
    if (a >= 0x02000000 && a < 0x05000000 && (size_t)(a - 0x02000000) + 0x1000 > stv_.cart.size()) return nullptr;
    return p;
}

uint8_t Stv::read8(uint32_t a)
{
    bool ro; uint8_t* p = memPtr(*this, a, ro);
    if (p) return *p;
    if (a >= 0x02000000 && a < 0x05000000) return cartIoRead8(a);
    if (a >= 0x00100000 && a < 0x00180000) return (a & 1) ? smpcRead((a & 0x7F) >> 1) : 0xFF;
    if (a >= 0x00400000 && a < 0x00500000) return (a & 1) ? iogaRead((a & 0x1F) >> 1) : 0;
    if (a >= 0x00500000 && a < 0x00800000) return ext ? ext->extRead8(a) : 0;
    if (a >= 0x05B00000 && a < 0x05B01000) { uint16_t v = scsp.regRead16(a & 0xFFE); return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8); }
    if (a >= 0x05C80000 && a < 0x05D00000) return vdp1.fbRead8(a & 0x3FFFF);
    if (a >= 0x05D00000 && a < 0x05D00020) { uint16_t v = read16(a & ~1u); return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8); }
    if (a >= 0x05F80000 && a < 0x05FC0000) { uint16_t v = vdp2ReadReg((a & 0x1FE)); return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8); }
    if (a >= 0x05FE0000 && a < 0x05FE00D0) { uint32_t v = scuRead(a & 0xFC); return (uint8_t)(v >> ((3 - (a & 3)) * 8)); }
    if (onUnmapped) onUnmapped("R8", a, 0);
    return 0;
}

uint16_t Stv::read16(uint32_t a)
{
    bool ro; uint8_t* p = memPtr(*this, a, ro);
    if (p) return be16(p);
    if (a >= 0x02000000 && a < 0x05000000) return cartIoRead16(a);
    if (a >= 0x05C80000 && a < 0x05D00000) return vdp1.fbRead16(a & 0x3FFFF);
    if (a >= 0x05D00000 && a < 0x05D00020) return vdp1.regRead(a & 0x1E);
    if (a >= 0x05F80000 && a < 0x05FC0000) return vdp2ReadReg(a & 0x1FE);
    if (a >= 0x05B00000 && a < 0x05B01000) return scsp.regRead16(a & 0xFFE);
    if (a >= 0x05FE0000 && a < 0x05FE00D0) { uint32_t v = scuRead(a & 0xFC); return (a & 2) ? (uint16_t)v : (uint16_t)(v >> 16); }
    return (uint16_t)(read8(a) << 8 | read8(a + 1));
}

uint32_t Stv::read32(uint32_t a)
{
    bool ro; uint8_t* p = memPtr(*this, a, ro);
    if (p) return be32(p);
    if (a >= 0x02000000 && a < 0x05000000) { uint32_t h = cartIoRead16(a); return h << 16 | cartIoRead16(a + 2); }
    if (a >= 0x05FE0000 && a < 0x05FE00D0) return scuRead(a & 0xFC);
    return (uint32_t)read16(a) << 16 | read16(a + 2);
}

void Stv::write8(uint32_t a, uint8_t v)
{
    bool ro; uint8_t* p = memPtr(*this, a, ro);
    if (p) { if (!ro) *p = v; return; }
    if (a >= 0x02000000 && a < 0x05000000) { cartIoWrite8(a, v); return; }
    if (a >= 0x00100000 && a < 0x00180000) { if (a & 1) smpcWrite((a & 0x7F) >> 1, v); return; }
    if (a >= 0x00400000 && a < 0x00500000) { if (a & 1) iogaWrite((a & 0x1F) >> 1, v); return; }
    if (a >= 0x00500000 && a < 0x00800000) { if (ext) ext->extWrite8(a, v); return; }
    // MINIT (written by the master) pulses the SLAVE's FRT input capture,
    // SINIT (written by the slave) pulses the MASTER's.
    if (a >= 0x01000000 && a < 0x01800000) { slave.frtInputCapture(); return; }    // MINIT
    if (a >= 0x01800000 && a < 0x02000000) { master.frtInputCapture(); return; }   // SINIT
    if (a >= 0x05B00000 && a < 0x05B01000) { if (a & 1) scsp.regWrite16(a & 0xFFE, v, 0x00FF); else scsp.regWrite16(a & 0xFFE, (uint16_t)(v << 8), 0xFF00); return; }
    if (a >= 0x05C80000 && a < 0x05D00000) { vdp1.fbWrite8(a & 0x3FFFF, v); return; }
    if (a >= 0x05D00000 && a < 0x05D00020) return;    // VDP1 registers are word access only
    if (a >= 0x05F80000 && a < 0x05FC0000) { vdp2Regs[a & 0x1FF] = v; return; }
    if (a >= 0x05FE0000 && a < 0x05FE00D0) {
        int sh = (3 - (a & 3)) * 8;
        scuWrite(a & 0xFC, (uint32_t)v << sh, 0xFFu << sh);
        return;
    }
    if (onUnmapped) onUnmapped("W8", a, v);
}

void Stv::write16(uint32_t a, uint16_t v)
{
    bool ro; uint8_t* p = memPtr(*this, a, ro);
    if (p) { if (!ro) wbe16(p, v); return; }
    if (a >= 0x02000000 && a < 0x05000000) { cartIoWrite16(a, v); return; }
    if (a >= 0x05FE0000 && a < 0x05FE00D0) {
        int sh = (a & 2) ? 0 : 16;
        scuWrite(a & 0xFC, (uint32_t)v << sh, 0xFFFFu << sh);
        return;
    }
    if (a >= 0x01000000 && a < 0x02000000) { write8(a, 0); return; }
    if (a >= 0x05B00000 && a < 0x05B01000) { scsp.regWrite16(a & 0xFFE, v); return; }
    if (a >= 0x05C80000 && a < 0x05D00000) { vdp1.fbWrite16(a & 0x3FFFF, v); return; }
    if (a >= 0x05D00000 && a < 0x05D00020) { vdp1.regWrite(a & 0x1E, v); return; }
    if (a >= 0x05F80000 && a < 0x05FC0000) {
        write8(a, (uint8_t)(v >> 8)); write8(a + 1, (uint8_t)v); return;
    }
    write8(a, (uint8_t)(v >> 8));
    write8(a + 1, (uint8_t)v);
}

void Stv::write32(uint32_t a, uint32_t v)
{
    bool ro; uint8_t* p = memPtr(*this, a, ro);
    if (p) { if (!ro) wbe32(p, v); return; }
    if (a >= 0x02000000 && a < 0x05000000) { cartIoWrite16(a, (uint16_t)(v >> 16)); cartIoWrite16(a + 2, (uint16_t)v); return; }
    if (a >= 0x05FE0000 && a < 0x05FE00D0) { scuWrite(a & 0xFC, v, 0xFFFFFFFFu); return; }
    if (a >= 0x01000000 && a < 0x02000000) { write8(a, 0); return; }
    write16(a, (uint16_t)(v >> 16));
    write16(a + 2, (uint16_t)v);
}

// ===========================================================================
// VDP2 status registers (display itself is not emulated yet)
// ===========================================================================
int Stv::visibleLines() const
{
    switch ((vdp2Regs[1] >> 4) & 3) {   // TVMD VRESO
    case 1: return 240;
    case 2: return 256;
    default: return 224;
    }
}

uint16_t Stv::vdp2ReadReg(int off)
{
    switch (off) {
    case 0x004: {                       // TVSTAT
        uint16_t v = 0;
        if (inVblank) v |= 0x0008;
        if (inHblank) v |= 0x0004;
        if (oddField) v |= 0x0002;
        // light pen on the external latch input (EXTEN bit9 = EXLTEN): when the
        // pen sees the beam the H/V counters are latched and EXLTFG is set
        if ((vdp2Reg(0x002) & 0x0200) && penOnScreen()) {
            v |= 0x0200;
            latchH_ = (uint16_t)(((penX + penHOffset) & 0x1FF) << 1);
            latchV_ = (uint16_t)((penY + penVOffset) & 0x3FF);
            latched_ = true;
        }
        return v;
    }
    case 0x006: return 0x0000;          // VRSIZE (VER=0)
    case 0x008: return latched_ ? latchH_ : 0;   // HCNT (latched)
    case 0x00A: return latched_ ? latchV_ : (uint16_t)(line & 0x3FF);
    default: return vdp2Reg(off);
    }
}

// ===========================================================================
// SMPC (high level)
// ===========================================================================
static uint8_t toBcd(int v) { return (uint8_t)(((v / 10) % 10) << 4 | (v % 10)); }

uint8_t Stv::smpcRead(int reg)
{
    if (reg >= 0x10 && reg < 0x30) return smpcOreg[reg - 0x10];
    switch (reg) {
    case 0x30: return smpcSr;
    case 0x31: return smpcSf;
    case 0x3A: { // PDR1: inputs on bits with DDR=0
        uint8_t in = 0x7F;
        return (uint8_t)((smpcPdr1 & smpcDdr1) | (in & ~smpcDdr1));
    }
    case 0x3B: { // PDR2: bit0 = EEPROM DO
        uint8_t in = (uint8_t)(0x76 | (eeprom.doLine() ? 1 : 0));
        return (uint8_t)((smpcPdr2 & smpcDdr2) | (in & ~smpcDdr2));
    }
    default: return 0xFF;
    }
}

void Stv::smpcEepromUpdate()
{
    uint8_t o = smpcPdr1 & smpcDdr1;
    eeprom.setLines((o & 0x04) != 0, (o & 0x08) != 0, (o & 0x10) != 0);
}

void Stv::smpcWrite(int reg, uint8_t v)
{
    if (reg < 7) {
        smpcIreg[reg] = v;
        // INTBACK continue/break request
        if (reg == 0 && smpcPendingCmd == 0 && (smpcSr & 0x20)) {
            if (v & 0x40) { smpcSr &= ~0x20u; smpcSf = 0; }           // break
            else if (v & 0x80) {                                       // continue: peripheral data
                std::memset(smpcOreg, 0xFF, sizeof smpcOreg);
                smpcOreg[0] = 0xF0;                                    // port 1: nothing connected
                smpcOreg[1] = 0xF0;                                    // port 2: nothing connected
                smpcSr = 0xCF;                                         // bit7: peripheral data, last one
                smpcSf = 0;
                scuRaise(7);
            }
        }
        return;
    }
    switch (reg) {
    case 0x0F: if (smpcLog()) std::fprintf(stderr, "[f%llu l%d] COMREG <- %02X (SF=%d)\n", (unsigned long long)frameCount, line, v, smpcSf); smpcComreg = v; smpcPendingCmd = v | 0x100; smpcBusy = 2; break;   // complete after ~2 lines
    case 0x31: smpcSf = 1; break;
    case 0x3A: smpcPdr1 = v; smpcEepromUpdate(); break;
    case 0x3B: {                                   // PDR2 bit4 drives the sound 68000 RESET line on ST-V
        bool wasReset = ((smpcPdr2 & smpcDdr2) & 0x10) != 0;
        smpcPdr2 = v;
        bool isReset = ((smpcPdr2 & smpcDdr2) & 0x10) != 0;
        if (wasReset != isReset) scsp.setSoundCpuRunning(!isReset);
        break; }
    case 0x3C: smpcDdr1 = v; smpcEepromUpdate(); break;
    case 0x3D: smpcDdr2 = v; break;
    case 0x3E: smpcIosel = v; break;
    case 0x3F: smpcExle = v; break;
    }
}

void Stv::smpcExecute(uint8_t cmd)
{
    if (smpcLog()) std::fprintf(stderr, "[f%llu l%d] SMPC cmd %02X\n", (unsigned long long)frameCount, line, cmd);
    switch (cmd) {
    case 0x00: break;                                        // MSHON
    case 0x02: slave.reset(); slave.setHalted(false); slaveOn = true; break;   // SSHON
    case 0x03: slave.setHalted(true); slaveOn = false; break;                  // SSHOFF
    case 0x06: scsp.setSoundCpuRunning(true); break;          // SNDON
    case 0x07: scsp.setSoundCpuRunning(false); break;         // SNDOFF
    case 0x08: case 0x09: break;                             // CDON / CDOFF
    case 0x0D:                                               // SYSRES: reset both CPUs and SCU
        slave.setHalted(true); slaveOn = false;
        scuIms = 0xBFFF; scuIst = 0; scuUpdateIrl();
        master.reset();
        break;
    case 0x0E: case 0x0F:                                    // CKCHG352 / CKCHG320
        slave.setHalted(true); slaveOn = false;
        master.nmi();
        break;
    case 0x10: {                                             // INTBACK
        std::memset(smpcOreg, 0, sizeof smpcOreg);
        bool wantStatus = (smpcIreg[0] & 1) != 0;
        bool wantPeri = (smpcIreg[1] & 0x08) != 0;
        if (wantStatus) {
            std::time_t t = std::time(nullptr);
            std::tm lt{};
#ifdef _WIN32
            localtime_s(&lt, &t);
#else
            localtime_r(&t, &lt);
#endif
            int year = lt.tm_year + 1900;
            smpcOreg[0] = (uint8_t)(0x80 | (smpcResetDisabled ? 0x40 : 0));   // STE | RESD
            smpcOreg[1] = toBcd(year / 100);
            smpcOreg[2] = toBcd(year % 100);
            smpcOreg[3] = (uint8_t)((lt.tm_wday << 4) | (lt.tm_mon + 1));
            smpcOreg[4] = toBcd(lt.tm_mday);
            smpcOreg[5] = toBcd(lt.tm_hour);
            smpcOreg[6] = toBcd(lt.tm_min);
            smpcOreg[7] = toBcd(lt.tm_sec);
            smpcOreg[8] = 0;            // cartridge code
            smpcOreg[9] = 0x01;         // area code: Japan
            smpcOreg[10] = 0x3C;        // system status 1
            smpcOreg[11] = 0x00;        // system status 2
            for (int i = 0; i < 4; i++) smpcOreg[12 + i] = smpcSmem[i];
            smpcSr = (uint8_t)(0x40 | (wantPeri ? 0x20 : 0x00) | 0x0F);   // bit7 = 0: status (RTC) data
        } else if (wantPeri) {
            smpcOreg[0] = 0xF0; smpcOreg[1] = 0xF0;
            smpcSr = 0xCF;                                     // peripheral data
        }
        scuRaise(7);
        break;
    }
    case 0x16: break;                                        // SETTIME
    case 0x17: for (int i = 0; i < 4; i++) smpcSmem[i] = smpcIreg[i]; break;   // SETSMEM
    case 0x18: master.nmi(); break;                          // NMIREQ
    case 0x19: smpcResetDisabled = false; break;             // RESENAB
    case 0x1A: smpcResetDisabled = true; break;              // RESDISA
    default: break;
    }
    smpcOreg[31] = cmd;
    smpcSf = 0;
}

// ===========================================================================
// IOGA (315-5649): byte registers on odd addresses, 0x00400001 + 2*n
//   0 PORT-A  1 PORT-B  2 PORT-C  3 PORT-D(out)  4 PORT-E  5 PORT-F  6 PORT-G
//   9 TXD1  10 TXD2  11 RXD1  12 RXD2  13 FLAG  14 MODE
// ===========================================================================
uint8_t Stv::iogaRead(int reg)
{
    switch (reg) {
    case 11: case 12: case 13: return ext ? ext->extRead8(0x00400001u + reg * 2) : 0;
    case 3: case 7: return iogaOut[reg];
    default: return inputs.port[reg & 15];
    }
}

void Stv::iogaWrite(int reg, uint8_t v)
{
    iogaOut[reg & 15] = v;
    if (reg >= 9 && reg <= 14 && ext) ext->extWrite8(0x00400001u + reg * 2, v);
}

// ===========================================================================
// SCU
// ===========================================================================
// Interrupt table: bit -> (vector, level)
static const uint8_t kScuVec[32] = {
    0x40,0x41,0x42,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x4B,0x4C,0x4D,0x00,0x00,
    0x50,0x51,0x52,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5A,0x5B,0x5C,0x5D,0x5E,0x5F };
static const uint8_t kScuLvl[32] = {
    15,14,13,12,11,10,9,8,8,6,6,5,3,2,0,0,
    7,7,7,7,4,4,4,4,1,1,1,1,1,1,1,1 };

static inline bool scuMasked(uint32_t ims, int bit)
{
    if (bit >= 16) return (ims & 0x8000) != 0;
    return (ims >> bit) & 1;
}

void Stv::scuRaise(int bit)
{
    scuIst |= 1u << bit;
    scuUpdateIrl();
}

void Stv::scuUpdateIrl()
{
    int best = 0;
    for (int b = 0; b < 32; b++) {
        if (!(scuIst & (1u << b)) || scuMasked(scuIms, b)) continue;
        if (kScuLvl[b] > best) best = kScuLvl[b];
    }
    master.setIrl(best);
}

uint8_t Stv::masterIrqAck(int level)
{
    for (int b = 0; b < 32; b++) {
        if (!(scuIst & (1u << b)) || scuMasked(scuIms, b)) continue;
        if (kScuLvl[b] == level) {
            scuIst &= ~(1u << b);
            scuUpdateIrl();
            return kScuVec[b];
        }
    }
    scuUpdateIrl();
    return (uint8_t)(0x40 + level);     // spurious
}

void Stv::slaveUpdateIrl()
{
    slave.setIrl(slaveVblankIrq ? 6 : slaveHblankIrq ? 2 : 0);
}

uint8_t Stv::slaveIrqAck(int level)
{
    if (level == 6 && slaveVblankIrq) { slaveVblankIrq = false; slaveUpdateIrl(); return 0x43; }
    if (level == 2 && slaveHblankIrq) { slaveHblankIrq = false; slaveUpdateIrl(); return 0x41; }
    slaveUpdateIrl();
    return 0x40;
}

uint32_t Stv::scuRead(uint32_t off)
{
    if (off < 0x60) {
        int lvl = off / 0x20, r = (off % 0x20) / 4;
        if (r < 6) return scuDma[lvl][r];
        return 0;
    }
    switch (off) {
    case 0x7C: return scuDsta;
    case 0x80: return scuPpaf & ~0x10000u;   // DSP not running
    case 0x90: return scuT0c;
    case 0x94: return scuT1s;
    case 0x98: return scuT1md;
    case 0xA0: return scuIms;
    case 0xA4: return scuIst;
    case 0xA8: return 0;
    case 0xB0: return scuAsr0;
    case 0xB4: return scuAsr1;
    case 0xB8: return scuAref;
    case 0xC4: return scuRsel;
    case 0xC8: return 0x00000004;            // SCU version
    }
    return 0;
}

void Stv::scuWrite(uint32_t off, uint32_t v, uint32_t mask)
{
    auto merge = [&](uint32_t& reg) { reg = (reg & ~mask) | (v & mask); };
    if (off < 0x60) {
        int lvl = off / 0x20, r = (off % 0x20) / 4;
        if (r < 6) {
            merge(scuDma[lvl][r]);
            if (r == 4 && (scuDma[lvl][4] & 0x100) && (scuDma[lvl][4] & 1) && (scuDma[lvl][5] & 7) == 7)
                scuDmaStart(lvl);
        }
        return;
    }
    switch (off) {
    case 0x60: break;                         // DSTP
    case 0x80: merge(scuPpaf); break;
    case 0x84: break;                         // PPD (DSP program) - DSP not emulated yet
    case 0x88: merge(scuPda); break;
    case 0x8C: break;
    case 0x90: merge(scuT0c); scuT0c &= 0x3FF; break;
    case 0x94: merge(scuT1s); scuT1s &= 0x1FF; break;
    case 0x98: merge(scuT1md); break;
    case 0xA0: merge(scuIms); scuIms &= 0xBFFF; scuUpdateIrl(); break;
    case 0xA4: { uint32_t keep = v | ~mask; scuIst &= keep; scuUpdateIrl(); break; }   // write 0 clears
    case 0xA8: break;
    case 0xB0: merge(scuAsr0); break;
    case 0xB4: merge(scuAsr1); break;
    case 0xB8: merge(scuAref); break;
    case 0xC4: merge(scuRsel); break;
    }
}

void Stv::scuDmaFactor(int factor)
{
    for (int l = 0; l < 3; l++)
        if ((scuDma[l][4] & 0x100) && (int)(scuDma[l][5] & 7) == factor) scuDmaStart(l);
}

static const uint32_t kScuWriteAdd[8] = { 0, 2, 4, 8, 16, 32, 64, 128 };

void Stv::scuDmaStart(int lvl)
{
    uint32_t* d = scuDma[lvl];
    uint32_t md = d[5];
    uint32_t readAdd = (d[3] & 0x100) ? 4 : 0;
    uint32_t writeAdd = kScuWriteAdd[d[3] & 7];
    auto xfer = [&](uint32_t src, uint32_t dst, uint32_t count) {
        bool dstB = dst >= 0x05A00000 && dst < 0x06000000;
        for (uint32_t i = 0; i < count; i += 4) {
            // the SCU packs the source stream itself, so a source that is only
            // 16-bit aligned is read as two halves (not rounded down to a long)
            uint32_t sa = src & 0x07FFFFFF, w;
            if (!(sa & 3)) w = read32(sa);
            else if (!(sa & 1)) w = (uint32_t)read16(sa) << 16 | read16(sa + 2);
            else w = (uint32_t)read8(sa) << 24 | (uint32_t)read8(sa + 1) << 16 | (uint32_t)read8(sa + 2) << 8 | read8(sa + 3);
            src += readAdd ? 4 : 0;
            if (dstB) {
                write16(dst & 0x07FFFFFE, (uint16_t)(w >> 16)); dst += writeAdd;
                if (i + 2 < count) { write16(dst & 0x07FFFFFE, (uint16_t)w); dst += writeAdd; }
            } else {
                uint32_t da = dst & 0x07FFFFFE;
                if (!(da & 2)) write32(da, w);
                else { write16(da, (uint16_t)(w >> 16)); write16(da + 2, (uint16_t)w); }
                dst += writeAdd ? 4 : 0;
            }
        }
        return std::make_pair(src, dst);
    };
    if (md & 0x01000000) {                      // indirect mode: table at W address
        uint32_t tbl = d[1];
        for (int guard = 0; guard < 4096; guard++) {
            uint32_t cnt = read32(tbl), dst = read32(tbl + 4), src = read32(tbl + 8);
            tbl += 12;
            bool last = (src & 0x80000000u) != 0;
            xfer(src & 0x07FFFFFF, dst & 0x07FFFFFF, cnt ? cnt : (lvl == 0 ? 0x100000u : 0x1000u));
            if (last) break;
        }
        if (md & 0x100) d[1] = tbl;
    } else {
        uint32_t cnt = d[2] & (lvl == 0 ? 0xFFFFF : 0xFFF);
        if (cnt == 0) cnt = lvl == 0 ? 0x100000 : 0x1000;
        auto r = xfer(d[0], d[1], cnt);
        if (md & 0x10000) d[0] = r.first;       // read address update
        if (md & 0x100) d[1] = r.second;        // write address update
    }
    scuRaise(lvl == 0 ? 11 : lvl == 1 ? 10 : 9);
}

// ===========================================================================
// Frame / line scheduling
// ===========================================================================
void Stv::runLineCpus(int64_t cycles)
{
    uint64_t pt0 = profClock ? profClock() : 0;
    const int64_t chunk = 64;
    int64_t done = 0;
    // A CPU parked in an idle loop is not run again until something it could
    // observe changes: the other SH-2 or the sound CPU writes, or an interrupt
    // becomes possible. Device state otherwise only changes at the line events
    // between calls of this function, so parking never outlives one call.
    bool mParkOk = false, sParkOk = false;
    uint32_t mSeen = 0, sSeen = 0;
    while (done < cycles) {
        int64_t n = (cycles - done) < chunk ? (cycles - done) : chunk;
        uint32_t mExt = slave.writeCount() + scsp.writes68k;
        if (mParkOk && master.idleParked && mExt == mSeen && !master.irqPossible()) master.skip(n);
        else { master.run(n); mParkOk = true; mSeen = slave.writeCount() + scsp.writes68k; }
        uint32_t sExt = master.writeCount() + scsp.writes68k;
        if (sParkOk && slave.idleParked && sExt == sSeen && !slave.irqPossible()) slave.skip(n);
        else { slave.run(n); sParkOk = true; sSeen = master.writeCount() + scsp.writes68k; }
        m68kAcc_ += n * (11289600.0 / 28636360.0);
        int64_t c68 = (int64_t)m68kAcc_;
        if (c68 > 0) { m68kAcc_ -= (double)c68; scsp.cpu.run(c68); }
        bool irq = scsp.mainIrq();
        if (irq && !soundIrqPrev_) scuRaise(6);
        soundIrqPrev_ = irq;
        done += n;
    }
    if (profClock) prof[0] += profClock() - pt0;
}

void Stv::runFrame()
{
    const int vis = visibleLines();
    const int hblankStart = cyclesPerLine * 80 / 100;
    for (line = 0; line < linesPerFrame; line++) {
        if (line == 0) {
            inVblank = false;
            t0Counter = 0;
            scuRaise(1);                    // VBLANK-OUT
            scuDmaFactor(1);
        }
        if (line == vis) {
            uint64_t pa = profClock ? profClock() : 0;
            if (vdp2Async) vdp2Async->submit(vdp2Vram, vdp2Cram, vdp2Regs, vdp1.displayBuffer(), &extVideo, extVideoW, extVideoH);
            else {
                vdp2.extVideo = extVideoW ? extVideo.data() : nullptr; vdp2.extW = extVideoW; vdp2.extH = extVideoH;
                vdp2.renderFrame();
            }
            uint64_t pb = profClock ? profClock() : 0;
            vdp1.frameChange();
            if (profClock) { uint64_t pc = profClock(); prof[1] += pb - pa; prof[2] += pc - pb; }
            inVblank = true;
            oddField = !oddField;           // the field flag changes at the start of vertical blank
            scuRaise(0);                    // VBLANK-IN
            scuDmaFactor(0);
            slaveVblankIrq = true; slaveUpdateIrl();
        }
        inHblank = false;

        // SCU timer 1: fires at T1S position in the line
        bool t1enable = (scuT1md & 1) != 0;
        bool t1onlyT0 = (scuT1md & 0x100) != 0;
        int t1pos = (int)((scuT1s & 0x1FF) * (uint32_t)cyclesPerLine / 455);
        if (t1enable && t1pos < hblankStart) {
            runLineCpus(t1pos);
            if (!t1onlyT0 || t0Counter == (int)scuT0c) { scuRaise(4); scuDmaFactor(4); }
            runLineCpus(hblankStart - t1pos);
        } else {
            runLineCpus(hblankStart);
        }

        // HBLANK-IN
        inHblank = true;
        scuRaise(2);
        scuDmaFactor(2);
        slaveHblankIrq = true; slaveUpdateIrl();
        t0Counter++;
        if (t0Counter == (int)scuT0c) { scuRaise(3); scuDmaFactor(3); }
        runLineCpus(cyclesPerLine - hblankStart);

        eeprom.tickLine();
        sampleAcc_ += 44100.0 / (59.94 * linesPerFrame);
        { int ns = (int)sampleAcc_; if (ns > 0) { sampleAcc_ -= ns;
            uint64_t ps = profClock ? profClock() : 0;
            scsp.tickSamples(ns);
            if (profClock) prof[3] += profClock() - ps; } }
        // SMPC command completion
        if (smpcPendingCmd && --smpcBusy <= 0) {
            uint8_t c = (uint8_t)smpcPendingCmd;
            smpcPendingCmd = 0;
            smpcExecute(c);
        }
    }
    frameCount++;
    if (ext) ext->frameTick();
}

} // namespace pc2

namespace pc2 {
static FILE* cartLogFile() { static FILE* f = getenv("PC2_CARTLOG") ? fopen(getenv("PC2_CARTLOG"), "w") : nullptr; return f; }
uint16_t Stv::cartIoRead16(uint32_t a)
{
    uint16_t v = cartIo ? cartIo->read16(a) : be16(&cart[a - 0x02000000]);
    if (FILE* f = cartLogFile()) if (cartIoAll || (a & 0x7FFFF0) == 0x7FFFF0) fprintf(f, "f%llu R16 %08X = %04X PC %08X\n", (unsigned long long)frameCount, a, v, master.PC);
    return v;
}
void Stv::cartIoWrite16(uint32_t a, uint16_t v)
{
    if (FILE* f = cartLogFile()) fprintf(f, "f%llu W16 %08X = %04X PC %08X\n", (unsigned long long)frameCount, a, v, master.PC);
    if (cartIo) cartIo->write16(a, v);
}
uint8_t Stv::cartIoRead8(uint32_t a) { uint16_t v = cartIoRead16(a & ~1u); return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8); }
void Stv::cartIoWrite8(uint32_t a, uint8_t v) { cartIoWrite16(a & ~1u, (a & 1) ? v : (uint16_t)(v << 8)); }
}
