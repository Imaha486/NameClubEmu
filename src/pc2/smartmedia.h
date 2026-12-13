// PrintClubEmu2 - SmartMedia (NAND flash) card used as the "digital film"
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pc2 {

// 4MB 5V SmartMedia: 512 blocks x 16 pages x (512 + 16) bytes, ID 98h/6Bh.
// Image files are raw dumps in this order (page data followed by its spare area).
class SmartMedia {
public:
    static constexpr int kPage = 528;
    static constexpr int kPages = 8192;
    static constexpr size_t kImageSize = (size_t)kPage * kPages;   // 4,325,376 bytes

    SmartMedia();
    bool present = false;
    bool dirty = false;
    std::vector<uint8_t> mem;              // raw image

    bool loadImage(const std::string& path);
    bool saveImage(const std::string& path) const;
    void blank();                          // all 0xFF (unformatted)

    // Build a formatted card (CIS + FAT12) containing the given files in the root directory.
    struct File { std::string name83; std::vector<uint8_t> data; };
    void format(const std::vector<File>& files);
    // Files in the root directory of a formatted card (FAT12); false if unreadable.
    bool readFiles(std::vector<File>& out) const;

    // bus interface (driven by the SSFDC unit)
    void setControl(uint8_t ctl) { ctl_ = ctl; }   // bit7 CE#(1=deselect) bit6 CLE bit5 ALE
    void writeData(uint8_t v);
    uint8_t readData();

private:
    uint8_t ctl_ = 0x80;
    enum Mode { Idle, Id, Status, ReadAddr, Read, ProgAddr, Prog, EraseAddr } mode_ = Idle;
    uint8_t cmd_ = 0, readArea_ = 0;       // 0x00 / 0x01 / 0x50
    std::vector<uint8_t> addr_;
    std::vector<uint8_t> inbuf_;
    int idPos_ = 0;
    uint32_t rpage_ = 0, rcol_ = 0;
    uint32_t rowAddr(size_t first) const;
};

} // namespace pc2
