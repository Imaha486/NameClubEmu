// PrintClubEmu2 - 93C46 serial EEPROM (64 x 16bit)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#pragma once
#include <cstdint>
#include <cstddef>
#include <string>

namespace pc2 {

class Eeprom93C46 {
public:
    uint16_t mem[64];
    Eeprom93C46();
    void setLines(bool cs, bool clk, bool di);
    bool doLine() const { return busy_ > 0 ? false : do_; }
    // called once per video line; models the self-timed write cycle (~2ms)
    void tickLine() { if (busy_ > 0) busy_--; }
    // File format: 128 bytes, little-endian words.
    bool load(const std::string& path);
    // factory image shipped with a ROM set; the word order is recognised from
    // the "SEGA" header the ST-V BIOS writes. Returns false for blank images.
    bool loadImage(const uint8_t* p, size_t n);
    bool save(const std::string& path) const;
    bool dirty = false;
    // ST-V BIOS settings with CABINET TYPE = 1 PLAYER (Print Club 2 refuses to
    // start on the BIOS default of 2 players). Same layout the BIOS writes.
    void loadStvDefault1P();
private:
    bool cs_ = false, clk_ = false, do_ = true;
    bool writeEnable_ = false;
    int state_ = 0;           // 0 idle/wait start, 1 shifting command, 2 reading out, 3 shifting write data
    uint32_t shift_ = 0;
    int bits_ = 0;
    int addr_ = 0;
    int op_ = 0;
    uint16_t out_ = 0;
    int outBits_ = 0;
    int busy_ = 0;
    void execCommand();
};

} // namespace pc2
