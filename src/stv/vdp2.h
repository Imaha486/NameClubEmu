// PrintClubEmu2 - Sega VDP2 (315-5690) renderer
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Written from the VDP2 user's manual register descriptions and by comparing
// screenshots of the real BIOS. No code from other emulators is used.
#pragma once
#include <cstdint>
#include <vector>

namespace pc2 {

class Vdp1;

class Vdp2 {
public:
    Vdp2(const std::vector<uint8_t>& vram, const std::vector<uint8_t>& cram, const uint8_t* regs)
        : vram_(vram), cram_(cram), regs_(regs) {}

    // Render a whole frame from the current register/VRAM state.
    // Sprite layer (VDP1) is not composited yet.
    void renderFrame();
    const Vdp1* vdp1 = nullptr;          // sprite layer source (displayed frame buffer)
    const uint8_t* spriteFb = nullptr;   // or a copy of it (512x256 16-bit big endian)
    // external video input (EXTEN bit0 EXBGEN): shown where no layer is drawn
    const uint32_t* extVideo = nullptr; int extW = 0, extH = 0;

    int width = 320, height = 224;
    std::vector<uint32_t> frame = std::vector<uint32_t>(704 * 512, 0);   // 0x00RRGGBB, stride = width

private:
    const std::vector<uint8_t>& vram_;
    const std::vector<uint8_t>& cram_;
    const uint8_t* regs_;

    uint16_t reg(int off) const { return (uint16_t)(regs_[off] << 8 | regs_[off + 1]); }
    uint16_t vr16(uint32_t a) const { a &= 0x7FFFE; return (uint16_t)(vram_[a] << 8 | vram_[a + 1]); }
    uint8_t  vr8(uint32_t a) const { return vram_[a & 0x7FFFF]; }

    // A rendered layer pixel: color (RGB888) and priority (0 = transparent)
    struct Px { uint32_t rgb; uint8_t pri; uint8_t layer; };
    std::vector<Px> line_[5];          // NBG0..3, RBG0

    uint32_t cramColor(uint32_t index) const;   // index = color address (palette-relative)
    void renderNbg(int n, int y, std::vector<Px>& out);
    void renderRbg0(int y, std::vector<Px>& out);
    bool cellDot(int n, int colorMode, uint32_t charAddr, int cx, int cy, bool hf, bool vf,
                 uint32_t palette, uint32_t& rgb);
    uint32_t applyOffset(uint32_t rgb, int layerBit) const;
    bool spriteDot(int x, int y, uint32_t& rgb, int& pri) const;
};

} // namespace pc2
