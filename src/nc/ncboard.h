// NameClubEmu - Name Club (Sega ST-V) cabinet peripherals: the card printer
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// What the game talks to (worked out by observing the game program):
//  * Light pen: VDP2 external latch (see Stv::penX/penY), switch on IOGA
//    PORT-E bit4 (active low).
//  * Card printer interface: memory shared with the printer at
//    0x00500000-0x007FFFFF. All 16-bit values below are written by the SH-2
//    as words; the printer reads the bytes of each word the other way round
//    (it is a little-endian machine).
//      0x500000 w  request / status. The game writes a request number and
//                  waits until the printer puts a status back (0 = normal):
//                    1 I/F buffer clear    2 driver init     3 image transfer
//                    4 text transfer       5 start printing  6 continue printing
//                    7 printing counter    8 reset service counter
//                    9 feed ribbon        10 stop image transfer
//                  status 11.. = errors: 11 no paper, 12 paper jam, 13 ribbon
//                  end, 14 printer offline, 15 communication error, 16 head
//                  temperature warning, 17 abnormal head temperature,
//                  18 call service man, 19 image transfer aborted
//      0x500002 l  service counter     0x50000A l  total counter
//      0x500012 w  choice              0x500014 w  number of copies (6)
//      0x500016 w  paper direction     0x500018 w  graphic mode
//      0x50001A w  graphic quantity    0x50001C w  picture X position
//      0x50001E w  picture Y position  0x500020 w  picture width (650)
//      0x500022 w  picture height (361)
//      0x500026 w  cards printed so far (the game waits for = copies)
//      0x500040..  the picture, 3 bytes per pixel (B, G, R as the printer
//                  reads them), width x height
//      0x67CE00..  text: one 16-byte record per glyph: glyph number (1..),
//                  x, y, width, height (16 bit each, printer byte order);
//                  glyph number 0 ends the list
//      0x67D600..  for each glyph number a 32-bit offset from 0x500000 to its
//                  bitmap: 4 bits per pixel (0 = full ink .. 4 = no ink),
//                  rows of width/2 bytes. The game gets the glyphs from the
//                  cartridge's data chip (Comp5838) and stores them at
//                  0x67D800 and up.
#pragma once
#include <cstdint>
#include <functional>
#include <vector>
#include "../stv/stv.h"

namespace pc2 {

class NcBoard : public StvExtension {
public:
    explicit NcBoard(Stv& stv);
    void attach();                 // make this the board the CPUs see
    void reset();
    uint8_t extRead8(uint32_t a) override;
    void extWrite8(uint32_t a, uint8_t v) override;
    void frameTick() override;

    // size of one card in printer dots, and the card as it will be printed
    static const int kCardW = 1300, kCardH = 820;
    void composeCard(std::vector<uint32_t>& out, int& w, int& h) const;
    int textGlyphs() const;        // number of glyphs in the text list

    std::function<void(int copies)> onPrintStart;   // "start printing" accepted
    std::function<void(int n, int copies)> onCardDone;
    int cardFrames = 900;          // time one card takes (15 seconds)
    int status = 0;                // status the printer reports (0 = normal); set 11.. to test errors
    bool printing() const { return printing_; }

    std::vector<uint8_t> mem = std::vector<uint8_t>(0x300000, 0);   // 0x500000-0x7FFFFF
private:
    Stv& stv_;
    uint16_t lastCmd_ = 0xFFFF;
    int busy_ = 0;
    bool printing_ = false; int printT_ = 0, printed_ = 0, copies_ = 0;
    uint32_t servCount_ = 0, totalCount_ = 0;
    uint16_t reg(int o) const { return (uint16_t)(mem[o] << 8 | mem[o + 1]); }
    void setReg(int o, uint16_t v) { mem[o] = (uint8_t)(v >> 8); mem[o + 1] = (uint8_t)v; }
    uint8_t pbyte(uint32_t o) const { o ^= 1; return o < mem.size() ? mem[o] : 0; }   // byte as the printer reads it
    uint16_t pword(uint32_t o) const { return (uint16_t)(pbyte(o) | pbyte(o + 1) << 8); }
};

} // namespace pc2
