// PrintClubEmu2 - Print Club 2 (ST-V) cartridge catalogue
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#pragma once
#include <cstdint>

namespace pc2 {

enum class Region { Japan, USA, Other };

// One ROM chip image. Offsets are positions in the 48MB cartridge window
// (0x02000000-); each file is a 16-bit image stored byte-swapped.
struct RomFile { const char* name; uint32_t offset; uint32_t size; uint32_t crc; };

struct GameInfo {
    const char* id;          // short set name, also the ZIP file name
    const char* parent;      // set that holds the shared files (clones), or nullptr
    const char* title;
    const char* year;
    Region region;           // decides which BIOS the cartridge accepts
    const char* nvName;      // factory EEPROM image in the set, or nullptr
    uint32_t nvCrc;
    bool supported;          // false: needs the 315-5838 protection chip (not emulated)
    const RomFile* files;
    int fileCount;
};

struct BiosInfo { const char* name; uint32_t crc; Region region; const char* label; };

extern const GameInfo kGameList[];
extern const int kGameCount;
extern const BiosInfo kBiosList[];
extern const int kBiosCount;

const GameInfo* findGameInfo(const char* id);

} // namespace pc2
