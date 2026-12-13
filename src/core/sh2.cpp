// PrintClubEmu2 - Hitachi SH-2 (SH7604) interpreter
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "sh2.h"
#include <cstring>
#include <cstdlib>
#include <cstdio>

namespace pc2 {

static inline int32_t sext8(uint32_t v)  { return (int32_t)(int8_t)v; }
static inline int32_t sext12(uint32_t v) { return (v & 0x800) ? (int32_t)(v | 0xFFFFF000u) : (int32_t)v; }
static inline int32_t sext16(uint32_t v) { return (int32_t)(int16_t)v; }

Sh2::Sh2(const char* n) : name(n) {}

void Sh2::reset()
{
    fetchTag_ = 0xFFFFFFFFu; fetchPtr_ = nullptr;
    for (auto& r : R) r = 0;
    SR = 0xF0;             // I=15
    VBR = 0; GBR = 0; MACH = MACL = 0; PR = 0;
    std::memset(regs_, 0, sizeof(regs_));
    frt_tier = 0x01; frt_ftcsr = 0; frt_tcr = 0; frt_tocr = 0xE0;
    frt_frc = 0; frt_ocra = frt_ocrb = 0xFFFF; frt_icr = 0; frt_lastCycle = (int64_t)totalCycles;
    div_dvsr = div_dvdnth = div_dvdntl = div_dvcr = div_vcrdiv = 0;
    dma_[0] = DmaCh(); dma_[1] = DmaCh(); dmaor = 0;
    ipra = iprb = vcra = vcrb = vcrc = vcrd = vcrwdt = icr = 0;
    wdt_wtcsr = 0x18; wdt_wtcnt = 0; wdt_rstcsr = 0x1F;
    for (auto& b : bsc_) b = 0;
    bsc_[0] = 0x03F0; bsc_[1] = 0x00FC; bsc_[2] = 0xAAFF;   // BCR1/BCR2/WCR reset values
    ccr = 0; sbycr = 0;
    sleeping_ = false; inDelaySlot_ = false; nmiPending_ = false;
    PC = rd32(0);
    R[15] = rd32(4);
}

// ---------------------------------------------------------------------------
// Address decoding
//   0x0xxxxxxx cache area, 0x2xxxxxxx cache-through, 0x4 purge, 0x6 address array,
//   0xCxxxxxxx cache data array, 0xFFFF8000- SDRAM mode, 0xFFFFFE00- on-chip I/O
// The cache itself is not modelled (behaves as always-coherent), except the
// data array which is usable as 4KB RAM.
// ---------------------------------------------------------------------------
uint8_t Sh2::rd8(uint32_t a)
{
    switch (a >> 29) {
    case 0: case 1:
        if (rdPages) if (const uint8_t* p = rdPages[(a & 0x1FFFFFFF) >> 12]) return p[a & 0xFFF];
        return bus_->read8(a & 0x1FFFFFFF);
    case 6: return cacheData_[a & 0xFFF];
    case 7: if (a >= 0xFFFFFE00) return onRead8(a - 0xFFFFFE00); return 0;
    default: return 0;
    }
}
uint16_t Sh2::rd16(uint32_t a)
{
    switch (a >> 29) {
    case 0: case 1:
        if (rdPages) if (const uint8_t* p = rdPages[(a & 0x1FFFFFFF) >> 12]) { p += a & 0xFFE; return (uint16_t)(p[0] << 8 | p[1]); }
        return bus_->read16(a & 0x1FFFFFFE);
    case 6: { uint32_t o = a & 0xFFE; return (uint16_t)(cacheData_[o] << 8 | cacheData_[o + 1]); }
    case 7: if (a >= 0xFFFFFE00) return onRead16((a - 0xFFFFFE00) & ~1u); return 0;
    default: return 0;
    }
}
// Instruction fetch: memory pages are read directly (same result as rd16).
uint16_t Sh2::fetch16(uint32_t a)
{
    if (((a ^ fetchTag_) & 0xFFFFF000u) == 0) { const uint8_t* p = fetchPtr_ + (a & 0xFFE); return (uint16_t)(p[0] << 8 | p[1]); }
    if ((a >> 29) <= 1) {
        if (const uint8_t* pg = bus_->fetchPage(a & 0x1FFFF000u)) {
            fetchTag_ = a & 0xFFFFF000u; fetchPtr_ = pg;
            const uint8_t* p = pg + (a & 0xFFE); return (uint16_t)(p[0] << 8 | p[1]);
        }
    }
    return rd16(a);
}

uint32_t Sh2::rd32(uint32_t a)
{
    switch (a >> 29) {
    case 0: case 1:
        if (rdPages) if (const uint8_t* p = rdPages[(a & 0x1FFFFFFF) >> 12]) { p += a & 0xFFC; return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
        return bus_->read32(a & 0x1FFFFFFC);
    case 6: { uint32_t o = a & 0xFFC;
        return (uint32_t)cacheData_[o] << 24 | cacheData_[o + 1] << 16 | cacheData_[o + 2] << 8 | cacheData_[o + 3]; }
    case 7: if (a >= 0xFFFFFE00) return onRead32((a - 0xFFFFFE00) & ~3u); return 0;
    default: return 0;
    }
}
void Sh2::wr8(uint32_t a, uint8_t v)
{
    writes_++;
    if (watchAddr_ && ((a ^ watchAddr_) & 0x07FFFFFF) < 4) watchHit(a, v, 1);
    switch (a >> 29) {
    case 0: case 1:
        if (wrPages) if (uint8_t* p = wrPages[(a & 0x1FFFFFFF) >> 12]) { p[a & 0xFFF] = v; break; }
        bus_->write8(a & 0x1FFFFFFF, v); break;
    case 6: cacheData_[a & 0xFFF] = v; break;
    case 7: if (a >= 0xFFFFFE00) onWrite8(a - 0xFFFFFE00, v); break;
    default: break;   // purge / address array: ignored
    }
}
void Sh2::wr16(uint32_t a, uint16_t v)
{
    writes_++;
    if (watchAddr_ && ((a ^ watchAddr_) & 0x07FFFFFF) < 4) watchHit(a, v, 2);
    switch (a >> 29) {
    case 0: case 1:
        if (wrPages) if (uint8_t* p = wrPages[(a & 0x1FFFFFFF) >> 12]) { p += a & 0xFFE; p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; break; }
        bus_->write16(a & 0x1FFFFFFE, v); break;
    case 6: { uint32_t o = a & 0xFFE; cacheData_[o] = v >> 8; cacheData_[o + 1] = (uint8_t)v; break; }
    case 7: if (a >= 0xFFFFFE00) onWrite16((a - 0xFFFFFE00) & ~1u, v); break;
    default: break;
    }
}
void Sh2::wr32(uint32_t a, uint32_t v)
{
    // A long word pushed just below the stack pointer the last loop branch was
    // taken with is dead once the loop comes round with the same R15 (any
    // interrupt may overwrite that area), so it does not count as a write:
    // a wait loop that calls a subroutine is still an idle loop.
    writes_ += (uint32_t)(idle_.R[15] - a - 1u >= 0x100u);
    if (watchAddr_ && ((a ^ watchAddr_) & 0x07FFFFFF) < 4) watchHit(a, v, 4);
    switch (a >> 29) {
    case 0: case 1:
        if (wrPages) if (uint8_t* p = wrPages[(a & 0x1FFFFFFF) >> 12]) { p += a & 0xFFC; p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; break; }
        bus_->write32(a & 0x1FFFFFFC, v); break;
    case 6: { uint32_t o = a & 0xFFC; cacheData_[o] = v >> 24; cacheData_[o + 1] = (uint8_t)(v >> 16);
        cacheData_[o + 2] = (uint8_t)(v >> 8); cacheData_[o + 3] = (uint8_t)v; break; }
    case 7: if (a >= 0xFFFFFE00) onWrite32((a - 0xFFFFFE00) & ~3u, v); break;
    default: break;
    }
}

// ---------------------------------------------------------------------------
// On-chip peripheral registers
// ---------------------------------------------------------------------------
static bool is16bitReg(uint32_t off)
{
    switch (off) {
    case 0x60: case 0x62: case 0x64: case 0x66: case 0x68:
    case 0xE0: case 0xE2: case 0xE4:
        return true;
    }
    return false;
}

int Sh2::frtDivShift() const
{
    switch (frt_tcr & 3) { case 0: return 3; case 1: return 5; case 2: return 7; default: return 31; }
}

void Sh2::frtSync()
{
    int sh = frtDivShift();
    int64_t now = (int64_t)totalCycles + cyc_;
    if (sh == 31) { frt_lastCycle = now; return; }
    int64_t diff = now - frt_lastCycle;
    int64_t ticks = diff >> sh;
    if (ticks <= 0) return;
    frt_lastCycle += ticks << sh;
    while (ticks > 0) {
        uint32_t step = ticks > 0x10000 ? 0x10000 : (uint32_t)ticks;
        uint16_t before = frt_frc;
        frtCheckCompare(before, step);
        ticks -= step;
    }
}

// Advance FRC by `ticks` (<= 0x10000) and detect compare matches / overflow.
void Sh2::frtCheckCompare(uint16_t before, uint32_t ticks)
{
    uint32_t start = before;
    uint32_t end = start + ticks;          // may exceed 0xFFFF
    auto hit = [&](uint16_t ocr) -> bool {
        uint32_t t = ocr;
        if (t <= start) t += 0x10000;
        return t > start && t <= end;       // FRC passes through ocr (match when FRC == OCR)
    };
    bool matchA = hit(frt_ocra), matchB = hit(frt_ocrb);
    if (matchB) frt_ftcsr |= 0x04;
    if (matchA) {
        frt_ftcsr |= 0x08;
        if (frt_ftcsr & 0x01) {           // CCLRA: clear FRC on compare match A
            uint32_t t = frt_ocra; if (t <= start) t += 0x10000;
            uint32_t rest = end - t;
            frt_frc = 0;
            // continue counting from 0 after clearing
            uint32_t period = (uint32_t)frt_ocra + 1;
            if (period) rest %= period;
            frt_frc = (uint16_t)rest;
            return;
        }
    }
    if (end > 0xFFFF) frt_ftcsr |= 0x02;  // overflow
    frt_frc = (uint16_t)end;
}

void Sh2::frtInputCapture()
{
    frtSync();
    frt_icr = frt_frc;
    frt_ftcsr |= 0x80;
}

uint8_t Sh2::onRead8(uint32_t off)
{
    if (is16bitReg(off & ~1u)) {
        uint16_t v = onRead16(off & ~1u);
        return (off & 1) ? (uint8_t)v : (uint8_t)(v >> 8);
    }
    if (off >= 0x100) {
        uint32_t v = onRead32(off & ~3u);
        return (uint8_t)(v >> ((3 - (off & 3)) * 8));
    }
    switch (off) {
    case 0x04: return 0x84;                  // SCI SSR: TDRE|TEND
    case 0x10: return frt_tier;
    case 0x11: frtSync(); return frt_ftcsr;
    case 0x12: frtSync(); frt_tmp = (uint8_t)frt_frc; return (uint8_t)(frt_frc >> 8);
    case 0x13: return frt_tmp;
    case 0x14: return (uint8_t)(((frt_tocr & 0x10) ? frt_ocrb : frt_ocra) >> 8);
    case 0x15: return (uint8_t)((frt_tocr & 0x10) ? frt_ocrb : frt_ocra);
    case 0x16: return frt_tcr;
    case 0x17: return frt_tocr;
    case 0x18: frt_tmp = (uint8_t)frt_icr; return (uint8_t)(frt_icr >> 8);
    case 0x19: return frt_tmp;
    case 0x71: return dma_[0].drcr;
    case 0x72: return dma_[1].drcr;
    case 0x80: return wdt_wtcsr;
    case 0x81: return wdt_wtcnt;
    case 0x83: return wdt_rstcsr;
    case 0x91: return sbycr;
    case 0x92: return ccr;
    default: return regs_[off];
    }
}

uint16_t Sh2::onRead16(uint32_t off)
{
    switch (off) {
    case 0x60: return iprb;
    case 0x62: return vcra;
    case 0x64: return vcrb;
    case 0x66: return vcrc;
    case 0x68: return vcrd;
    case 0xE0: return icr;
    case 0xE2: return ipra;
    case 0xE4: return vcrwdt;
    }
    if (off >= 0x100) {
        uint32_t v = onRead32(off & ~3u);
        return (off & 2) ? (uint16_t)v : (uint16_t)(v >> 16);
    }
    return (uint16_t)(onRead8(off) << 8 | onRead8(off + 1));
}

uint32_t Sh2::onRead32(uint32_t off)
{
    if (off < 0x100) {
        return (uint32_t)onRead16(off) << 16 | onRead16(off + 2);
    }
    uint32_t o = off;
    if (o >= 0x100 && o < 0x140) {          // DIVU (0x120-0x13F mirrors 0x100-0x11F)
        switch (o & 0x1F) {
        case 0x00: return div_dvsr;
        case 0x04: return div_dvdntl;
        case 0x08: return div_dvcr;
        case 0x0C: return div_vcrdiv;
        case 0x10: return div_dvdnth;
        case 0x14: return div_dvdntl;
        case 0x18: return div_dvdnth;
        case 0x1C: return div_dvdntl;
        }
    }
    switch (o) {
    case 0x180: return dma_[0].sar;  case 0x184: return dma_[0].dar;
    case 0x188: return dma_[0].tcr;  case 0x18C: return dma_[0].chcr;
    case 0x190: return dma_[1].sar;  case 0x194: return dma_[1].dar;
    case 0x198: return dma_[1].tcr;  case 0x19C: return dma_[1].chcr;
    case 0x1A0: return dma_[0].vcr;  case 0x1A8: return dma_[1].vcr;
    case 0x1B0: return dmaor;
    }
    if (o >= 0x1E0) {
        uint32_t idx = (o - 0x1E0) >> 2;
        uint32_t v = bsc_[idx] & 0xFFFF;
        if (idx == 0) v = (v & 0x7FFF) | (isSlave ? 0x8000u : 0u);  // BCR1 MASTER bit
        return v;
    }
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v = v << 8 | regs_[(o + i) & 0x1FF];
    return v;
}

void Sh2::onWrite8(uint32_t off, uint8_t v)
{
    if (is16bitReg(off & ~1u)) {
        uint16_t cur = onRead16(off & ~1u);
        cur = (off & 1) ? (uint16_t)((cur & 0xFF00) | v) : (uint16_t)((cur & 0x00FF) | (v << 8));
        onWrite16(off & ~1u, cur);
        return;
    }
    if (off >= 0x100) {
        uint32_t cur = onRead32(off & ~3u);
        int sh = (3 - (off & 3)) * 8;
        cur = (cur & ~(0xFFu << sh)) | ((uint32_t)v << sh);
        onWrite32(off & ~3u, cur);
        return;
    }
    switch (off) {
    case 0x10: frt_tier = v | 0x01; return;
    case 0x11: frtSync(); frt_ftcsr = (frt_ftcsr & v & 0x8E) | (v & 0x01); return;
    case 0x12: frt_tmp = v; return;
    case 0x13: frtSync(); frt_frc = (uint16_t)(frt_tmp << 8 | v); return;
    case 0x14: frt_tmp = v; return;
    case 0x15: if (frt_tocr & 0x10) frt_ocrb = (uint16_t)(frt_tmp << 8 | v); else frt_ocra = (uint16_t)(frt_tmp << 8 | v); return;
    case 0x16: frtSync(); frt_tcr = v; return;
    case 0x17: frt_tocr = v | 0xE0; return;
    case 0x71: dma_[0].drcr = v; return;
    case 0x72: dma_[1].drcr = v; return;
    case 0x91: sbycr = v; return;
    case 0x92: ccr = v; return;
    default: regs_[off] = v; return;
    }
}

void Sh2::onWrite16(uint32_t off, uint16_t v)
{
    switch (off) {
    case 0x60: iprb = v; return;
    case 0x62: vcra = v; return;
    case 0x64: vcrb = v; return;
    case 0x66: vcrc = v; return;
    case 0x68: vcrd = v; return;
    case 0xE0: icr = v; return;
    case 0xE2: ipra = v; return;
    case 0xE4: vcrwdt = v; return;
    case 0x80:  // WDT: 0xA5xx -> WTCSR, 0x5Axx -> WTCNT
        if ((v >> 8) == 0xA5) wdt_wtcsr = (uint8_t)v;
        else if ((v >> 8) == 0x5A) wdt_wtcnt = (uint8_t)v;
        return;
    case 0x82:
        if ((v >> 8) == 0xA5) wdt_rstcsr = (uint8_t)((wdt_rstcsr & 0x80 & v) | (v & 0x60) | 0x1F);
        return;
    }
    if (off >= 0x100) {
        uint32_t cur = onRead32(off & ~3u);
        cur = (off & 2) ? ((cur & 0xFFFF0000u) | v) : ((cur & 0xFFFFu) | ((uint32_t)v << 16));
        onWrite32(off & ~3u, cur);
        return;
    }
    onWrite8(off, (uint8_t)(v >> 8));
    onWrite8(off + 1, (uint8_t)v);
}

void Sh2::onWrite32(uint32_t off, uint32_t v)
{
    if (off < 0x100) {
        onWrite16(off, (uint16_t)(v >> 16));
        onWrite16(off + 2, (uint16_t)v);
        return;
    }
    if (off >= 0x100 && off < 0x140) {
        switch (off & 0x1F) {
        case 0x00: div_dvsr = v; return;
        case 0x04: div_dvdntl = v; div_dvdnth = (v & 0x80000000u) ? 0xFFFFFFFFu : 0; divu32(); return;
        case 0x08: div_dvcr = v & 3; return;
        case 0x0C: div_vcrdiv = v & 0xFFFF; return;
        case 0x10: div_dvdnth = v; return;
        case 0x14: div_dvdntl = v; divu64(); return;
        case 0x18: div_dvdnth = v; return;
        case 0x1C: div_dvdntl = v; return;
        }
    }
    switch (off) {
    case 0x180: dma_[0].sar = v; return;
    case 0x184: dma_[0].dar = v; return;
    case 0x188: dma_[0].tcr = v & 0xFFFFFF; return;
    case 0x18C: { uint32_t te = dma_[0].chcr & v & 2; dma_[0].chcr = (v & ~2u) | te; dmaKick(0); return; }
    case 0x190: dma_[1].sar = v; return;
    case 0x194: dma_[1].dar = v; return;
    case 0x198: dma_[1].tcr = v & 0xFFFFFF; return;
    case 0x19C: { uint32_t te = dma_[1].chcr & v & 2; dma_[1].chcr = (v & ~2u) | te; dmaKick(1); return; }
    case 0x1A0: dma_[0].vcr = v & 0x7F; return;
    case 0x1A8: dma_[1].vcr = v & 0x7F; return;
    case 0x1B0: dmaor = (dmaor & v & 6) | (v & 0x9); dmaKick(0); dmaKick(1); return;
    }
    if (off >= 0x1E0) {
        // BSC registers are write-protected by the 0xA55A key in the upper half
        if ((v >> 16) == 0xA55A) bsc_[(off - 0x1E0) >> 2] = v & 0xFFFF;
        return;
    }
    for (int i = 0; i < 4; i++) regs_[(off + i) & 0x1FF] = (uint8_t)(v >> (24 - 8 * i));
}

void Sh2::divu32()
{
    int32_t dvsr = (int32_t)div_dvsr;
    int32_t dvd = (int32_t)div_dvdntl;
    if (dvsr == 0 || (dvd == INT32_MIN && dvsr == -1)) {
        div_dvcr |= 1;
        div_dvdnth = (uint32_t)dvd;
        div_dvdntl = (dvd >= 0) == (dvsr >= 0) ? 0x7FFFFFFFu : 0x80000000u;
        return;
    }
    div_dvdntl = (uint32_t)(dvd / dvsr);
    div_dvdnth = (uint32_t)(dvd % dvsr);
}

void Sh2::divu64()
{
    int64_t dvd = (int64_t)((uint64_t)div_dvdnth << 32 | div_dvdntl);
    int32_t dvsr = (int32_t)div_dvsr;
    if (dvsr == 0) {
        div_dvcr |= 1;
        div_dvdntl = (dvd >= 0) ? 0x7FFFFFFFu : 0x80000000u;
        return;
    }
    int64_t q = dvd / dvsr;
    int64_t r = dvd % dvsr;
    if (q > INT32_MAX || q < INT32_MIN) {
        div_dvcr |= 1;
        div_dvdntl = ((dvd >= 0) == (dvsr >= 0)) ? 0x7FFFFFFFu : 0x80000000u;
        div_dvdnth = (uint32_t)r;
        return;
    }
    div_dvdntl = (uint32_t)q;
    div_dvdnth = (uint32_t)r;
}

void Sh2::dmaKick(int ch)
{
    DmaCh& d = dma_[ch];
    if (!(dmaor & 1) || (dmaor & 6)) return;          // DME off, or NMI/address-error flag set
    if (!(d.chcr & 1) || (d.chcr & 2)) return;         // DE off or already ended
    if (!(d.chcr & 0x200)) return;                     // only auto-request is modelled here
    int ts = (d.chcr >> 10) & 3;
    int unit = ts == 0 ? 1 : ts == 1 ? 2 : ts == 2 ? 4 : 16;
    int sm = (d.chcr >> 12) & 3, dm = (d.chcr >> 14) & 3;
    uint32_t count = d.tcr ? d.tcr : 0x1000000;
    for (uint32_t i = 0; i < count; i++) {
        if (ts == 3) {
            for (int k = 0; k < 4; k++) wr32(d.dar + k * 4, rd32(d.sar + k * 4));
            d.sar += 16;               // 16-byte units always increment source
            if (dm == 1) d.dar += 16; else if (dm == 2) d.dar -= 16;
            i += 3;                    // TCR counts longwords in 16-byte mode
        } else {
            switch (unit) {
            case 1: wr8 (d.dar, rd8 (d.sar)); break;
            case 2: wr16(d.dar, rd16(d.sar)); break;
            case 4: wr32(d.dar, rd32(d.sar)); break;
            }
            if (sm == 1) d.sar += unit; else if (sm == 2) d.sar -= unit;
            if (dm == 1) d.dar += unit; else if (dm == 2) d.dar -= unit;
        }
        cyc_ += 2;
    }
    d.tcr = 0;
    d.chcr |= 2;
}

// Returns level of highest pending on-chip interrupt (0 if none) and its vector.
int Sh2::pendingOnChip(uint32_t& vec)
{
    int best = 0;
    // DIVU
    if ((div_dvcr & 3) == 3) {
        int lv = (ipra >> 12) & 15;
        if (lv > best) { best = lv; vec = div_vcrdiv & 0x7F; }
    }
    // DMAC (IE and TE)
    for (int ch = 0; ch < 2; ch++) {
        if ((dma_[ch].chcr & 6) == 6) {
            int lv = (ipra >> 8) & 15;
            if (lv > best) { best = lv; vec = dma_[ch].vcr & 0x7F; }
        }
    }
    // FRT
    if (frt_tier & frt_ftcsr & 0x8E) {
        frtSync();
        int lv = (iprb >> 8) & 15;
        uint8_t act = frt_tier & frt_ftcsr;
        if (lv > best) {
            if (act & 0x80)       { best = lv; vec = (vcrc >> 8) & 0x7F; }   // ICI
            else if (act & 0x0C)  { best = lv; vec = vcrc & 0x7F; }          // OCI
            else if (act & 0x02)  { best = lv; vec = (vcrd >> 8) & 0x7F; }   // OVI
        }
    }
    return best;
}

void Sh2::exception(uint32_t vecNum, uint32_t newLevel, bool setLevel)
{
    R[15] -= 4; wr32(R[15], SR);
    R[15] -= 4; wr32(R[15], PC);
    if (setLevel) SR = (SR & ~0xF0u) | ((newLevel & 15) << 4);
    PC = rd32(VBR + vecNum * 4);
    cyc_ += 8;
}

// Cheap test: true when checkInterrupts() could possibly take an interrupt
// (same conditions it evaluates, without computing vectors).
bool Sh2::interruptMaybe() const
{
    if (nmiPending_ || irl_ > (int)((SR >> 4) & 15)) return true;
    if ((div_dvcr & 3) == 3) return true;
    if ((dma_[0].chcr & 6) == 6 || (dma_[1].chcr & 6) == 6) return true;
    return (frt_tier & frt_ftcsr & 0x8E) != 0;
}

bool Sh2::checkInterrupts()
{
    int imask = (SR >> 4) & 15;
    if (nmiPending_) {
        nmiPending_ = false;
        sleeping_ = false;
        exception(11, 15, true);
        return true;
    }
    uint32_t ocVec = 0;
    int oc = pendingOnChip(ocVec);
    int lvl = irl_;
    if (lvl > imask && lvl >= oc) {
        uint8_t v = bus_->irqAck(lvl);
        sleeping_ = false;
        exception(v, (uint32_t)lvl, true);
        return true;
    }
    if (oc > imask) {
        sleeping_ = false;
        exception(ocVec, (uint32_t)oc, true);
        return true;
    }
    return false;
}

void Sh2::illegal(uint16_t op, bool inSlot)
{
    (void)op;
    if (inSlot) exception(6, 0, false);
    else { PC -= 2; exception(4, 0, false); }
}

// debug: PC2_WATCH=<hex address> prints every write to that long word
uint32_t Sh2::watchAddr_ = [] { const char* e = std::getenv("PC2_WATCH"); return e ? (uint32_t)std::strtoul(e, nullptr, 16) & ~3u : 0u; }();
void Sh2::watchHit(uint32_t a, uint32_t v, int size)
{
    std::fprintf(stderr, "WATCH %s PC=%08X PR=%08X W%d %08X=%X\n", isSlave ? "slave" : "master", PC, PR, size, a, v);
}

void Sh2::idleCheck(uint32_t branchPc)
{
    IdleSnap n;
    n.branchPc = branchPc; n.writes = writes_;
    std::memcpy(n.R, R, sizeof R);
    n.SR = SR; n.MACH = MACH; n.MACL = MACL; n.PR = PR; n.GBR = GBR;
    if (std::memcmp(&n, &idle_, sizeof n) == 0) idleHit_ = true;
    else idle_ = n;
}

int64_t Sh2::run(int64_t cycles)
{
    cyc_ = 0;
    idleParked = false;
    if (halted_) { totalCycles += cycles; return cycles; }
    while (cyc_ < cycles) {
        if (sleeping_) {
            if (!checkInterrupts()) { cyc_ = cycles; break; }
            continue;
        }
        step();
        if (idleHit_) {
            idleHit_ = false;
            if (cyc_ < cycles) { idleSkipped += (uint64_t)(cycles - cyc_); cyc_ = cycles; }
            idleParked = true;
        }
    }
    totalCycles += cyc_;
    return cyc_;
}

// Instructions after which interrupts are not accepted (SH-2 manual 6.4.2)
static inline bool blocksInterrupt(uint16_t op)
{
    switch (op & 0xF00F) {
    case 0x0002: case 0x000A:                 // STC / STS Rn
        return true;
    case 0x4003: case 0x4007: case 0x4002: case 0x4006:  // STC.L / LDC.L / STS.L / LDS.L
    case 0x400E: case 0x400A:                 // LDC / LDS
        return true;
    }
    return false;
}

void Sh2::step()
{
    uint32_t pc = PC;
    uint16_t op = fetch16(pc);
    instructions++;
    if (traceHook) traceHook(*this, pc, op);
    PC = pc + 2;
    cyc_ += 1;
    exec(op);
    if (PC < pc && pc - PC <= 32 && idleSkip) idleCheck(pc);
    if (!blocksInterrupt(op) && interruptMaybe()) checkInterrupts();
}

// Executes the instruction at slotPc as a delay slot. PC must already be set to
// the branch target by the caller AFTER this returns.
void Sh2::delaySlot(uint32_t slotPc)
{
    uint16_t op = fetch16(slotPc);
    if (traceHook) traceHook(*this, slotPc, op);
    uint32_t save = PC;
    PC = slotPc + 2;
    inDelaySlot_ = true;
    cyc_ += 1;
    exec(op);
    inDelaySlot_ = false;
    (void)save;
}

#define RN R[(op >> 8) & 15]
#define RM R[(op >> 4) & 15]
#define NN ((op >> 8) & 15)
#define MM ((op >> 4) & 15)

void Sh2::exec(uint16_t op)
{
    const uint32_t ia = PC - 2;               // address of this instruction
    // "PC" as seen by PC-relative addressing: instruction address + 4.
    // In a delay slot, the branch target is already latched in slotTarget_.
    const uint32_t pcv = ia + 4;
    switch (op >> 12) {
    case 0x0:
        switch (op & 0xF) {
        case 0x2:
            switch ((op >> 4) & 0xF) {
            case 0: RN = SR; return;
            case 1: RN = GBR; return;
            case 2: RN = VBR; return;
            }
            break;
        case 0x3:
            switch ((op >> 4) & 0xF) {
            case 0: { // BSRF Rm
                if (inDelaySlot_) break;
                uint32_t t = pcv + R[NN];
                PR = pcv; delaySlot(ia + 2); PC = t; cyc_ += 1; return; }
            case 2: { // BRAF Rm
                if (inDelaySlot_) break;
                uint32_t t = pcv + R[NN];
                delaySlot(ia + 2); PC = t; cyc_ += 1; return; }
            }
            break;
        case 0x4: wr8 (RN + R[0], (uint8_t)RM); return;
        case 0x5: wr16(RN + R[0], (uint16_t)RM); return;
        case 0x6: wr32(RN + R[0], RM); return;
        case 0x7: MACL = RN * RM; cyc_ += 1; return;     // MUL.L
        case 0x8:
            switch ((op >> 4) & 0xF) {
            case 0: setT(false); return;                     // CLRT
            case 1: setT(true); return;                      // SETT
            case 2: MACH = MACL = 0; return;                 // CLRMAC
            }
            break;
        case 0x9:
            switch ((op >> 4) & 0xF) {
            case 0: return;                                  // NOP
            case 1: SR &= ~0x301u; return;                   // DIV0U: M=Q=T=0
            case 2: RN = SR & 1; return;                     // MOVT
            }
            break;
        case 0xA:
            switch ((op >> 4) & 0xF) {
            case 0: RN = MACH; return;
            case 1: RN = MACL; return;
            case 2: RN = PR; return;
            }
            break;
        case 0xB:
            switch ((op >> 4) & 0xF) {
            case 0: { if (inDelaySlot_) break; uint32_t t = PR; delaySlot(ia + 2); PC = t; cyc_ += 1; return; } // RTS
            case 1: sleeping_ = true; cyc_ += 2; return;     // SLEEP
            case 2: { // RTE
                if (inDelaySlot_) break;
                uint32_t t = rd32(R[15]); R[15] += 4;
                SR = rd32(R[15]) & 0x3F3; R[15] += 4;
                delaySlot(ia + 2); PC = t; cyc_ += 3; return; }
            }
            break;
        case 0xC: RN = (uint32_t)sext8(rd8 (RM + R[0])); return;
        case 0xD: RN = (uint32_t)sext16(rd16(RM + R[0])); return;
        case 0xE: RN = rd32(RM + R[0]); return;
        case 0xF: { // MAC.L @Rm+,@Rn+
            int32_t a = (int32_t)rd32(RN); RN += 4;
            int32_t b = (int32_t)rd32(RM); RM += 4;
            int64_t mac = (int64_t)((uint64_t)MACH << 32 | MACL);
            int64_t res = mac + (int64_t)a * (int64_t)b;
            if (SR & 2) {
                const int64_t mx = 0x00007FFFFFFFFFFFLL, mn = -0x0000800000000000LL;
                if (res > mx) res = mx; else if (res < mn) res = mn;
            }
            MACH = (uint32_t)((uint64_t)res >> 32); MACL = (uint32_t)res;
            cyc_ += 2; return; }
        }
        break;

    case 0x1: wr32(RN + ((op & 0xF) << 2), RM); return;   // MOV.L Rm,@(disp,Rn)

    case 0x2:
        switch (op & 0xF) {
        case 0x0: wr8 (RN, (uint8_t)RM); return;
        case 0x1: wr16(RN, (uint16_t)RM); return;
        case 0x2: wr32(RN, RM); return;
        case 0x4: { uint32_t v = RM; RN -= 1; wr8 (RN, (uint8_t)v); return; }
        case 0x5: { uint32_t v = RM; RN -= 2; wr16(RN, (uint16_t)v); return; }
        case 0x6: { uint32_t v = RM; RN -= 4; wr32(RN, v); return; }
        case 0x7: { // DIV0S
            uint32_t q = RN >> 31, m = RM >> 31;
            SR = (SR & ~0x301u) | (q << 8) | (m << 9) | (q ^ m);
            return; }
        case 0x8: setT((RN & RM) == 0); return;
        case 0x9: RN &= RM; return;
        case 0xA: RN ^= RM; return;
        case 0xB: RN |= RM; return;
        case 0xC: { uint32_t t = RN ^ RM;
            setT(!(t & 0xFF000000) || !(t & 0x00FF0000) || !(t & 0x0000FF00) || !(t & 0x000000FF)); return; }
        case 0xD: RN = (RN >> 16) | (RM << 16); return;                 // XTRCT
        case 0xE: MACL = (uint32_t)(uint16_t)RN * (uint32_t)(uint16_t)RM; return;   // MULU.W
        case 0xF: MACL = (uint32_t)((int32_t)(int16_t)RN * (int32_t)(int16_t)RM); return; // MULS.W
        }
        break;

    case 0x3:
        switch (op & 0xF) {
        case 0x0: setT(RN == RM); return;
        case 0x2: setT(RN >= RM); return;
        case 0x3: setT((int32_t)RN >= (int32_t)RM); return;
        case 0x4: { // DIV1
            uint32_t& rn = RN; uint32_t tmp2 = RM;
            uint32_t oldQ = (SR >> 8) & 1, M = (SR >> 9) & 1;
            uint32_t Q = rn >> 31;
            rn = (rn << 1) | (SR & 1);
            uint32_t tmp0 = rn, tmp1;
            if (oldQ == 0) {
                if (M == 0) { rn -= tmp2; tmp1 = rn > tmp0; Q = Q == 0 ? tmp1 : (tmp1 == 0); }
                else        { rn += tmp2; tmp1 = rn < tmp0; Q = Q == 0 ? (tmp1 == 0) : tmp1; }
            } else {
                if (M == 0) { rn += tmp2; tmp1 = rn < tmp0; Q = Q == 0 ? tmp1 : (tmp1 == 0); }
                else        { rn -= tmp2; tmp1 = rn > tmp0; Q = Q == 0 ? (tmp1 == 0) : tmp1; }
            }
            SR = (SR & ~0x101u) | (Q << 8) | (Q == M ? 1u : 0u);
            return; }
        case 0x5: { uint64_t r = (uint64_t)RN * (uint64_t)RM; MACH = (uint32_t)(r >> 32); MACL = (uint32_t)r; cyc_ += 1; return; }
        case 0x6: setT(RN > RM); return;
        case 0x7: setT((int32_t)RN > (int32_t)RM); return;
        case 0x8: RN -= RM; return;
        case 0xA: { uint32_t rn = RN, rm = RM; uint32_t t = rn - rm; uint32_t r = t - (SR & 1);
            setT(rn < rm || t < r); RN = r; return; }                       // SUBC
        case 0xB: { int32_t a = (int32_t)RN, b = (int32_t)RM; int64_t r = (int64_t)a - b;
            RN = (uint32_t)r; setT(r > INT32_MAX || r < INT32_MIN); return; } // SUBV
        case 0xC: RN += RM; return;
        case 0xD: { int64_t r = (int64_t)(int32_t)RN * (int64_t)(int32_t)RM; MACH = (uint32_t)((uint64_t)r >> 32); MACL = (uint32_t)r; cyc_ += 1; return; }
        case 0xE: { uint32_t rn = RN, rm = RM; uint32_t t = rn + rm; uint32_t r = t + (SR & 1);
            setT(t < rn || r < t); RN = r; return; }                         // ADDC
        case 0xF: { int32_t a = (int32_t)RN, b = (int32_t)RM; int64_t r = (int64_t)a + b;
            RN = (uint32_t)r; setT(r > INT32_MAX || r < INT32_MIN); return; } // ADDV
        }
        break;

    case 0x4:
        if ((op & 0xF) == 0xF) { // MAC.W @Rm+,@Rn+
            int16_t a = (int16_t)rd16(RN); RN += 2;
            int16_t b = (int16_t)rd16(RM); RM += 2;
            int32_t prod = (int32_t)a * (int32_t)b;
            if (SR & 2) {
                int64_t r = (int64_t)(int32_t)MACL + prod;
                if (r > INT32_MAX) { r = INT32_MAX; MACH |= 1; }
                else if (r < INT32_MIN) { r = INT32_MIN; MACH |= 1; }
                MACL = (uint32_t)r;
            } else {
                int64_t mac = (int64_t)((uint64_t)MACH << 32 | MACL) + prod;
                MACH = (uint32_t)((uint64_t)mac >> 32); MACL = (uint32_t)mac;
            }
            cyc_ += 1; return;
        }
        switch (op & 0xFF) {
        case 0x00: setT(RN >> 31); RN <<= 1; return;                          // SHLL
        case 0x01: setT(RN & 1); RN >>= 1; return;                            // SHLR
        case 0x02: RN -= 4; wr32(RN, MACH); return;
        case 0x03: RN -= 4; wr32(RN, SR); cyc_ += 1; return;
        case 0x04: { uint32_t v = RN; setT(v >> 31); RN = (v << 1) | (v >> 31); return; } // ROTL
        case 0x05: { uint32_t v = RN; setT(v & 1); RN = (v >> 1) | (v << 31); return; }   // ROTR
        case 0x06: MACH = rd32(RN); RN += 4; return;
        case 0x07: SR = rd32(RN) & 0x3F3; RN += 4; cyc_ += 2; return;
        case 0x08: RN <<= 2; return;
        case 0x09: RN >>= 2; return;
        case 0x0A: MACH = RN; return;
        case 0x0B: { if (inDelaySlot_) break; uint32_t t = RN; PR = pcv; delaySlot(ia + 2); PC = t; cyc_ += 1; return; } // JSR
        case 0x0E: SR = RN & 0x3F3; return;
        case 0x10: RN -= 1; setT(RN == 0); return;                            // DT
        case 0x11: setT((int32_t)RN >= 0); return;                            // CMP/PZ
        case 0x12: RN -= 4; wr32(RN, MACL); return;
        case 0x13: RN -= 4; wr32(RN, GBR); cyc_ += 1; return;
        case 0x15: setT((int32_t)RN > 0); return;                             // CMP/PL
        case 0x16: MACL = rd32(RN); RN += 4; return;
        case 0x17: GBR = rd32(RN); RN += 4; cyc_ += 2; return;
        case 0x18: RN <<= 8; return;
        case 0x19: RN >>= 8; return;
        case 0x1A: MACL = RN; return;
        case 0x1B: { uint8_t v = rd8(RN); setT(v == 0); wr8(RN, v | 0x80); cyc_ += 3; return; } // TAS.B
        case 0x1E: GBR = RN; return;
        case 0x20: setT(RN >> 31); RN <<= 1; return;                          // SHAL
        case 0x21: setT(RN & 1); RN = (uint32_t)((int32_t)RN >> 1); return;   // SHAR
        case 0x22: RN -= 4; wr32(RN, PR); return;
        case 0x23: RN -= 4; wr32(RN, VBR); cyc_ += 1; return;
        case 0x24: { uint32_t v = RN; uint32_t t = SR & 1; setT(v >> 31); RN = (v << 1) | t; return; }   // ROTCL
        case 0x25: { uint32_t v = RN; uint32_t t = SR & 1; setT(v & 1); RN = (v >> 1) | (t << 31); return; } // ROTCR
        case 0x26: PR = rd32(RN); RN += 4; return;
        case 0x27: VBR = rd32(RN); RN += 4; cyc_ += 2; return;
        case 0x28: RN <<= 16; return;
        case 0x29: RN >>= 16; return;
        case 0x2A: PR = RN; return;
        case 0x2B: { if (inDelaySlot_) break; uint32_t t = RN; delaySlot(ia + 2); PC = t; cyc_ += 1; return; } // JMP
        case 0x2E: VBR = RN; return;
        }
        break;

    case 0x5: RN = rd32(RM + ((op & 0xF) << 2)); return;  // MOV.L @(disp,Rm),Rn

    case 0x6:
        switch (op & 0xF) {
        case 0x0: RN = (uint32_t)sext8(rd8(RM)); return;
        case 0x1: RN = (uint32_t)sext16(rd16(RM)); return;
        case 0x2: RN = rd32(RM); return;
        case 0x3: RN = RM; return;
        case 0x4: { uint32_t a = RM; uint32_t v = (uint32_t)sext8(rd8(a));  if (MM != NN) RM = a + 1; RN = v; return; }
        case 0x5: { uint32_t a = RM; uint32_t v = (uint32_t)sext16(rd16(a)); if (MM != NN) RM = a + 2; RN = v; return; }
        case 0x6: { uint32_t a = RM; uint32_t v = rd32(a); if (MM != NN) RM = a + 4; RN = v; return; }
        case 0x7: RN = ~RM; return;
        case 0x8: { uint32_t v = RM; RN = (v & 0xFFFF0000u) | ((v & 0xFF) << 8) | ((v >> 8) & 0xFF); return; }
        case 0x9: { uint32_t v = RM; RN = (v << 16) | (v >> 16); return; }
        case 0xA: { uint32_t rm = RM; uint32_t t = 0 - rm; uint32_t r = t - (SR & 1);
            setT(0 < rm || t < r); RN = r; return; }                           // NEGC
        case 0xB: RN = 0 - RM; return;
        case 0xC: RN = RM & 0xFF; return;
        case 0xD: RN = RM & 0xFFFF; return;
        case 0xE: RN = (uint32_t)sext8(RM); return;
        case 0xF: RN = (uint32_t)sext16(RM); return;
        }
        break;

    case 0x7: RN += (uint32_t)sext8(op & 0xFF); return;   // ADD #imm,Rn

    case 0x8:
        switch ((op >> 8) & 0xF) {
        case 0x0: wr8 (RM + (op & 0xF), (uint8_t)R[0]); return;
        case 0x1: wr16(RM + ((op & 0xF) << 1), (uint16_t)R[0]); return;
        case 0x4: R[0] = (uint32_t)sext8(rd8(RM + (op & 0xF))); return;
        case 0x5: R[0] = (uint32_t)sext16(rd16(RM + ((op & 0xF) << 1))); return;
        case 0x8: setT(R[0] == (uint32_t)sext8(op & 0xFF)); return;
        case 0x9: if (inDelaySlot_) break; if (T()) { PC = pcv + (sext8(op & 0xFF) << 1); cyc_ += 2; } return;  // BT
        case 0xB: if (inDelaySlot_) break; if (!T()) { PC = pcv + (sext8(op & 0xFF) << 1); cyc_ += 2; } return; // BF
        case 0xD: { if (inDelaySlot_) break; if (T()) { uint32_t t = pcv + (sext8(op & 0xFF) << 1); delaySlot(ia + 2); PC = t; } return; } // BT/S
        case 0xF: { if (inDelaySlot_) break; if (!T()) { uint32_t t = pcv + (sext8(op & 0xFF) << 1); delaySlot(ia + 2); PC = t; } return; } // BF/S
        }
        break;

    case 0x9: RN = (uint32_t)sext16(rd16(pcv + ((op & 0xFF) << 1))); return;   // MOV.W @(disp,PC),Rn
    case 0xA: { if (inDelaySlot_) break; uint32_t t = pcv + (sext12(op & 0xFFF) << 1); delaySlot(ia + 2); PC = t; cyc_ += 1; return; } // BRA
    case 0xB: { if (inDelaySlot_) break; uint32_t t = pcv + (sext12(op & 0xFFF) << 1); PR = pcv; delaySlot(ia + 2); PC = t; cyc_ += 1; return; } // BSR

    case 0xC: {
        uint32_t d = op & 0xFF;
        switch ((op >> 8) & 0xF) {
        case 0x0: wr8 (GBR + d, (uint8_t)R[0]); return;
        case 0x1: wr16(GBR + (d << 1), (uint16_t)R[0]); return;
        case 0x2: wr32(GBR + (d << 2), R[0]); return;
        case 0x3: { // TRAPA
            if (inDelaySlot_) break;
            R[15] -= 4; wr32(R[15], SR);
            R[15] -= 4; wr32(R[15], PC);
            PC = rd32(VBR + d * 4); cyc_ += 7; return; }
        case 0x4: R[0] = (uint32_t)sext8(rd8(GBR + d)); return;
        case 0x5: R[0] = (uint32_t)sext16(rd16(GBR + (d << 1))); return;
        case 0x6: R[0] = rd32(GBR + (d << 2)); return;
        case 0x7: R[0] = (pcv & ~3u) + (d << 2); return;                       // MOVA
        case 0x8: setT((R[0] & d) == 0); return;
        case 0x9: R[0] &= d; return;
        case 0xA: R[0] ^= d; return;
        case 0xB: R[0] |= d; return;
        case 0xC: setT((rd8(GBR + R[0]) & d) == 0); cyc_ += 2; return;
        case 0xD: { uint32_t a = GBR + R[0]; wr8(a, rd8(a) & d); cyc_ += 2; return; }
        case 0xE: { uint32_t a = GBR + R[0]; wr8(a, rd8(a) ^ d); cyc_ += 2; return; }
        case 0xF: { uint32_t a = GBR + R[0]; wr8(a, rd8(a) | d); cyc_ += 2; return; }
        }
        break; }

    case 0xD: RN = rd32((pcv & ~3u) + ((op & 0xFF) << 2)); return;            // MOV.L @(disp,PC),Rn
    case 0xE: RN = (uint32_t)sext8(op & 0xFF); return;                           // MOV #imm,Rn
    case 0xF: break;
    }
    illegal(op, inDelaySlot_);
}

} // namespace pc2

namespace pc2 {
std::string Sh2::debugState()
{
    char b[512];
    std::snprintf(b, sizeof b, "%s PC=%08X SR=%03X VBR=%08X irl=%d | FRT tier=%02X ftcsr=%02X tcr=%02X | DIVU dvcr=%X | DMA chcr0=%X chcr1=%X dmaor=%X | IPRA=%04X IPRB=%04X VCRA=%04X VCRB=%04X VCRC=%04X VCRD=%04X VCRDIV=%X VCRDMA=%X/%X",
        name, PC, SR, VBR, irl_, frt_tier, frt_ftcsr, frt_tcr, div_dvcr, dma_[0].chcr, dma_[1].chcr, dmaor,
        ipra, iprb, vcra, vcrb, vcrc, vcrd, div_vcrdiv, dma_[0].vcr, dma_[1].vcr);
    return b;
}
}
