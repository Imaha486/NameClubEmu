// PrintClubEmu2 - 93C46 serial EEPROM (64 x 16bit)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Protocol (data sheet): with CS high, the host clocks a start bit (1), a 2-bit
// opcode and a 6-bit address on DI (sampled on rising CLK). READ then shifts out
// a dummy 0 followed by 16 data bits (MSB first) on DO.
#include "eeprom93c46.h"
#include "../util/fileio.h"
#include <vector>
#include <cstdio>
#include <cstring>

namespace pc2 {

Eeprom93C46::Eeprom93C46() { for (auto& w : mem) w = 0xFFFF; }

// Image produced by the ST-V BIOS (EPR-17740) after selecting
// SYSTEM ASSIGNMENTS > CABINET TYPE = 1P in the test menu.
// "SEGA" header, then two identical copies of the settings block.
void Eeprom93C46::loadStvDefault1P()
{
    static const uint16_t img[64] = {
        0x5345, 0x4741, 0xFFFF, 0xFFFF, 0xA882, 0xFFFF, 0x0000, 0x0002,
        0x0100, 0x0101, 0x0000, 0x0000, 0x0008, 0x08FC, 0x0636, 0x0700,
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
        0x0000, 0x0000, 0xA882, 0xFFFF, 0x0000, 0x0002, 0x0100, 0x0101,
        0x0000, 0x0000, 0x0008, 0x08FC, 0x0636, 0x0700, 0x0000, 0x0000,
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
        0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 };
    for (int i = 0; i < 64; i++) mem[i] = img[i];
}

bool Eeprom93C46::load(const std::string& path)
{
    std::vector<uint8_t> buf;
    if (!readFile(path, buf, 4096) || buf.size() != 128) return false;
    // our own files are little-endian; an image whose "SEGA" header reads the
    // other way round is taken as big-endian
    bool big = std::memcmp(buf.data(), "SEGA", 4) == 0;
    for (int i = 0; i < 64; i++)
        mem[i] = big ? (uint16_t)(buf[i * 2] << 8 | buf[i * 2 + 1]) : (uint16_t)(buf[i * 2] | buf[i * 2 + 1] << 8);
    return true;
}

bool Eeprom93C46::loadImage(const uint8_t* p, size_t n)
{
    if (n != 128) return false;
    bool big = std::memcmp(p, "SEGA", 4) == 0;
    bool little = std::memcmp(p, "ESAG", 4) == 0;
    if (!big && !little) return false;          // blank or unknown: keep what we have
    for (int i = 0; i < 64; i++)
        mem[i] = big ? (uint16_t)(p[i * 2] << 8 | p[i * 2 + 1]) : (uint16_t)(p[i * 2] | p[i * 2 + 1] << 8);
    return true;
}

bool Eeprom93C46::save(const std::string& path) const
{
    FILE* f = openUtf8(path, "wb");
    if (!f) return false;
    uint8_t buf[128];
    for (int i = 0; i < 64; i++) { buf[i * 2] = (uint8_t)mem[i]; buf[i * 2 + 1] = (uint8_t)(mem[i] >> 8); }
    std::fwrite(buf, 1, 128, f);
    std::fclose(f);
    return true;
}

void Eeprom93C46::setLines(bool cs, bool clk, bool di)
{
    if (!cs) {
        cs_ = false; clk_ = clk; state_ = 0; bits_ = 0; shift_ = 0;
        do_ = true;                       // ready
        return;
    }
    if (!cs_) { cs_ = true; state_ = 0; bits_ = 0; shift_ = 0; }
    bool rising = clk && !clk_;
    clk_ = clk;
    if (!rising) return;

    switch (state_) {
    case 0:                               // wait for start bit
        if (di) { state_ = 1; bits_ = 0; shift_ = 0; }
        break;
    case 1:                               // 2 opcode bits + 6 address bits
        shift_ = (shift_ << 1) | (di ? 1 : 0);
        if (++bits_ == 8) {
            op_ = (shift_ >> 6) & 3;
            addr_ = shift_ & 0x3F;
            execCommand();
        }
        break;
    case 2:                               // shifting out read data
        if (outBits_ > 0) {
            do_ = (out_ & 0x8000) != 0;
            out_ <<= 1;
            outBits_--;
            if (outBits_ == 0) {          // sequential read: next word
                addr_ = (addr_ + 1) & 0x3F;
                out_ = mem[addr_];
                outBits_ = 16;
            }
        }
        break;
    case 3:                               // shifting in write data
        shift_ = (shift_ << 1) | (di ? 1 : 0);
        if (++bits_ == 16) {
            if (writeEnable_) {
                if (op_ == 1) mem[addr_] = (uint16_t)shift_;
                else { for (auto& w : mem) w = (uint16_t)shift_; }   // WRAL
                dirty = true;
                busy_ = 30;
            }
            state_ = 4;
            do_ = true;
        }
        break;
    default:
        break;
    }
}

void Eeprom93C46::execCommand()
{
    switch (op_) {
    case 2:                               // READ
        out_ = mem[addr_];
        outBits_ = 16;
        do_ = false;                      // dummy zero
        state_ = 2;
        break;
    case 1:                               // WRITE
        state_ = 3; bits_ = 0; shift_ = 0;
        break;
    case 3:                               // ERASE
        if (writeEnable_) { mem[addr_] = 0xFFFF; dirty = true; busy_ = 30; }
        state_ = 4; do_ = true;
        break;
    case 0:
        switch ((addr_ >> 4) & 3) {
        case 0: writeEnable_ = false; state_ = 4; break;               // EWDS
        case 3: writeEnable_ = true; state_ = 4; break;                // EWEN
        case 2: if (writeEnable_) { for (auto& w : mem) w = 0xFFFF; dirty = true; busy_ = 30; } state_ = 4; break; // ERAL
        case 1: op_ = 0; state_ = 3; bits_ = 0; shift_ = 0; break;     // WRAL
        }
        do_ = true;
        break;
    }
}

} // namespace pc2
