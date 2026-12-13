// PrintClubEmu2 - finds and loads ROM sets (ZIP files or plain folders)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "romset.h"
#include "stv.h"
#include "../util/fileio.h"
#include "../util/zip.h"
#include <cstdio>

namespace pc2 {

struct RomLibrary::Source {
    std::string path;
    bool zip = false;
    bool ok = false;
    std::unique_ptr<ZipReader> zr;
    std::map<std::string, std::string> files;   // lower-case name -> real name (folders)
};

RomLibrary::RomLibrary() = default;
RomLibrary::~RomLibrary() = default;

void RomLibrary::setRoot(const std::string& root, const std::string& biosFile)
{
    root_ = root;
    biosFile_ = biosFile;
    cache_.clear();
    crcCache_.clear();
}

static bool endsWithZip(const std::string& p)
{
    std::string l = lowerAscii(p);
    return l.size() > 4 && l.compare(l.size() - 4, 4, ".zip") == 0;
}

std::vector<std::string> RomLibrary::searchDirs() const
{
    std::vector<std::string> dirs;
    if (root_.empty()) return dirs;
    std::string dir = isFile(root_) ? parentPath(root_) : root_;
    if (dir.empty()) dir = ".";
    dirs.push_back(dir);
    // a folder named after a set (or stvbios) is one set's folder inside a ROM folder
    std::string base = lowerAscii(fileName(dir));
    if (base == "stvbios" || findGameInfo(base.c_str())) {
        std::string up = parentPath(dir);
        if (!up.empty()) dirs.push_back(up);
    }
    return dirs;
}

RomLibrary::Source* RomLibrary::zipSource(const std::string& path)
{
    auto it = cache_.find("z:" + path);
    if (it != cache_.end()) return it->second->ok ? it->second.get() : nullptr;
    auto s = std::make_unique<Source>();
    s->path = path; s->zip = true;
    s->zr = std::make_unique<ZipReader>();
    s->ok = s->zr->open(path);
    Source* r = s->ok ? s.get() : nullptr;
    cache_["z:" + path] = std::move(s);
    return r;
}

RomLibrary::Source* RomLibrary::dirSource(const std::string& path)
{
    auto it = cache_.find("d:" + path);
    if (it != cache_.end()) return it->second->ok ? it->second.get() : nullptr;
    auto s = std::make_unique<Source>();
    s->path = path;
    s->ok = isDirectory(path);
    if (s->ok) for (const auto& n : listFiles(path)) s->files[lowerAscii(n)] = n;
    Source* r = s->ok ? s.get() : nullptr;
    cache_["d:" + path] = std::move(s);
    return r;
}

std::vector<RomLibrary::Source*> RomLibrary::sourcesForSet(const std::string& id)
{
    std::vector<Source*> v;
    auto add = [&](Source* s) {
        if (!s) return;
        for (Source* x : v) if (x == s) return;
        v.push_back(s);
    };
    for (const auto& d : searchDirs()) {
        std::string z = joinPath(d, id + ".zip");
        if (isFile(z)) add(zipSource(z));
        std::string f = joinPath(d, id);
        if (isDirectory(f)) add(dirSource(f));
    }
    // a ZIP chosen directly, and loose files in the chosen folder
    if (isFile(root_) && endsWithZip(root_)) add(zipSource(root_));
    for (const auto& d : searchDirs()) add(dirSource(d));
    return v;
}

std::vector<RomLibrary::Source*> RomLibrary::sourcesForGame(const GameInfo& g)
{
    std::vector<Source*> v = sourcesForSet(g.id);
    if (g.parent)
        for (Source* s : sourcesForSet(g.parent)) {
            bool dup = false;
            for (Source* x : v) if (x == s) dup = true;
            if (!dup) v.push_back(s);
        }
    return v;
}

uint32_t RomLibrary::fileCrc(const std::string& path, uint32_t size)
{
    auto it = crcCache_.find(path);
    if (it != crcCache_.end()) return it->second;
    std::vector<uint8_t> d;
    uint32_t c = 0;
    if (readFile(path, d, size + 1) && d.size() == size) c = crc32(d.data(), d.size());
    else c = 0xFFFFFFFFu;                 // unreadable or wrong size: never matches a catalogue CRC we use
    crcCache_[path] = c;
    return c;
}

static bool ownedBy(const std::string& path, const char* id)
{
    if (!id) return false;
    std::string n = lowerAscii(fileName(path));
    std::string i = id;
    return n == i || n == i + ".zip";
}

bool RomLibrary::find(const std::vector<Source*>& srcs, const char* name, uint32_t size, uint32_t crc,
                      Found& out, const char* ownId)
{
    std::string want = lowerAscii(name);
    // 1) the right contents: CRC inside archives (any name), CRC of the
    //    same-named file in folders (chip names like "ic22.bin" are shared by
    //    many sets, so a name alone proves nothing)
    for (Source* s : srcs) {
        if (s->zip) {
            const auto& es = s->zr->entries();
            for (size_t i = 0; i < es.size(); i++)
                if (es[i].crc == crc && es[i].size == size) { out = Found{ s, (int)i, std::string(), true }; return true; }
        } else {
            auto it = s->files.find(want);
            if (it == s->files.end()) continue;
            std::string p = joinPath(s->path, it->second);
            if (fileCrc(p, size) == crc) { out = Found{ s, -1, p, true }; return true; }
        }
    }
    // 2) a different revision of the chip, accepted (with a warning) only in
    //    the set's own ZIP or folder
    for (Source* s : srcs) {
        if (!ownedBy(s->path, ownId)) continue;
        if (s->zip) {
            const auto& es = s->zr->entries();
            for (size_t i = 0; i < es.size(); i++)
                if (lowerAscii(es[i].name) == want && es[i].size == size) { out = Found{ s, (int)i, std::string(), false }; return true; }
        } else {
            auto it = s->files.find(want);
            if (it == s->files.end()) continue;
            std::string p = joinPath(s->path, it->second);
            if (fileCrc(p, size) != 0xFFFFFFFFu) { out = Found{ s, -1, p, false }; return true; }
        }
    }
    return false;
}

bool RomLibrary::readFound(const Found& f, std::vector<uint8_t>& data, std::string& err)
{
    if (f.src->zip) {
        std::string e;
        if (!f.src->zr->read(f.src->zr->entries()[(size_t)f.entry], data, &e)) {
            err = fileName(f.src->path) + " : " + f.src->zr->entries()[(size_t)f.entry].name + " (" + e + ")";
            return false;
        }
        return true;
    }
    if (!readFile(f.file, data)) { err = f.file; return false; }
    return true;
}

bool RomLibrary::complete(const GameInfo& g, std::vector<std::string>* missing)
{
    std::vector<Source*> srcs = sourcesForGame(g);
    bool ok = true;
    for (int i = 0; i < g.fileCount; i++) {
        Found f;
        if (!find(srcs, g.files[i].name, g.files[i].size, g.files[i].crc, f, g.id)) {
            ok = false;
            if (missing) missing->push_back(g.files[i].name); else break;
        }
    }
    return ok;
}

std::vector<const GameInfo*> RomLibrary::availableGames()
{
    std::vector<const GameInfo*> v;
    for (int i = 0; i < kGameCount; i++)
        if (complete(kGameList[i])) v.push_back(&kGameList[i]);
    return v;
}

static std::string hex8(uint32_t v) { char b[16]; std::snprintf(b, sizeof b, "%08x", v); return b; }

bool RomLibrary::load(const GameInfo& g, Stv& stv, LoadReport& rep)
{
    rep = LoadReport();
    if (!g.supported) {
        rep.error = std::string(g.id) + " uses the 315-5838 protection chip, which is not emulated";
        return false;
    }
    std::vector<Source*> srcs = sourcesForGame(g);
    std::vector<std::string> missing;
    if (!complete(g, &missing)) {
        rep.error = "missing:";
        for (const auto& m : missing) rep.error += " " + m;
        return false;
    }
    std::vector<uint8_t> data;
    for (int i = 0; i < g.fileCount; i++) {
        const RomFile& rf = g.files[i];
        Found f;
        find(srcs, rf.name, rf.size, rf.crc, f, g.id);
        std::string err;
        if (!readFound(f, data, err)) { rep.error = "cannot read " + err; return false; }
        if (data.size() != rf.size) { rep.error = std::string("wrong size: ") + rf.name; return false; }
        if (!f.exactCrc) {
            uint32_t c = crc32(data.data(), data.size());
            if (c != rf.crc) rep.warnings.push_back(std::string(rf.name) + ": CRC " + hex8(c) + " (expected " + hex8(rf.crc) + ")");
        }
        stv.loadCartImage(data.data(), rf.offset, rf.size);
    }

    // factory EEPROM image (used only when no saved settings exist)
    if (g.nvName) {
        Found f;
        std::string err;
        if (find(srcs, g.nvName, 128, g.nvCrc, f, g.id) && readFound(f, data, err) && data.size() == 128) rep.nv = data;
    }

    // BIOS: one made for the cartridge's region, preferring the tested version
    std::vector<Source*> bsrcs = sourcesForSet("stvbios");
    for (Source* s : srcs) {
        bool dup = false;
        for (Source* x : bsrcs) if (x == s) dup = true;
        if (!dup) bsrcs.push_back(s);
    }
    if (endsWithZip(biosFile_) && isFile(biosFile_))
        if (Source* s = zipSource(biosFile_)) {
            bool dup = false;
            for (Source* x : bsrcs) if (x == s) dup = true;
            if (!dup) bsrcs.insert(bsrcs.begin(), s);
        }
    std::vector<uint8_t> userBios;
    uint32_t userCrc = 0;
    if (!biosFile_.empty() && !endsWithZip(biosFile_) && readFile(biosFile_, userBios, 0x100000) && userBios.size() == 0x80000) {
        userCrc = crc32(userBios.data(), userBios.size());
        if (Source* s = dirSource(parentPath(biosFile_))) {
            bool dup = false;
            for (Source* x : bsrcs) if (x == s) dup = true;
            if (!dup) bsrcs.push_back(s);
        }
    } else {
        userBios.clear();
    }
    std::vector<const BiosInfo*> order;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < kBiosCount; i++)
            if ((kBiosList[i].region == g.region) == (pass == 0)) order.push_back(&kBiosList[i]);
    for (const BiosInfo* b : order) {
        if (!userBios.empty() && userCrc == b->crc) {
            stv.loadBiosImage(userBios.data(), userBios.size());
            rep.bios = b; rep.biosPath = biosFile_;
            break;
        }
        Found f;
        std::string err;
        if (find(bsrcs, b->name, 0x80000, b->crc, f, nullptr) && readFound(f, data, err) && data.size() == 0x80000) {
            stv.loadBiosImage(data.data(), data.size());
            rep.bios = b;
            rep.biosPath = f.src->zip ? f.src->path + " : " + f.src->zr->entries()[(size_t)f.entry].name : f.file;
            break;
        }
    }
    if (!rep.bios) {
        if (userBios.empty()) { rep.error = "BIOS not found"; return false; }
        stv.loadBiosImage(userBios.data(), userBios.size());
        rep.biosPath = biosFile_;
        rep.warnings.push_back("unknown BIOS version (CRC " + hex8(userCrc) + ")");
    } else if (rep.bios->region != g.region) {
        rep.warnings.push_back(std::string("BIOS region does not match the cartridge: ") + rep.bios->label);
    }
    return true;
}

} // namespace pc2
