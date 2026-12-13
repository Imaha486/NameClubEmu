// NameClubEmu - Name Club (Sega ST-V) cabinet peripherals: the card printer
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "ncboard.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pc2 {

static FILE* ncLog() { static FILE* f = std::getenv("NC_LOG") ? std::fopen(std::getenv("NC_LOG"), "w") : nullptr; return f; }

NcBoard::NcBoard(Stv& stv) : stv_(stv) {}

void NcBoard::attach()
{
    stv_.ext = this;
    // plain memory for the CPUs, except the page with the request/status registers
    stv_.mapMemory(0x00501000, mem.data() + 0x1000, (uint32_t)mem.size() - 0x1000);
    stv_.rdPages_[0x500] = nullptr; stv_.wrPages_[0x500] = nullptr;
}

void NcBoard::reset()
{
    std::fill(mem.begin(), mem.end(), 0);
    lastCmd_ = 0xFFFF; busy_ = 0; printing_ = false; printT_ = 0; printed_ = 0; copies_ = 0;
}

uint8_t NcBoard::extRead8(uint32_t a)
{
    return a >= 0x500000 && a < 0x800000 ? mem[a - 0x500000] : 0;
}

void NcBoard::extWrite8(uint32_t a, uint8_t v)
{
    if (a >= 0x500000 && a < 0x800000) mem[a - 0x500000] = v;
}

void NcBoard::frameTick()
{
    uint16_t cmd = reg(0x00);
    if (cmd != lastCmd_) {
        if (FILE* f = ncLog()) {
            std::fprintf(f, "f%llu request %u :", (unsigned long long)stv_.frameCount, cmd);
            for (int i = 0x12; i < 0x2A; i += 2) std::fprintf(f, " %02X=%u", i, reg(i));
            std::fprintf(f, "\n");
        }
        lastCmd_ = cmd; busy_ = 0;
    }
    if (cmd >= 1 && cmd <= 10) {
        // the printer takes a moment, then answers with its status
        int need = cmd == 5 ? 60 : 8;
        if (++busy_ >= need) {
            if (status == 0) {
                if (cmd == 5) {                       // start printing
                    copies_ = reg(0x14); if (copies_ < 1) copies_ = 1;
                    printing_ = true; printT_ = 0; printed_ = 0;
                    setReg(0x26, 0);
                    if (onPrintStart) onPrintStart(copies_);
                }
                if (cmd == 7) {                       // counters
                    setReg(0x02, (uint16_t)(servCount_ >> 16)); setReg(0x04, (uint16_t)servCount_);
                    setReg(0x0A, (uint16_t)(totalCount_ >> 16)); setReg(0x0C, (uint16_t)totalCount_);
                }
                if (cmd == 8) servCount_ = 0;
            }
            setReg(0x00, (uint16_t)status);
            lastCmd_ = (uint16_t)status;
        }
    }
    if (printing_) {
        if (++printT_ >= (cardFrames > 0 ? cardFrames : 1)) {
            printT_ = 0; printed_++; servCount_++; totalCount_++;
            setReg(0x26, (uint16_t)printed_);         // cards finished so far
            if (FILE* f = ncLog()) std::fprintf(f, "f%llu card %d of %d\n", (unsigned long long)stv_.frameCount, printed_, copies_);
            if (onCardDone) onCardDone(printed_, copies_);
            if (printed_ >= copies_) printing_ = false;
        }
    }
}

int NcBoard::textGlyphs() const
{
    int n = 0;
    while (n < 128 && pbyte(0x17CE00 + n * 16) != 0) n++;
    return n;
}

void NcBoard::composeCard(std::vector<uint32_t>& out, int& w, int& h) const
{
    w = kCardW; h = kCardH;
    out.assign((size_t)w * h, 0x00FFFFFF);
    // the picture
    int px = reg(0x1C), py = reg(0x1E), pw = reg(0x20), ph = reg(0x22);
    if (pw > 0 && ph > 0 && (size_t)0x40 + (size_t)pw * ph * 3 <= 0x17CE00) {
        for (int y = 0; y < ph; y++) {
            int dy = py + y; if (dy < 0 || dy >= h) continue;
            for (int x = 0; x < pw; x++) {
                int dx = px + x; if (dx < 0 || dx >= w) continue;
                uint32_t o = 0x40 + ((uint32_t)y * pw + x) * 3;
                uint32_t b = pbyte(o), g = pbyte(o + 1), r = pbyte(o + 2);
                out[(size_t)dy * w + dx] = r << 16 | g << 8 | b;
            }
        }
    }
    // the text: glyph bitmaps, 4 bits per pixel, 0 = full ink .. 4 = none
    int n = textGlyphs();
    for (int i = 0; i < n; i++) {
        uint32_t r = 0x17CE00 + (uint32_t)i * 16;
        int id = pbyte(r), gx = pword(r + 1), gy = pword(r + 3), gw = pword(r + 5), gh = pword(r + 7);
        uint32_t t = 0x17D600 + (uint32_t)id * 4;
        uint32_t off = (uint32_t)pword(t) | (uint32_t)pword(t + 2) << 16;
        if (gw <= 0 || gh <= 0 || gw > 512 || gh > 512) continue;
        int rb = (gw + 1) / 2;
        if ((size_t)off + (size_t)rb * gh > mem.size()) continue;
        for (int y = 0; y < gh; y++) {
            int dy = gy + y; if (dy < 0 || dy >= h) continue;
            for (int x = 0; x < gw; x++) {
                int dx = gx + x; if (dx < 0 || dx >= w) continue;
                uint8_t bb = pbyte(off + (uint32_t)y * rb + x / 2);
                int v = (x & 1) ? (bb & 15) : (bb >> 4);
                if (v >= 4) continue;                 // no ink
                uint32_t& d = out[(size_t)dy * w + dx];
                uint32_t k = (uint32_t)v;             // keep v/4 of what is there
                uint32_t rr = ((d >> 16) & 255) * k / 4, gg = ((d >> 8) & 255) * k / 4, bl = (d & 255) * k / 4;
                d = rr << 16 | gg << 8 | bl;
            }
        }
    }
}

} // namespace pc2
