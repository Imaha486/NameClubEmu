// PrintClubEmu2 - Sega VDP2 (315-5690) renderer
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Implemented so far: NBG0-NBG3 in cell (character) and bitmap modes,
// all color modes, 1-word / 2-word pattern names, 1x1 / 2x2 cell characters,
// plane sizes, scrolling, NBG0/1 zoom, priorities, back screen, color offset,
// sprites, RBG0 with rotation parameter A (bitmap and cell modes, screen
// over process).
// Not yet: RBG1, rotation parameter B / coefficient tables, line/vertical-cell
// scroll, windows, color calculation, shadow, mosaic.
#include "vdp2.h"
#include <cmath>
#include "vdp1.h"
#include <cstring>

namespace pc2 {

static inline uint32_t rgb555(uint16_t c)
{
    uint32_t r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
    return r << 16 | g << 8 | b;
}

uint32_t Vdp2::cramColor(uint32_t index) const
{
    int mode = (reg(0x00E) >> 12) & 3;           // RAMCTL CRMD
    if (mode == 2 || mode == 3) {                // RGB888, 1024 colors
        uint32_t a = (index & 0x3FF) * 4;
        uint32_t r = cram_[a + 3], g = cram_[a + 2], b = cram_[a + 1];
        return r << 16 | g << 8 | b;
    }
    uint32_t a = (mode == 1 ? (index & 0x7FF) : (index & 0x3FF)) * 2;
    return rgb555((uint16_t)(cram_[a] << 8 | cram_[a + 1]));
}

uint32_t Vdp2::applyOffset(uint32_t rgb, int layerBit) const
{
    uint16_t en = reg(0x110), sel = reg(0x112);
    if (!(en & (1 << layerBit))) return rgb;
    int base = (sel & (1 << layerBit)) ? 0x11A : 0x114;
    auto off = [&](int o) { int v = reg(base + o) & 0x1FF; return (v & 0x100) ? v - 0x200 : v; };
    int r = (int)((rgb >> 16) & 255) + off(0);
    int g = (int)((rgb >> 8) & 255) + off(2);
    int b = (int)(rgb & 255) + off(4);
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    g = g < 0 ? 0 : g > 255 ? 255 : g;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
    return (uint32_t)(r << 16 | g << 8 | b);
}

static const int kCellBytes[5] = { 32, 64, 128, 128, 256 };   // per 8x8 cell by color mode

// Fetch one dot of an 8x8 cell. Returns false if transparent.
bool Vdp2::cellDot(int n, int colorMode, uint32_t cell, int x, int y, bool, bool,
                   uint32_t palette, uint32_t& rgb)
{
    bool tpOff = (reg(0x020) >> (8 + n)) & 1;    // transparent dot displayed (RBG0 = bit 12)
    uint32_t caos = n < 4 ? (reg(0x0E4) >> (n * 4)) & 7 : reg(0x0E6) & 7;
    switch (colorMode) {
    case 0: {
        uint8_t b = vr8(cell + y * 4 + (x >> 1));
        uint32_t dot = (x & 1) ? (b & 15) : (b >> 4);
        if (dot == 0 && !tpOff) return false;
        rgb = cramColor(((palette & 0x7F) << 4 | dot) + (caos << 8));
        return true; }
    case 1: {
        uint32_t dot = vr8(cell + y * 8 + x);
        if (dot == 0 && !tpOff) return false;
        rgb = cramColor(((palette & 0x70) << 4 | dot) + (caos << 8));
        return true; }
    case 2: {
        uint32_t dot = vr16(cell + (y * 8 + x) * 2) & 0x7FF;
        if (dot == 0 && !tpOff) return false;
        rgb = cramColor(dot + (caos << 8));
        return true; }
    case 3: {
        uint16_t c = vr16(cell + (y * 8 + x) * 2);
        if (!(c & 0x8000) && !tpOff) return false;
        rgb = rgb555(c);
        return true; }
    default: {
        uint32_t a = cell + (y * 8 + x) * 4;
        uint32_t c = (uint32_t)vr16(a) << 16 | vr16(a + 2);
        if (!(c & 0x80000000u) && !tpOff) return false;
        rgb = (c & 0xFF) << 16 | (c & 0xFF00) | ((c >> 16) & 0xFF);
        return true; }
    }
}

void Vdp2::renderNbg(int n, int y, std::vector<Px>& out)
{
    for (int x = 0; x < width; x++) out[x].pri = 0;
    uint16_t bgon = reg(0x020);
    if (!(bgon & (1 << n))) return;
    int pri = n < 2 ? (reg(0x0F8) >> (n == 0 ? 0 : 8)) & 7 : (reg(0x0FA) >> (n == 2 ? 0 : 8)) & 7;
    if (pri == 0) return;

    uint16_t chctla = reg(0x028), chctlb = reg(0x02A);
    int colorMode, chsz, bmen = 0, bmsz = 0;
    switch (n) {
    case 0: colorMode = (chctla >> 4) & 7; bmen = (chctla >> 1) & 1; bmsz = (chctla >> 2) & 3; chsz = chctla & 1; break;
    case 1: colorMode = (chctla >> 12) & 3; bmen = (chctla >> 9) & 1; bmsz = (chctla >> 10) & 3; chsz = (chctla >> 8) & 1; break;
    case 2: colorMode = (chctlb >> 1) & 1; chsz = chctlb & 1; break;
    default: colorMode = (chctlb >> 5) & 1; chsz = (chctlb >> 4) & 1; break;
    }
    if (colorMode > 4) colorMode = 4;

    // scroll and zoom (16.8 fixed point)
    int64_t sx, sy, zx = 256, zy = 256;
    if (n < 2) {
        int b = n == 0 ? 0x070 : 0x080;
        sx = ((int64_t)(reg(b + 0) & 0x7FF) << 8) | (reg(b + 2) >> 8);
        sy = ((int64_t)(reg(b + 4) & 0x7FF) << 8) | (reg(b + 6) >> 8);
        int64_t zxr = ((int64_t)(reg(b + 8) & 7) << 8) | (reg(b + 10) >> 8);
        int64_t zyr = ((int64_t)(reg(b + 12) & 7) << 8) | (reg(b + 14) >> 8);
        if (zxr) zx = zxr;
        if (zyr) zy = zyr;
    } else {
        int b = n == 2 ? 0x090 : 0x094;
        sx = (int64_t)(reg(b) & 0x7FF) << 8;
        sy = (int64_t)(reg(b + 2) & 0x7FF) << 8;
    }
    int py = (int)((sy + zy * y) >> 8);

    uint32_t mpofn = (reg(0x03C) >> (n * 4)) & 7;
    const uint8_t layerBit = (uint8_t)n;

    if (bmen) {
        int bw = (bmsz & 2) ? 1024 : 512, bh = (bmsz & 1) ? 512 : 256;
        uint32_t base = mpofn * 0x20000;
        uint16_t bmpna = reg(0x02C);
        uint32_t pal = ((n == 0 ? bmpna : bmpna >> 8) & 7) << 4;
        int yy = py & (bh - 1);
        for (int x = 0; x < width; x++) {
            int xx = (int)((sx + zx * x) >> 8) & (bw - 1);
            uint32_t rgb; bool ok = false;
            uint32_t idx = (uint32_t)(yy * bw + xx);
            uint32_t caos = (reg(0x0E4) >> (n * 4)) & 7;
            bool tpOff = (bgon >> (8 + n)) & 1;
            switch (colorMode) {
            case 0: { uint8_t b = vr8(base + idx / 2); uint32_t d = (idx & 1) ? (b & 15) : (b >> 4);
                      if (d || tpOff) { rgb = cramColor((pal << 4 | d) + (caos << 8)); ok = true; } break; }
            case 1: { uint32_t d = vr8(base + idx);
                      if (d || tpOff) { rgb = cramColor((pal << 4 | d) + (caos << 8)); ok = true; } break; }
            case 2: { uint32_t d = vr16(base + idx * 2) & 0x7FF;
                      if (d || tpOff) { rgb = cramColor(d + (caos << 8)); ok = true; } break; }
            case 3: { uint16_t c = vr16(base + idx * 2);
                      if ((c & 0x8000) || tpOff) { rgb = rgb555(c); ok = true; } break; }
            default: { uint32_t c = (uint32_t)vr16(base + idx * 4) << 16 | vr16(base + idx * 4 + 2);
                      if ((c & 0x80000000u) || tpOff) { rgb = (c & 0xFF) << 16 | (c & 0xFF00) | ((c >> 16) & 0xFF); ok = true; } break; }
            }
            if (ok) out[x] = Px{ applyOffset(rgb, n), (uint8_t)pri, layerBit };
        }
        return;
    }

    // ---- cell mode ----
    uint16_t pncn = reg(0x030 + n * 2);
    bool oneWord = (pncn & 0x8000) != 0;
    int plsz = (reg(0x03A) >> (n * 2)) & 3;
    int pagesX = (plsz & 1) ? 2 : 1, pagesY = (plsz & 2) ? 2 : 1;
    int planeW = 512 * pagesX, planeH = 512 * pagesY;
    uint32_t entryBytes = oneWord ? 2 : 4;
    uint32_t pageBytes = (chsz ? 32 * 32 : 64 * 64) * entryBytes;
    uint16_t mab = reg(0x040 + n * 4), mcd = reg(0x042 + n * 4);
    uint32_t planeMap[4] = { (uint32_t)mab & 0x3F, (uint32_t)(mab >> 8) & 0x3F, (uint32_t)mcd & 0x3F, (uint32_t)(mcd >> 8) & 0x3F };
    uint32_t planeAddr[4];
    for (int i = 0; i < 4; i++) {
        uint32_t v = mpofn << 6 | planeMap[i];
        if (pagesX * pagesY == 2) v &= ~1u; else if (pagesX * pagesY == 4) v &= ~3u;
        planeAddr[i] = v * pageBytes;
    }
    int cellBytes = kCellBytes[colorMode];
    int splt = (pncn >> 5) & 7, spcn = pncn & 0x1F;
    bool cnsm = (pncn & 0x4000) != 0;

    int my = py & (planeH * 2 - 1);
    int planeRow = my >= planeH ? 2 : 0;
    int pyIn = my % planeH;
    int pageY = pyIn / 512, py512 = pyIn % 512;

    for (int x = 0; x < width; x++) {
        int mx = (int)((sx + zx * x) >> 8) & (planeW * 2 - 1);
        int plane = planeRow + (mx >= planeW ? 1 : 0);
        int pxIn = mx % planeW;
        int pageX = pxIn / 512, px512 = pxIn % 512;
        uint32_t pageAddr = planeAddr[plane] + (uint32_t)(pageY * pagesX + pageX) * pageBytes;
        uint32_t idx = chsz ? (uint32_t)((py512 / 16) * 32 + px512 / 16) : (uint32_t)((py512 / 8) * 64 + px512 / 8);
        uint32_t ea = pageAddr + idx * entryBytes;

        uint32_t charNum, palette; bool hf, vf;
        if (!oneWord) {
            uint16_t w0 = vr16(ea), w1 = vr16(ea + 2);
            vf = (w0 & 0x8000) != 0; hf = (w0 & 0x4000) != 0;
            palette = w0 & 0x7F;
            charNum = w1 & 0x7FFF;
        } else {
            uint16_t w = vr16(ea);
            palette = colorMode == 0 ? (uint32_t)(((w >> 12) & 0xF) | (splt << 4)) : (uint32_t)((w >> 8) & 0x70);
            if (!cnsm) {
                vf = (w & 0x800) != 0; hf = (w & 0x400) != 0;
                charNum = chsz ? ((uint32_t)(spcn >> 2) << 12 | (uint32_t)(w & 0x3FF) << 2 | (spcn & 3))
                               : ((uint32_t)spcn << 10 | (w & 0x3FF));
            } else {
                vf = hf = false;
                charNum = chsz ? ((uint32_t)(spcn >> 4) << 14 | (uint32_t)(w & 0xFFF) << 2 | (spcn & 3))
                               : ((uint32_t)(spcn >> 2) << 12 | (w & 0xFFF));
            }
        }
        uint32_t charAddr = (charNum & 0x7FFF) * 0x20;
        int cx, cy;
        uint32_t cell;
        if (chsz) {
            cx = px512 & 15; cy = py512 & 15;
            if (hf) cx = 15 - cx;
            if (vf) cy = 15 - cy;
            int sub = (cy >> 3) * 2 + (cx >> 3);
            cell = charAddr + (uint32_t)(sub * cellBytes);
            cx &= 7; cy &= 7;
        } else {
            cx = px512 & 7; cy = py512 & 7;
            if (hf) cx = 7 - cx;
            if (vf) cy = 7 - cy;
            cell = charAddr;
        }
        uint32_t rgb;
        if (cellDot(n, colorMode, cell, cx, cy, hf, vf, palette, rgb))
            out[x] = Px{ applyOffset(rgb, n), (uint8_t)pri, layerBit };
    }
}

// ---------------------------------------------------------------------------
// RBG0 (rotation scroll screen), rotation parameter A.
// The parameter table in VRAM gives, per frame, a start point (Xst,Yst,Zst),
// its per-line and per-dot increments, a 3x2 rotation matrix (A..F), the
// viewpoint (Px,Py,Pz), the rotation centre (Cx,Cy,Cz), a shift (Mx,My) and
// scale factors (kx,ky). A screen dot (x,y) maps to the plane coordinate
//   X = kx * (A*(Xs-Px) + B*(Ys-Py) + C*(Zs-Pz) + x*(A*dX + B*dY)) + Xp
//   Y = ky * (D*(Xs-Px) + E*(Ys-Py) + F*(Zs-Pz) + x*(D*dX + E*dY)) + Yp
// with Xs = Xst + y*dXst, Ys = Yst + y*dYst, Zs = Zst and
//   Xp = A*(Px-Cx) + B*(Py-Cy) + C*(Pz-Cz) + Cx + Mx  (Yp likewise with D,E,F,My).
// ---------------------------------------------------------------------------
static double fixField(uint32_t v, int topBit)       // signed value in bits topBit..6, 1.0 = bit 16
{
    uint32_t m = (topBit >= 31) ? 0xFFFFFFC0u : (((1u << (topBit + 1)) - 1) & ~0x3Fu);
    int32_t x = (int32_t)(v & m);
    if (topBit < 31 && (v & (1u << topBit))) x -= (int32_t)(1u << (topBit + 1));
    return x / 65536.0;
}

static double sext14(uint16_t v) { int x = v & 0x3FFF; return (x & 0x2000) ? x - 0x4000 : x; }

void Vdp2::renderRbg0(int y, std::vector<Px>& out)
{
    for (int x = 0; x < width; x++) out[x].pri = 0;
    uint16_t bgon = reg(0x020);
    if (!(bgon & 0x10)) return;
    int pri = reg(0x0FC) & 7;
    if (pri == 0) return;

    // rotation parameter table A
    uint32_t tbl = (((uint32_t)(reg(0x0BC) & 7) << 16 | reg(0x0BE)) * 2) & 0x7FFFE;
    auto rd32 = [&](int o) { return (uint32_t)vr16(tbl + o) << 16 | vr16(tbl + o + 2); };
    double Xst = fixField(rd32(0x00), 28), Yst = fixField(rd32(0x04), 28), Zst = fixField(rd32(0x08), 28);
    double dXst = fixField(rd32(0x0C), 18), dYst = fixField(rd32(0x10), 18);
    double dX = fixField(rd32(0x14), 18), dY = fixField(rd32(0x18), 18);
    double A = fixField(rd32(0x1C), 19), B = fixField(rd32(0x20), 19), C = fixField(rd32(0x24), 19);
    double D = fixField(rd32(0x28), 19), E = fixField(rd32(0x2C), 19), F = fixField(rd32(0x30), 19);
    double vPx = sext14(vr16(tbl + 0x34)), vPy = sext14(vr16(tbl + 0x36)), vPz = sext14(vr16(tbl + 0x38));
    double vCx = sext14(vr16(tbl + 0x3C)), vCy = sext14(vr16(tbl + 0x3E)), vCz = sext14(vr16(tbl + 0x40));
    double Mx = fixField(rd32(0x44), 29), My = fixField(rd32(0x48), 29);
    auto k816 = [](uint32_t v) { int32_t x = (int32_t)(v & 0xFFFFFF); if (x & 0x800000) x -= 0x1000000; return x / 65536.0; };
    double kx = k816(rd32(0x4C)), ky = k816(rd32(0x50));        // 8.16 format
    if (kx == 0) kx = 1;
    if (ky == 0) ky = 1;

    double Xs = Xst + y * dXst, Ys = Yst + y * dYst, Zs = Zst;
    double xsp = A * (Xs - vPx) + B * (Ys - vPy) + C * (Zs - vPz);
    double ysp = D * (Xs - vPx) + E * (Ys - vPy) + F * (Zs - vPz);
    double xp = A * (vPx - vCx) + B * (vPy - vCy) + C * (vPz - vCz) + vCx + Mx;
    double yp = D * (vPx - vCx) + E * (vPy - vCy) + F * (vPz - vCz) + vCy + My;
    double ddx = A * dX + B * dY, ddy = D * dX + E * dY;

    uint16_t chctlb = reg(0x02A);
    int colorMode = (chctlb >> 12) & 7;
    if (colorMode > 4) colorMode = 4;
    bool bmen = (chctlb >> 9) & 1, chsz = (chctlb >> 8) & 1;
    uint16_t plsz = reg(0x03A);
    int over = (plsz >> 10) & 3;
    uint32_t mpof = reg(0x03E) & 7;
    const uint8_t layerBit = 4;

    if (bmen) {
        int bw = 512, bh = (chctlb & 0x400) ? 512 : 256;
        uint32_t base = mpof * 0x20000;
        uint32_t pal = (reg(0x02E) & 7) << 4;
        uint32_t caos = reg(0x0E6) & 7;
        bool tpOff = (bgon >> 12) & 1;
        for (int x = 0; x < width; x++) {
            int X = (int)std::floor(kx * (xsp + ddx * x) + xp);
            int Y = (int)std::floor(ky * (ysp + ddy * x) + yp);
            if (over >= 2 && (X < 0 || Y < 0 || X >= bw || Y >= bh)) continue;
            X &= bw - 1; Y &= bh - 1;
            uint32_t idx = (uint32_t)(Y * bw + X);
            uint32_t rgb = 0; bool ok = false;
            switch (colorMode) {
            case 0: { uint8_t b = vr8(base + idx / 2); uint32_t d = (idx & 1) ? (b & 15) : (b >> 4);
                      if (d || tpOff) { rgb = cramColor((pal << 4 | d) + (caos << 8)); ok = true; } break; }
            case 1: { uint32_t d = vr8(base + idx);
                      if (d || tpOff) { rgb = cramColor((pal << 4 | d) + (caos << 8)); ok = true; } break; }
            case 2: { uint32_t d = vr16(base + idx * 2) & 0x7FF;
                      if (d || tpOff) { rgb = cramColor(d + (caos << 8)); ok = true; } break; }
            case 3: { uint16_t c = vr16(base + idx * 2);
                      if ((c & 0x8000) || tpOff) { rgb = rgb555(c); ok = true; } break; }
            default: { uint32_t c = (uint32_t)vr16(base + idx * 4) << 16 | vr16(base + idx * 4 + 2);
                      if ((c & 0x80000000u) || tpOff) { rgb = (c & 0xFF) << 16 | (c & 0xFF00) | ((c >> 16) & 0xFF); ok = true; } break; }
            }
            if (ok) out[x] = Px{ applyOffset(rgb, layerBit), (uint8_t)pri, layerBit };
        }
        return;
    }

    // cell mode: a 4x4 arrangement of planes A..P
    uint16_t pncr = reg(0x038);
    bool oneWord = (pncr & 0x8000) != 0;
    int psz = (plsz >> 8) & 3;
    int pagesX = (psz & 1) ? 2 : 1, pagesY = (psz & 2) ? 2 : 1;
    int planeW = 512 * pagesX, planeH = 512 * pagesY;
    uint32_t entryBytes = oneWord ? 2 : 4;
    uint32_t pageBytes = (chsz ? 32 * 32 : 64 * 64) * entryBytes;
    uint32_t planeAddr[16];
    for (int i = 0; i < 16; i++) {
        uint16_t w = reg(0x050 + (i / 2) * 2);
        uint32_t v = mpof << 6 | ((i & 1) ? (w >> 8) & 0x3F : w & 0x3F);
        if (pagesX * pagesY == 2) v &= ~1u; else if (pagesX * pagesY == 4) v &= ~3u;
        planeAddr[i] = v * pageBytes;
    }
    int cellBytes = kCellBytes[colorMode];
    int splt = (pncr >> 5) & 7, spcn = pncr & 0x1F;
    bool cnsm = (pncr & 0x4000) != 0;
    int areaW = planeW * 4, areaH = planeH * 4;
    uint16_t ovpnr = reg(0x0B8);

    for (int x = 0; x < width; x++) {
        int X = (int)std::floor(kx * (xsp + ddx * x) + xp);
        int Y = (int)std::floor(ky * (ysp + ddy * x) + yp);
        bool outside = X < 0 || Y < 0 || X >= areaW || Y >= areaH;
        if ((over == 2 && outside) || (over == 3 && (X < 0 || Y < 0 || X >= 512 || Y >= 512))) continue;
        X &= areaW - 1; Y &= areaH - 1;
        int plane = (Y / planeH) * 4 + X / planeW;
        int pxIn = X % planeW, pyIn = Y % planeH;
        int pageX = pxIn / 512, pageY = pyIn / 512, px512 = pxIn % 512, py512 = pyIn % 512;
        uint32_t pageAddr = planeAddr[plane] + (uint32_t)(pageY * pagesX + pageX) * pageBytes;
        uint32_t idx = chsz ? (uint32_t)((py512 / 16) * 32 + px512 / 16) : (uint32_t)((py512 / 8) * 64 + px512 / 8);

        uint32_t charNum, palette; bool hf, vf;
        auto decodeOneWord = [&](uint16_t w) {
            palette = colorMode == 0 ? (uint32_t)(((w >> 12) & 0xF) | (splt << 4)) : (uint32_t)((w >> 8) & 0x70);
            if (!cnsm) {
                vf = (w & 0x800) != 0; hf = (w & 0x400) != 0;
                charNum = chsz ? ((uint32_t)(spcn >> 2) << 12 | (uint32_t)(w & 0x3FF) << 2 | (spcn & 3))
                               : ((uint32_t)spcn << 10 | (w & 0x3FF));
            } else {
                vf = hf = false;
                charNum = chsz ? ((uint32_t)(spcn >> 4) << 14 | (uint32_t)(w & 0xFFF) << 2 | (spcn & 3))
                               : ((uint32_t)(spcn >> 2) << 12 | (w & 0xFFF));
            }
        };
        if (over == 1 && outside) {
            decodeOneWord(ovpnr);              // the "screen over" pattern name (one-word form)
        } else if (!oneWord) {
            uint32_t ea = pageAddr + idx * entryBytes;
            uint16_t w0 = vr16(ea), w1 = vr16(ea + 2);
            vf = (w0 & 0x8000) != 0; hf = (w0 & 0x4000) != 0;
            palette = w0 & 0x7F;
            charNum = w1 & 0x7FFF;
        } else {
            decodeOneWord(vr16(pageAddr + idx * entryBytes));
        }
        uint32_t charAddr = (charNum & 0x7FFF) * 0x20;
        int cx, cy;
        uint32_t cell;
        if (chsz) {
            cx = px512 & 15; cy = py512 & 15;
            if (hf) cx = 15 - cx;
            if (vf) cy = 15 - cy;
            cell = charAddr + (uint32_t)(((cy >> 3) * 2 + (cx >> 3)) * cellBytes);
            cx &= 7; cy &= 7;
        } else {
            cx = px512 & 7; cy = py512 & 7;
            if (hf) cx = 7 - cx;
            if (vf) cy = 7 - cy;
            cell = charAddr;
        }
        uint32_t rgb;
        if (cellDot(4, colorMode, cell, cx, cy, hf, vf, palette, rgb))
            out[x] = Px{ applyOffset(rgb, layerBit), (uint8_t)pri, layerBit };
    }
}

// Sprite (VDP1 frame buffer) pixel decode according to SPCTL sprite type.
// 16-bit types 0-7: (priority bits, colour-calc bits, colour code bits)
bool Vdp2::spriteDot(int x, int y, uint32_t& rgb, int& pri) const
{
    uint16_t d;
    if (spriteFb) { const uint8_t* p = &spriteFb[((uint32_t)(y & 255) * 512 + (uint32_t)(x & 511)) * 2]; d = (uint16_t)(p[0] << 8 | p[1]); }
    else if (vdp1) d = vdp1->displayPixel(x, y);
    else return false;
    uint16_t spctl = reg(0x0E0);
    int type = spctl & 0xF;
    bool rgbAllowed = (spctl & 0x20) != 0;    // SPCLMD (bit5): palette + RGB mixed; bit4 is SPWINEN
    if (d == 0) return false;
    if (rgbAllowed && (d & 0x8000)) {
        rgb = rgb555(d);
        pri = reg(0x0F0) & 7;                   // RGB sprites use priority register 0
        return pri != 0;
    }
    int pr = 0; uint32_t dc = 0;
    switch (type) {
    case 0: pr = (d >> 14) & 3; dc = d & 0x7FF; break;
    case 1: pr = (d >> 13) & 7; dc = d & 0x7FF; break;
    case 2: pr = (d >> 14) & 1; dc = d & 0x7FF; break;
    case 3: pr = (d >> 13) & 3; dc = d & 0x7FF; break;
    case 4: pr = (d >> 13) & 3; dc = d & 0x3FF; break;
    case 5: pr = (d >> 12) & 7; dc = d & 0x7FF; break;
    case 6: pr = (d >> 12) & 7; dc = d & 0x3FF; break;
    case 7: pr = (d >> 12) & 7; dc = d & 0x1FF; break;
    default: { uint8_t b = (uint8_t)d;          // 8-bit types (frame buffer in 8bpp mode)
        switch (type) {
        case 8: pr = (b >> 7) & 1; dc = b & 0x7F; break;
        case 9: pr = (b >> 7) & 1; dc = b & 0x3F; break;
        case 10: pr = (b >> 6) & 3; dc = b & 0x3F; break;
        case 11: pr = 0; dc = b & 0x3F; break;
        case 12: pr = (b >> 7) & 1; dc = b; break;
        case 13: pr = (b >> 7) & 1; dc = b; break;
        case 14: pr = (b >> 6) & 3; dc = b; break;
        default: pr = 0; dc = b; break;
        }
        break; }
    }
    if (dc == 0) return false;
    int regOff = 0x0F0 + (pr >> 1) * 2;
    pri = (pr & 1) ? (reg(regOff) >> 8) & 7 : reg(regOff) & 7;
    if (pri == 0) return false;
    uint32_t caos = (reg(0x0E6) >> 4) & 7;
    rgb = cramColor(dc + (caos << 8));
    return true;
}

void Vdp2::renderFrame()
{
    uint16_t tvmd = reg(0x000);
    static const int kW[8] = { 320, 352, 640, 704, 320, 352, 640, 704 };
    width = kW[tvmd & 7];
    int vreso = (tvmd >> 4) & 3;
    height = vreso == 1 ? 240 : vreso == 2 ? 256 : 224;
    if (!(tvmd & 0x8000)) {                       // DISP off
        std::fill(frame.begin(), frame.begin() + width * height, 0);
        return;
    }
    for (auto& l : line_) if ((int)l.size() < width) l.resize(width);

    uint16_t bktau = reg(0x0AC), bktal = reg(0x0AE);
    uint32_t backAddr = ((uint32_t)(bktau & 7) << 16 | bktal) * 2;
    bool backPerLine = (bktau & 0x8000) != 0;
    bool useExt = (reg(0x002) & 1) && extVideo && extW > 0 && extH > 0;

    for (int y = 0; y < height; y++) {
        for (int n = 0; n < 4; n++) renderNbg(n, y, line_[n]);
        renderRbg0(y, line_[4]);
        uint32_t back = applyOffset(rgb555(vr16(backAddr + (backPerLine ? y * 2 : 0))), 5);
        uint32_t* dst = &frame[(size_t)y * width];
        const uint32_t* ext = useExt ? &extVideo[(size_t)(y * extH / height) * extW] : nullptr;
        for (int x = 0; x < width; x++) {
            int best = 0; uint32_t c = ext ? ext[x * extW / width] : back;
            uint32_t srgb; int spri;
            if (spriteDot(x, y, srgb, spri)) { best = spri; c = applyOffset(srgb, 6); }   // sprite wins ties
            for (int n = 0; n < 5; n++) {           // equal priority: NBG0..3, then RBG0
                const Px& p = line_[n][x];
                if (p.pri > best) { best = p.pri; c = p.rgb; }
            }
            dst[x] = c;
        }
    }
}

} // namespace pc2
