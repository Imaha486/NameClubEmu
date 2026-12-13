// PrintClubEmu2 - Sega VDP1 (315-5689) sprite/polygon processor
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Written from the VDP1 user's manual command-table description and by
// comparing screenshots of the real BIOS/games. No code from other emulators.
#pragma once
#include <cstdint>
#include <vector>
#include <functional>

namespace pc2 {

class Vdp1 {
public:
    explicit Vdp1(std::vector<uint8_t>& vram) : vram_(vram) {}
    void reset();

    // registers (0x05D00000-)
    uint16_t regRead(uint32_t off);
    void regWrite(uint32_t off, uint16_t v);

    // CPU access to the frame buffer (always the buffer being drawn)
    uint16_t fbRead16(uint32_t off) const { off &= 0x3FFFE; return (uint16_t)(fb_[draw_][off] << 8 | fb_[draw_][off + 1]); }
    uint8_t  fbRead8(uint32_t off) const { return fb_[draw_][off & 0x3FFFF]; }
    void fbWrite16(uint32_t off, uint16_t v) { off &= 0x3FFFE; fb_[draw_][off] = (uint8_t)(v >> 8); fb_[draw_][off + 1] = (uint8_t)v; }
    void fbWrite8(uint32_t off, uint8_t v) { fb_[draw_][off & 0x3FFFF] = v; }

    // Called at the start of VBLANK: frame buffer change / erase / auto draw
    void frameChange();

    // Displayed frame buffer pixel (16-bit mode), x 0..511, y 0..255
    const uint8_t* displayBuffer() const { return fb_[draw_ ^ 1].data(); }
    uint16_t displayPixel(int x, int y) const {
        const uint8_t* p = &fb_[draw_ ^ 1][((uint32_t)(y & 255) * 512 + (uint32_t)(x & 511)) * 2];
        return (uint16_t)(p[0] << 8 | p[1]);
    }

    std::function<void()> onDrawEnd;        // raises the SCU "sprite draw end" interrupt

private:
    std::vector<uint8_t>& vram_;
    std::vector<uint8_t> fb_[2] = { std::vector<uint8_t>(0x40000, 0), std::vector<uint8_t>(0x40000, 0) };
    int draw_ = 0;
    uint16_t tvmr_ = 0, fbcr_ = 0, ptmr_ = 0, ewdr_ = 0, ewlr_ = 0, ewrr_ = 0;
    uint16_t edsr_ = 0, lopr_ = 0, copr_ = 0;
    bool manualChangePending_ = false, manualErasePending_ = false, eraseArmed_ = false;

    // drawing state
    int localX_ = 0, localY_ = 0;
    int sysClipX_ = 511, sysClipY_ = 255;
    int userX1_ = 0, userY1_ = 0, userX2_ = 511, userY2_ = 255;

    uint16_t vr16(uint32_t a) const { a &= 0x7FFFE; return (uint16_t)(vram_[a] << 8 | vram_[a + 1]); }
    uint8_t  vr8(uint32_t a) const { return vram_[a & 0x7FFFF]; }

    void erase();
    void executeList();

    struct Cmd {
        uint16_t ctrl, link, pmod, colr, srca, size;
        int xa, ya, xb, yb, xc, yc, xd, yd;
        uint16_t grda;
    };
    Cmd readCmd(uint32_t addr) const;

    // primitives
    void putPixel(int x, int y, uint16_t color, const Cmd& c, int gr, int gg, int gb);
    bool texel(const Cmd& c, int u, int v, uint16_t& out, bool& endCode) const;
    void drawNormal(const Cmd& c);
    void drawScaled(const Cmd& c);
    std::vector<int> uTab_;              // drawScaled: texel column of each plotted column
    void drawQuad(const Cmd& c, int ax, int ay, int bx, int by, int cx, int cy, int dx, int dy, bool textured);
    void drawLine(const Cmd& c, int x0, int y0, int x1, int y1, bool textured, int v, int texW,
                  const int g0[3], const int g1[3]);
    void gouraudTable(const Cmd& c, int g[4][3]) const;
};

} // namespace pc2
