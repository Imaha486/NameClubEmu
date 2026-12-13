// Sega 315-5838 style data chip on the ST-V cartridge (Name Club and others)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Worked out by watching what the Name Club program does with it:
//  * the registers sit at the end of every 8MB block of the cartridge area,
//    block + 0x7FFFF0 (the game uses the block its data is in)
//      +0 w  source address, bits 22-17 (in bits 5-0)
//      +2 w  source address, bits 16-1
//      +4 w  0x0000 = start uploading the code length table (24 words),
//            0x0080 = start uploading the symbol table (128 words = 256 bytes)
//      +6 w  table data
//      +8 r  decompressed data, two bytes per read (+8 and +A give 4 bytes)
//  * the data is a canonical Huffman code. Code length table: 12 pairs of
//    (length << 8 | index of the first symbol of that length), first code of
//    that length left aligned in 12 bits. Symbols are bytes.
//  * every 16-bit word of the compressed stream is enciphered in the ROM
//    (each word on its own; 0x0000 is stored as 0x9329 on Name Club Ver.2):
//    see decipherWord().
//  * the game writes 2 to 0x04200000 before it uses the chip and 1 afterwards.
//    On the real cartridge the chip only answers after the 2 has been written
//    (without it the data port returns 0x00B0 or 0xFFFF). Not modelled here.
#pragma once
#include <cstdint>
#include <functional>
#include "stv.h"

namespace pc2 {

class Comp5838 : public StvCartIo {
public:
    explicit Comp5838(Stv& stv) : stv_(stv) {}
    uint16_t read16(uint32_t a) override;
    void write16(uint32_t a, uint16_t v) override;
    static uint16_t decipherWord(uint16_t c);   // Name Club Ver.2
    // other cartridges may use another cipher: set this to replace it
    std::function<bool(uint16_t cipher, uint16_t& plain)> decipher;
    uint64_t words = 0;           // stream words read so far
private:
    Stv& stv_;
    uint16_t lens_[24]{}, syms_[128]{};
    int upMode_ = 0, upPos_ = 0;
    uint32_t src_ = 0;            // byte offset in the cartridge area
    uint32_t bits_ = 0; int nbits_ = 0;
    uint16_t addrHi_ = 0, addrLo_ = 0;
    void restart(uint32_t block);
    int nextByte();
    uint16_t rom16(uint32_t a) const;
};

} // namespace pc2
