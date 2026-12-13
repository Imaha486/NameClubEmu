// PrintClubEmu2 - Sega VDP1 (315-5689) sprite/polygon processor
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Command table (32 bytes each, VDP1 manual):
//   +00 CMDCTRL  bit15 END, 14-12 JP, 11-8 ZP, 5-4 Dir(V,H flip), 3-0 COMM
//   +02 CMDLINK  +04 CMDPMOD  +06 CMDCOLR  +08 CMDSRCA  +0A CMDSIZE
//   +0C..+1A     XA YA XB YB XC YC XD YD   +1C CMDGRDA
// COMM: 0 normal sprite, 1 scaled sprite, 2/3 distorted sprite, 4 polygon,
//       5/7 polyline, 6 line, 8/B user clip, 9 system clip, A local coordinates
// Drawing is done instantly when started (timing of the real chip is not modelled).
#include "vdp1.h"
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <cstdio>

namespace pc2 {

void Vdp1::reset()
{
    for (auto& f : fb_) std::fill(f.begin(), f.end(), 0);
    draw_ = 0;
    tvmr_ = fbcr_ = ptmr_ = ewdr_ = ewlr_ = ewrr_ = 0;
    edsr_ = 0; lopr_ = copr_ = 0;
    manualChangePending_ = manualErasePending_ = eraseArmed_ = false;
    localX_ = localY_ = 0;
    sysClipX_ = 511; sysClipY_ = 255;
}

uint16_t Vdp1::regRead(uint32_t off)
{
    switch (off & 0x1E) {
    case 0x10: return edsr_;
    case 0x12: return lopr_;
    case 0x14: return copr_;
    case 0x16: return (uint16_t)(0x1000 | ((ptmr_ & 2) << 7) | ((fbcr_ & 0x1E) << 3) | ((fbcr_ & 2) << 2) | (tvmr_ & 0xF));
    default: return 0;
    }
}

void Vdp1::regWrite(uint32_t off, uint16_t v)
{
    static int dbgw = getenv("PC2_VDP1LOG") ? 1 : 0;
    if (dbgw) fprintf(stderr, "VDP1 reg %02X=%04X\n", off & 0x1E, v);
    switch (off & 0x1E) {
    case 0x00: tvmr_ = v; break;
    case 0x02:
        fbcr_ = v;
        if (v & 2) { if (v & 1) manualChangePending_ = true; else manualErasePending_ = true; }
        break;
    case 0x04:
        ptmr_ = v & 3;
        if (ptmr_ == 1) executeList();
        break;
    case 0x06: ewdr_ = v; break;
    case 0x08: ewlr_ = v; break;
    case 0x0A: ewrr_ = v; break;
    case 0x0C: break;                      // ENDR: drawing is always already finished here
    }
}

void Vdp1::erase()
{
    int x1 = ((ewlr_ >> 9) & 0x3F) * 8, y1 = ewlr_ & 0x1FF;
    int x2 = ((ewrr_ >> 9) & 0x7F) * 8, y2 = ewrr_ & 0x1FF;
    if (x2 > 512) x2 = 512;
    if (y2 > 255) y2 = 255;
    std::vector<uint8_t>& f = fb_[draw_];
    for (int y = y1; y <= y2; y++)
        for (int x = x1; x < x2; x++) {
            uint32_t a = ((uint32_t)y * 512 + (uint32_t)x) * 2;
            f[a] = (uint8_t)(ewdr_ >> 8); f[a + 1] = (uint8_t)ewdr_;
        }
}

void Vdp1::frameChange()
{
    static int dbgf = getenv("PC2_VDP1LOG") ? 1 : 0;
    static int nfc = 0; nfc++;
    if (dbgf) fprintf(stderr, "VDP1 frameChange #%d fbcr=%04X ptmr=%d\n", nfc, fbcr_, ptmr_);
    bool manual = (fbcr_ & 2) != 0;
    bool swapped = false;
    // Manual erase (FCM=1, FCT=0) clears the DISPLAY buffer while it is being
    // shown during the next field, so the picture stays visible for that field
    // and the buffer is clean when the following change swaps it in for drawing.
    if (eraseArmed_) {
        int save = draw_; draw_ ^= 1; erase(); draw_ = save;
        eraseArmed_ = false;
    }
    if (!manual) {
        draw_ ^= 1; swapped = true;
        erase();
    } else {
        if (manualErasePending_) { eraseArmed_ = true; manualErasePending_ = false; }
        if (manualChangePending_) { draw_ ^= 1; swapped = true; manualChangePending_ = false; }
    }
    edsr_ = (uint16_t)((edsr_ & 2) ? 1 : 0);   // BEF <- CEF, CEF <- 0
    if (swapped && ptmr_ == 2) executeList();
}

Vdp1::Cmd Vdp1::readCmd(uint32_t a) const
{
    Cmd c;
    c.ctrl = vr16(a); c.link = vr16(a + 2); c.pmod = vr16(a + 4); c.colr = vr16(a + 6);
    c.srca = vr16(a + 8); c.size = vr16(a + 10);
    c.xa = (int16_t)vr16(a + 12); c.ya = (int16_t)vr16(a + 14);
    c.xb = (int16_t)vr16(a + 16); c.yb = (int16_t)vr16(a + 18);
    c.xc = (int16_t)vr16(a + 20); c.yc = (int16_t)vr16(a + 22);
    c.xd = (int16_t)vr16(a + 24); c.yd = (int16_t)vr16(a + 26);
    c.grda = vr16(a + 28);
    return c;
}

void Vdp1::executeList()
{
    static int dbg = getenv("PC2_VDP1LOG") ? 1 : 0;
    uint32_t addr = 0;
    uint32_t stack = 0; bool haveStack = false;
    for (int guard = 0; guard < 20000; guard++) {
        Cmd c = readCmd(addr);
        copr_ = (uint16_t)(addr >> 3);
        if (dbg) fprintf(stderr, "VDP1 cmd@%05X ctrl=%04X pmod=%04X colr=%04X srca=%04X size=%04X A=%d,%d B=%d,%d C=%d,%d D=%d,%d\n", addr, c.ctrl, c.pmod, c.colr, c.srca, c.size, c.xa, c.ya, c.xb, c.yb, c.xc, c.yc, c.xd, c.yd);
        if (c.ctrl & 0x8000) break;
        if (!(c.ctrl & 0x4000)) {
            switch (c.ctrl & 0xF) {
            case 0x0: drawNormal(c); break;
            case 0x1: drawScaled(c); break;
            case 0x2: case 0x3:
                drawQuad(c, c.xa + localX_, c.ya + localY_, c.xb + localX_, c.yb + localY_,
                         c.xc + localX_, c.yc + localY_, c.xd + localX_, c.yd + localY_, true);
                break;
            case 0x4:
                drawQuad(c, c.xa + localX_, c.ya + localY_, c.xb + localX_, c.yb + localY_,
                         c.xc + localX_, c.yc + localY_, c.xd + localX_, c.yd + localY_, false);
                break;
            case 0x5: case 0x7: {
                int g[4][3]; gouraudTable(c, g);
                int px[4] = { c.xa, c.xb, c.xc, c.xd }, py[4] = { c.ya, c.yb, c.yc, c.yd };
                for (int i = 0; i < 4; i++) {
                    int j = (i + 1) & 3;
                    drawLine(c, px[i] + localX_, py[i] + localY_, px[j] + localX_, py[j] + localY_, false, 0, 0, g[i], g[j]);
                }
                break; }
            case 0x6: {
                int g[4][3]; gouraudTable(c, g);
                drawLine(c, c.xa + localX_, c.ya + localY_, c.xb + localX_, c.yb + localY_, false, 0, 0, g[0], g[1]);
                break; }
            case 0x8: case 0xB:
                userX1_ = c.xa; userY1_ = c.ya; userX2_ = c.xc; userY2_ = c.yc;
                break;
            case 0x9:
                sysClipX_ = c.xc; sysClipY_ = c.yc;
                break;
            case 0xA:
                localX_ = c.xa; localY_ = c.ya;
                break;
            default: break;
            }
        }
        lopr_ = copr_;
        switch ((c.ctrl >> 12) & 3) {
        case 0: addr += 32; break;
        case 1: addr = (uint32_t)c.link * 8; break;
        case 2: stack = addr + 32; haveStack = true; addr = (uint32_t)c.link * 8; break;
        case 3: if (haveStack) { addr = stack; haveStack = false; } else addr += 32; break;
        }
        addr &= 0x7FFFF;
    }
    edsr_ |= 2;                               // CEF: current frame drawing ended
    if (onDrawEnd) onDrawEnd();
}

void Vdp1::gouraudTable(const Cmd& c, int g[4][3]) const
{
    bool gour = (c.pmod & 4) != 0;
    for (int i = 0; i < 4; i++) {
        uint16_t w = gour ? vr16((uint32_t)c.grda * 8 + i * 2) : 0x4210;   // 0x10 per channel = neutral
        g[i][0] = w & 31; g[i][1] = (w >> 5) & 31; g[i][2] = (w >> 10) & 31;
    }
}

// Fetch a texel. Returns false if transparent.
bool Vdp1::texel(const Cmd& c, int u, int v, uint16_t& out, bool& endCode) const
{
    int w = ((c.size >> 8) & 0x3F) * 8, h = c.size & 0xFF;
    endCode = false;
    if (w == 0 || h == 0) return false;
    if (c.ctrl & 0x10) u = w - 1 - u;      // horizontal flip
    if (c.ctrl & 0x20) v = h - 1 - v;      // vertical flip
    uint32_t base = (uint32_t)c.srca * 8;
    int mode = (c.pmod >> 3) & 7;
    bool spd = (c.pmod & 0x40) != 0, ecd = (c.pmod & 0x80) != 0;
    uint32_t idx = (uint32_t)(v * w + u);
    switch (mode) {
    case 0: case 1: {
        uint8_t b = vr8(base + idx / 2);
        uint32_t dot = (idx & 1) ? (b & 15) : (b >> 4);
        if (dot == 15 && !ecd) { endCode = true; return false; }
        if (dot == 0 && !spd) return false;
        out = mode == 0 ? (uint16_t)((c.colr & 0xFFF0) | dot) : vr16((uint32_t)c.colr * 8 + dot * 2);
        return true; }
    case 2: case 3: case 4: {
        uint8_t b = vr8(base + idx);
        if (b == 0xFF && !ecd) { endCode = true; return false; }
        if (b == 0 && !spd) return false;
        if (mode == 2) out = (uint16_t)((c.colr & 0xFFC0) | (b & 0x3F));
        else if (mode == 3) out = (uint16_t)((c.colr & 0xFF80) | (b & 0x7F));
        else out = (uint16_t)((c.colr & 0xFF00) | b);
        return true; }
    default: {
        uint16_t p = vr16(base + idx * 2);
        if (p == 0x7FFF && !ecd) { endCode = true; return false; }
        if (p == 0 && !spd) return false;
        out = p;
        return true; }
    }
}

void Vdp1::putPixel(int x, int y, uint16_t color, const Cmd& c, int gr, int gg, int gb)
{
    if (x < 0 || y < 0 || x > sysClipX_ || y > sysClipY_ || x > 511 || y > 255) return;
    if (c.pmod & 0x400) {                   // user clipping
        bool inside = x >= userX1_ && x <= userX2_ && y >= userY1_ && y <= userY2_;
        if ((c.pmod & 0x200) ? inside : !inside) return;
    }
    if ((c.pmod & 0x100) && ((x ^ y) & 1)) return;   // mesh
    uint8_t* p = &fb_[draw_][((uint32_t)y * 512 + (uint32_t)x) * 2];
    uint16_t dst = (uint16_t)(p[0] << 8 | p[1]);
    if (c.pmod & 0x8000) {                  // MSB on
        dst |= 0x8000;
        p[0] = (uint8_t)(dst >> 8); p[1] = (uint8_t)dst;
        return;
    }
    int cc = c.pmod & 7;
    uint16_t out = color;
    if (color & 0x8000) {                   // RGB data: colour calculations apply
        int r = color & 31, g = (color >> 5) & 31, b = (color >> 10) & 31;
        if (cc & 4) {                       // gouraud
            r += gr - 16; g += gg - 16; b += gb - 16;
            r = std::clamp(r, 0, 31); g = std::clamp(g, 0, 31); b = std::clamp(b, 0, 31);
        }
        switch (cc & 3) {
        case 1:                             // shadow: darken the destination
            if (dst & 0x8000) {
                int dr = dst & 31, dg = (dst >> 5) & 31, db = (dst >> 10) & 31;
                out = (uint16_t)(0x8000 | (db >> 1) << 10 | (dg >> 1) << 5 | (dr >> 1));
            } else out = dst;
            break;
        case 2: r >>= 1; g >>= 1; b >>= 1; out = (uint16_t)(0x8000 | b << 10 | g << 5 | r); break;   // half luminance
        case 3:                             // half transparent
            if (dst & 0x8000) {
                int dr = dst & 31, dg = (dst >> 5) & 31, db = (dst >> 10) & 31;
                out = (uint16_t)(0x8000 | ((b + db) >> 1) << 10 | ((g + dg) >> 1) << 5 | ((r + dr) >> 1));
            } else out = (uint16_t)(0x8000 | b << 10 | g << 5 | r);
            break;
        default: out = (uint16_t)(0x8000 | b << 10 | g << 5 | r); break;
        }
    }
    p[0] = (uint8_t)(out >> 8); p[1] = (uint8_t)out;
}

void Vdp1::drawNormal(const Cmd& c)
{
    int w = ((c.size >> 8) & 0x3F) * 8, h = c.size & 0xFF;
    int x0 = c.xa + localX_, y0 = c.ya + localY_;
    int g[4][3]; gouraudTable(c, g);
    for (int v = 0; v < h; v++) {
        bool ended = false;
        for (int u = 0; u < w; u++) {
            uint16_t col; bool ec;
            if (ended) break;
            if (!texel(c, u, v, col, ec)) { if (ec && !(c.ctrl & 0x10)) ended = true; continue; }
            // bilinear gouraud across the sprite (only used when enabled)
            int gc[3] = { 16, 16, 16 };
            if (c.pmod & 4) for (int k = 0; k < 3; k++) {
                int top = g[0][k] + (g[1][k] - g[0][k]) * u / (w > 1 ? w - 1 : 1);
                int bot = g[3][k] + (g[2][k] - g[3][k]) * u / (w > 1 ? w - 1 : 1);
                gc[k] = top + (bot - top) * v / (h > 1 ? h - 1 : 1);
            }
            putPixel(x0 + u, y0 + v, col, c, gc[0], gc[1], gc[2]);
        }
    }
}

void Vdp1::drawScaled(const Cmd& c)
{
    int x0, y0, x1, y1;
    int zp = (c.ctrl >> 8) & 0xF;
    if (zp == 0) {
        x0 = c.xa; y0 = c.ya; x1 = c.xc; y1 = c.yc;
    } else {
        int dw = c.xb, dh = c.yb;
        switch (zp & 3) { case 1: x0 = c.xa; break; case 2: x0 = c.xa - dw / 2; break; default: x0 = c.xa - dw; break; }
        switch ((zp >> 2) & 3) { case 1: y0 = c.ya; break; case 2: y0 = c.ya - dh / 2; break; default: y0 = c.ya - dh; break; }
        x1 = x0 + dw; y1 = y0 + dh;
    }
    x0 += localX_; x1 += localX_; y0 += localY_; y1 += localY_;
    int w = ((c.size >> 8) & 0x3F) * 8, h = c.size & 0xFF;
    if (w == 0 || h == 0) return;
    int sx = x0 <= x1 ? 1 : -1, sy = y0 <= y1 ? 1 : -1;
    int dw = std::abs(x1 - x0) + 1, dh = std::abs(y1 - y0) + 1;
    int g[4][3]; gouraudTable(c, g);
    // Only the part inside the frame buffer and the system clipping window can
    // be plotted, so the loops are limited to it (a zoomed sprite is often
    // mostly off screen).
    const int maxX = std::min(sysClipX_, 511), maxY = std::min(sysClipY_, 255);
    auto range = [](int p0, int s, int n, int maxP, int& lo, int& hi) {   // lo..hi: steps k with 0 <= p0 + k*s <= maxP
        if (s > 0) { lo = std::max(0, -p0); hi = std::min(n - 1, maxP - p0); }
        else       { lo = std::max(0, p0 - maxP); hi = std::min(n - 1, p0); }
    };
    int i0, i1, j0, j1;
    range(x0, sx, dw, maxX, i0, i1);
    range(y0, sy, dh, maxY, j0, j1);
    if (i0 > i1 || j0 > j1) return;
    const bool gour = (c.pmod & 4) != 0;
    uTab_.resize((size_t)(i1 - i0 + 1));
    for (int i = i0; i <= i1; i++) uTab_[(size_t)(i - i0)] = (int)((int64_t)i * w / dw);
    for (int j = j0; j <= j1; j++) {
        int v = (int)((int64_t)j * h / dh);
        for (int i = i0; i <= i1; i++) {
            int u = uTab_[(size_t)(i - i0)];
            uint16_t col; bool ec;
            if (!texel(c, u, v, col, ec)) continue;
            int gc[3] = { 16, 16, 16 };
            if (gour) for (int k = 0; k < 3; k++) {
                int top = g[0][k] + (g[1][k] - g[0][k]) * i / (dw > 1 ? dw - 1 : 1);
                int bot = g[3][k] + (g[2][k] - g[3][k]) * i / (dw > 1 ? dw - 1 : 1);
                gc[k] = top + (bot - top) * j / (dh > 1 ? dh - 1 : 1);
            }
            putPixel(x0 + i * sx, y0 + j * sy, col, c, gc[0], gc[1], gc[2]);
        }
    }
}

// Draws a line from (x0,y0) to (x1,y1). When textured, texel row `v` is
// stretched over the line. Extra pixels are plotted on diagonal steps so that
// adjacent lines of a quad leave no holes (as the real chip does).
void Vdp1::drawLine(const Cmd& c, int x0, int y0, int x1, int y1, bool textured, int v, int texW,
                    const int g0[3], const int g1[3])
{
    int dx = x1 - x0, dy = y1 - y0;
    int steps = std::max(std::abs(dx), std::abs(dy));
    if (steps > 2048) return;
    int px = x0, py = y0;
    for (int k = 0; k <= steps; k++) {
        int x = steps ? x0 + (dx * k + (dx >= 0 ? steps / 2 : -steps / 2)) / steps : x0;
        int y = steps ? y0 + (dy * k + (dy >= 0 ? steps / 2 : -steps / 2)) / steps : y0;
        uint16_t col = c.colr;
        bool ok = true;
        if (textured) {
            int u = texW > 0 ? k * texW / (steps + 1) : 0;
            bool ec;
            ok = texel(c, u, v, col, ec);
        }
        if (ok) {
            int gc[3];
            for (int i = 0; i < 3; i++) gc[i] = steps ? g0[i] + (g1[i] - g0[i]) * k / steps : g0[i];
            if (k > 0 && x != px && y != py) putPixel(x, py, col, c, gc[0], gc[1], gc[2]);
            putPixel(x, y, col, c, gc[0], gc[1], gc[2]);
        }
        px = x; py = y;
    }
}

void Vdp1::drawQuad(const Cmd& c, int ax, int ay, int bx, int by, int cx, int cy, int dx, int dy, bool textured)
{
    int lenL = std::max(std::abs(dx - ax), std::abs(dy - ay));
    int lenR = std::max(std::abs(cx - bx), std::abs(cy - by));
    int n = std::max(lenL, lenR);
    if (n > 2048) return;
    int texW = ((c.size >> 8) & 0x3F) * 8, texH = c.size & 0xFF;
    int g[4][3]; gouraudTable(c, g);
    for (int i = 0; i <= n; i++) {
        int lx = ax, ly = ay, rx = bx, ry = by;
        if (n) {
            lx = ax + (int)((int64_t)(dx - ax) * i / n); ly = ay + (int)((int64_t)(dy - ay) * i / n);
            rx = bx + (int)((int64_t)(cx - bx) * i / n); ry = by + (int)((int64_t)(cy - by) * i / n);
        }
        int v = textured && texH ? i * texH / (n + 1) : 0;
        int gl[3], gr[3];
        for (int k = 0; k < 3; k++) {
            gl[k] = n ? g[0][k] + (g[3][k] - g[0][k]) * i / n : g[0][k];
            gr[k] = n ? g[1][k] + (g[2][k] - g[1][k]) * i / n : g[1][k];
        }
        drawLine(c, lx, ly, rx, ry, textured, v, texW, gl, gr);
    }
}

} // namespace pc2
