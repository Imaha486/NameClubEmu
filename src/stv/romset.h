// PrintClubEmu2 - finds and loads ROM sets (ZIP files or plain folders)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#pragma once
#include "gamelist.h"
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pc2 {

class Stv;
class ZipReader;

struct LoadReport {
    std::string error;                   // empty on success
    std::vector<std::string> warnings;
    const BiosInfo* bios = nullptr;      // nullptr: a BIOS file of unknown version was used
    std::string biosPath;                // where the BIOS came from
    std::vector<uint8_t> nv;             // factory EEPROM image of the set (may be empty)
};

// Where ROM images are looked for. 'root' may be
//   - a folder with <set>.zip files and/or <set>\ folders (a MAME style ROM folder),
//   - the folder of one set with its files loose in it (the parent folder is
//     then searched too, so stvbios\ or stvbios.zip next to it is found),
//   - one <set>.zip file.
// Files are matched by CRC-32 inside ZIP archives and by name in folders;
// clones also look in their parent set. The BIOS comes from stvbios.zip /
// stvbios\, any searched place, or the file given as 'biosFile'.
class RomLibrary {
public:
    RomLibrary();
    ~RomLibrary();
    void setRoot(const std::string& root, const std::string& biosFile = std::string());

    bool complete(const GameInfo& g, std::vector<std::string>* missing = nullptr);
    std::vector<const GameInfo*> availableGames();          // every set with all chips present
    bool load(const GameInfo& g, Stv& stv, LoadReport& rep);

private:
    struct Source;
    struct Found { Source* src = nullptr; int entry = -1; std::string file; bool exactCrc = false; };

    std::vector<std::string> searchDirs() const;
    std::vector<Source*> sourcesForSet(const std::string& id);
    std::vector<Source*> sourcesForGame(const GameInfo& g);
    Source* zipSource(const std::string& path);
    Source* dirSource(const std::string& path);
    bool find(const std::vector<Source*>& srcs, const char* name, uint32_t size, uint32_t crc, Found& out, const char* ownId);
    uint32_t fileCrc(const std::string& path, uint32_t size);
    bool readFound(const Found& f, std::vector<uint8_t>& data, std::string& err);

    std::string root_, biosFile_;
    std::map<std::string, std::unique_ptr<Source>> cache_;
    std::map<std::string, uint32_t> crcCache_;
};

} // namespace pc2
