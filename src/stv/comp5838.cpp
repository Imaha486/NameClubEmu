// Sega 315-5838 style data chip on the ST-V cartridge (Name Club and others)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "comp5838.h"

namespace pc2 {

// The cipher on the compressed stream (Name Club Ver.2). Every 16-bit word is
// enciphered on its own. The formulas below were derived from a real
// cartridge: the chip was given a table in which every 8-bit code stands for
// its own byte, so it returned the deciphered stream of the whole ROM, and
// that was compared word by word with the plain ROM dump (65,481 of the
// 65,536 possible words occur; the formulas agree with every one of them).
// c = word as stored in the ROM, result = word the Huffman decoder sees.
uint16_t Comp5838::decipherWord(uint16_t c)
{
    auto B = [c](int n) -> unsigned { return (c >> n) & 1u; };
    unsigned p15 = 1 ^ B(15);
    unsigned p14 = 1 ^ B(0) ^ B(2) ^ B(4) ^ B(13);
    unsigned p13 = B(5) ^ (B(7) & B(5)) ^ (B(9) & B(5)) ^ B(12) ^ (B(12) & B(7)) ^ (B(12) & B(9)) ^ (B(14) & B(7)) ^ (B(14) & B(9));
    unsigned p12 = B(11) ^ B(14);
    unsigned p11 = 1 ^ B(6) ^ B(15);
    unsigned p10 = 1 ^ B(7) ^ B(9) ^ (B(14) & B(5)) ^ (B(14) & B(7)) ^ (B(14) & B(9)) ^ (B(14) & B(12));
    unsigned p9  = 1 ^ B(7) ^ (B(12) & B(1)) ^ (B(12) & B(7)) ^ (B(12) & B(8));
    unsigned p8  = 1 ^ B(0);
    unsigned p7  = 1 ^ B(3) ^ (B(4) & B(3)) ^ (B(10) & B(4));
    unsigned p6  = B(6) ^ B(8) ^ B(15) ^ (B(15) & B(6));
    unsigned p5  = B(1) ^ B(8) ^ B(12) ^ (B(12) & B(7));
    unsigned p4  = (B(7) & B(5)) ^ (B(9) & B(5)) ^ (B(12) & B(7)) ^ (B(12) & B(9)) ^ B(14) ^ (B(14) & B(5)) ^ (B(14) & B(12));
    unsigned p3  = 1 ^ B(0) ^ B(2);
    unsigned p2  = 1 ^ B(1) ^ (B(7) & B(1)) ^ B(8) ^ (B(8) & B(7)) ^ (B(12) & B(7));
    unsigned p1  = 1 ^ B(3) ^ B(4) ^ (B(4) & B(3)) ^ (B(10) & B(3));
    unsigned p0  = B(4) ^ (B(4) & B(3)) ^ B(10) ^ (B(10) & B(3)) ^ (B(10) & B(4));
    return (uint16_t)(p15 << 15 | p14 << 14 | p13 << 13 | p12 << 12 | p11 << 11 | p10 << 10 | p9 << 9 | p8 << 8 |
                      p7 << 7 | p6 << 6 | p5 << 5 | p4 << 4 | p3 << 3 | p2 << 2 | p1 << 1 | p0);
}

uint16_t Comp5838::rom16(uint32_t a) const
{
    a -= 0x02000000;
    return a + 1 < stv_.cart.size() ? Stv::be16(&stv_.cart[a]) : 0xFFFF;
}

void Comp5838::restart(uint32_t block)
{
    src_ = block + ((uint32_t)(addrHi_ & 0x3F) << 17 | (uint32_t)addrLo_ << 1);
    bits_ = 0; nbits_ = 0;
}

int Comp5838::nextByte()
{
    // keep at least 12 bits (the longest code) in the buffer
    while (nbits_ < 12) {
        uint16_t c = rom16(src_), p = 0; src_ += 2;
        if (!decipher || !decipher(c, p)) p = decipherWord(c);
        words++;
        bits_ = (bits_ << 16 | p) & 0x0FFFFFFF; nbits_ += 16;
    }
    uint32_t code = (bits_ >> (nbits_ - 12)) & 0xFFF;
    int e = 0;
    for (int i = 1; i < 12; i++) if (code >= lens_[i * 2 + 1]) e = i;
    int len = lens_[e * 2] >> 8, first = lens_[e * 2] & 0xFF;
    if (len < 1 || len > 12) { len = 1; }
    unsigned idx = first + ((code - lens_[e * 2 + 1]) >> (12 - len));
    nbits_ -= len;
    bits_ &= (1u << nbits_) - 1;
    if (idx >= 256) return 0;
    uint16_t w = syms_[idx >> 1];
    return (idx & 1) ? (w & 0xFF) : (w >> 8);
}

uint16_t Comp5838::read16(uint32_t a)
{
    if ((a & 0x7FFFF0) != 0x7FFFF0) return rom16(a);
    switch (a & 0xE) {
    case 0x8: case 0xA: { int h = nextByte(); return (uint16_t)(h << 8 | nextByte()); }
    default: return 0;
    }
}

void Comp5838::write16(uint32_t a, uint16_t v)
{
    if ((a & 0x7FFFF0) != 0x7FFFF0) return;
    switch (a & 0xE) {
    case 0x0: addrHi_ = v; break;
    case 0x2: addrLo_ = v; restart(a & 0x07800000); break;
    case 0x4: upMode_ = (v & 0x80) ? 1 : 0; upPos_ = 0; break;
    case 0x6:
        if (upMode_ == 0) { if (upPos_ < 24) lens_[upPos_++] = v; }
        else if (upPos_ < 128) syms_[upPos_++] = v;
        break;
    default: break;
    }
}

} // namespace pc2
