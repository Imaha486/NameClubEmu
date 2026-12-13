// PrintClubEmu2 - SmartMedia (NAND flash) card used as the "digital film"
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// NAND commands (data sheet): FF reset, 90 read ID, 00/01/50 read (A/B/spare),
// 80..10 page program, 60..D0 block erase, 70 read status.
// Logical format follows the SSFDC Forum specification: CIS block, logical
// block addresses in the spare area, 22-bit Hamming ECC per 256 bytes, FAT12.
#include "smartmedia.h"
#include "../util/fileio.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>

namespace pc2 {

SmartMedia::SmartMedia() : mem(kImageSize, 0xFF) {}

void SmartMedia::blank() { std::fill(mem.begin(), mem.end(), 0xFF); }

bool SmartMedia::loadImage(const std::string& path)
{
    FILE* f = pc2::openUtf8(path.c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> d(kImageSize);
    size_t n = std::fread(d.data(), 1, kImageSize, f);
    std::fclose(f);
    if (n != kImageSize) return false;
    mem.swap(d);
    present = true;
    dirty = false;
    return true;
}

bool SmartMedia::saveImage(const std::string& path) const
{
    FILE* f = pc2::openUtf8(path.c_str(), "wb");
    if (!f) return false;
    std::fwrite(mem.data(), 1, mem.size(), f);
    std::fclose(f);
    return true;
}

uint32_t SmartMedia::rowAddr(size_t first) const
{
    uint32_t r = 0;
    for (size_t i = first, sh = 0; i < addr_.size(); i++, sh += 8) r |= (uint32_t)addr_[i] << sh;
    return r;
}

void SmartMedia::writeData(uint8_t v)
{
    if (ctl_ & 0x80) return;                       // chip not selected
    bool cle = (ctl_ & 0x40) != 0, ale = (ctl_ & 0x20) != 0;
    if (cle) {
        switch (v) {
        case 0xFF: mode_ = Idle; break;
        case 0x90: mode_ = Id; idPos_ = 0; addr_.clear(); break;
        case 0x70: mode_ = Status; break;
        case 0x00: case 0x01: case 0x50:
            readArea_ = v; mode_ = ReadAddr; addr_.clear(); break;
        case 0x80: mode_ = ProgAddr; addr_.clear(); inbuf_.clear(); break;
        case 0x10: {                               // program
            if (addr_.size() < 3) { mode_ = Status; break; }
            uint32_t page = rowAddr(1) % kPages;
            uint32_t col = addr_[0] + (readArea_ == 0x01 ? 256u : readArea_ == 0x50 ? 512u : 0u);
            uint8_t* p = &mem[(size_t)page * kPage];
            for (size_t i = 0; i < inbuf_.size() && col + i < (uint32_t)kPage; i++) p[col + i] &= inbuf_[i];
            dirty = true;
            readArea_ = 0;
            mode_ = Status;
            break; }
        case 0x60: mode_ = EraseAddr; addr_.clear(); break;
        case 0xD0: {                               // erase block
            uint32_t page = (rowAddr(0) % kPages) & ~15u;
            std::memset(&mem[(size_t)page * kPage], 0xFF, (size_t)kPage * 16);
            dirty = true;
            mode_ = Status;
            break; }
        default: break;
        }
        return;
    }
    if (ale) {
        addr_.push_back(v);
        if (mode_ == ReadAddr && addr_.size() == 3) {    // column, row low, row high
            rpage_ = rowAddr(1) % kPages;
            rcol_ = addr_[0] + (readArea_ == 0x01 ? 256u : readArea_ == 0x50 ? 512u : 0u);
            mode_ = Read;
            static const bool lg = std::getenv("PC2_SMLOG") != nullptr;
            if (lg) std::fprintf(stderr, "[sm] read page %u col %u\n", rpage_, rcol_);
        }
        return;
    }
    if (mode_ == ProgAddr || mode_ == Prog) { mode_ = Prog; inbuf_.push_back(v); }
}

uint8_t SmartMedia::readData()
{
    switch (mode_) {
    case Id: { static const uint8_t id[2] = { 0x98, 0x6B }; uint8_t v = idPos_ < 2 ? id[idPos_] : 0; idPos_++; return v; }
    case Status: return 0xC0;                       // ready, not write protected, pass
    case Read: {
        uint8_t v = mem[(size_t)rpage_ * kPage + rcol_];
        if (++rcol_ >= (uint32_t)kPage) {           // sequential read continues on the next page
            rcol_ = readArea_ == 0x50 ? 512 : 0;
            rpage_ = (rpage_ + 1) % kPages;
        }
        return v; }
    default: return 0xFF;
    }
}

// ---------------------------------------------------------------------------
// Formatting
// ---------------------------------------------------------------------------
static int parity8(unsigned v) { v ^= v >> 4; v ^= v >> 2; v ^= v >> 1; return v & 1; }

// SmartMedia ECC over 256 bytes: line parity LP0-LP15, column parity CP0-CP5
static void ecc256(const uint8_t* d, uint8_t out[3])
{
    int lp[16] = {}, cp[6] = {};
    for (int i = 0; i < 256; i++) {
        uint8_t b = d[i];
        int p = parity8(b);
        for (int bit = 0; bit < 8; bit++) lp[2 * bit + ((i >> bit) & 1)] ^= p;
        int x[8]; for (int k = 0; k < 8; k++) x[k] = (b >> k) & 1;
        cp[0] ^= x[0] ^ x[2] ^ x[4] ^ x[6]; cp[1] ^= x[1] ^ x[3] ^ x[5] ^ x[7];
        cp[2] ^= x[0] ^ x[1] ^ x[4] ^ x[5]; cp[3] ^= x[2] ^ x[3] ^ x[6] ^ x[7];
        cp[4] ^= x[0] ^ x[1] ^ x[2] ^ x[3]; cp[5] ^= x[4] ^ x[5] ^ x[6] ^ x[7];
    }
    int e0 = 0, e1 = 0, e2 = 3;
    for (int k = 0; k < 8; k++) { e0 |= lp[k] << k; e1 |= lp[8 + k] << k; }
    for (int k = 0; k < 6; k++) e2 |= cp[k] << (k + 2);
    out[0] = (uint8_t)~e0; out[1] = (uint8_t)~e1; out[2] = (uint8_t)(~e2 | 3);
}

static uint16_t blockAddrField(int lba)
{
    uint16_t v = (uint16_t)(0x1000 | (lba << 1));
    if (parity8(v & 0xFF) ^ parity8(v >> 8)) v |= 1;
    return v;
}

// Standard SmartMedia card information structure (CIS), as defined by the SSFDC spec.
static const uint8_t kCis[110] = {
    0x01, 0x03, 0xD9, 0x01, 0xFF, 0x18, 0x02, 0xDF, 0x01, 0x20, 0x04, 0x00, 0x00, 0x00, 0x00, 0x21,
    0x02, 0x04, 0x01, 0x22, 0x02, 0x01, 0x01, 0x22, 0x03, 0x02, 0x04, 0x07, 0x1A, 0x05, 0x01, 0x03,
    0x00, 0x02, 0x0F, 0x1B, 0x08, 0xC0, 0xC0, 0xA1, 0x01, 0x55, 0x08, 0x00, 0x20, 0x1B, 0x0A, 0xC1,
    0x41, 0x99, 0x01, 0x55, 0x64, 0xF0, 0xFF, 0xFF, 0x20, 0x1B, 0x0C, 0x82, 0x41, 0x18, 0xEA, 0x61,
    0xF0, 0x01, 0x07, 0xF6, 0x03, 0x01, 0xEE, 0x1B, 0x0C, 0x83, 0x41, 0x18, 0xEA, 0x61, 0x70, 0x01,
    0x07, 0x76, 0x03, 0x01, 0xEE, 0x15, 0x14, 0x05, 0x00, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20,
    0x00, 0x20, 0x20, 0x20, 0x20, 0x00, 0x30, 0x2E, 0x30, 0x00, 0xFF, 0x14, 0x00, 0xFF };

void SmartMedia::format(const std::vector<File>& files)
{
    const int logBlocks = 500, total = logBlocks * 16, hidden = 27;
    // 8 sectors per cluster: the Print Club 2 file system assumes it (it does
    // not read the value from the boot sector)
    const int spc = 8, rsv = 1, nfat = 2, rootEnt = 256, fatSz = 3;
    std::vector<std::vector<uint8_t>> sec(total);
    auto S = [&](int n) -> std::vector<uint8_t>& { if (sec[n].empty()) sec[n].assign(512, 0); return sec[n]; };

    // MBR
    auto chs = [](int l, uint8_t* o) { int spt = 16, hd = 4; int c = l / (spt * hd), h = (l / spt) % hd, s = l % spt + 1;
                                       o[0] = (uint8_t)h; o[1] = (uint8_t)(((c >> 2) & 0xC0) | s); o[2] = (uint8_t)c; };
    { auto& m = S(0); uint8_t* e = &m[0x1BE];
      e[0] = 0x80; chs(hidden, e + 1); e[4] = 0x01; chs(total - 1, e + 5);
      uint32_t st = hidden, ln = total - hidden;
      for (int i = 0; i < 4; i++) { e[8 + i] = (uint8_t)(st >> (8 * i)); e[12 + i] = (uint8_t)(ln >> (8 * i)); }
      m[510] = 0x55; m[511] = 0xAA; }
    // Partition boot sector
    { auto& b = S(hidden);
      const uint8_t head[3] = { 0xE9, 0x00, 0x00 }; std::memcpy(&b[0], head, 3);
      std::memcpy(&b[3], "SEGA 1.0", 8);
      auto w16 = [&](int o, int v) { b[o] = (uint8_t)v; b[o + 1] = (uint8_t)(v >> 8); };
      w16(11, 512); b[13] = spc; w16(14, rsv); b[16] = nfat; w16(17, rootEnt); w16(19, total - hidden);
      b[21] = 0xF8; w16(22, fatSz); w16(24, 16); w16(26, 4);
      b[28] = hidden; b[29] = 0; b[30] = 0; b[31] = 0;
      b[38] = 0x29; b[39] = 0x78; b[40] = 0x56; b[41] = 0x34; b[42] = 0x12;
      std::memcpy(&b[43], "NO NAME    FAT12   ", 19);
      b[510] = 0x55; b[511] = 0xAA; }
    // FAT + root directory + data
    std::vector<uint8_t> fat(fatSz * 512, 0); fat[0] = 0xF8; fat[1] = 0xFF; fat[2] = 0xFF;
    const int maxClus = (total - hidden - rsv - nfat * fatSz - rootEnt * 32 / 512) / spc + 1;   // last cluster number
    auto setFat = [&](int n, int v) { int o = n * 3 / 2;
        if (n & 1) { fat[o] = (uint8_t)((fat[o] & 0x0F) | ((v << 4) & 0xF0)); fat[o + 1] = (uint8_t)(v >> 4); }
        else { fat[o] = (uint8_t)v; fat[o + 1] = (uint8_t)((fat[o + 1] & 0xF0) | ((v >> 8) & 0x0F)); } };
    std::vector<uint8_t> root(rootEnt * 32, 0);
    int dataStart = hidden + rsv + nfat * fatSz + rootEnt * 32 / 512;
    int clus = 2, di = 0;
    for (const auto& f : files) {
        if (di >= rootEnt) break;
        uint8_t* e = &root[di * 32]; di++;
        std::string n = f.name83, base = n, ext;
        size_t dot = n.find('.'); if (dot != std::string::npos) { base = n.substr(0, dot); ext = n.substr(dot + 1); }
        for (int i = 0; i < 8; i++) e[i] = i < (int)base.size() ? (uint8_t)base[i] : ' ';
        for (int i = 0; i < 3; i++) e[8 + i] = i < (int)ext.size() ? (uint8_t)ext[i] : ' ';
        e[11] = 0x20; e[24] = 0x21; e[25] = 0x25;
        int ncl = (int)((f.data.size() + spc * 512 - 1) / (spc * 512));
        if (clus + ncl - 1 > maxClus) break;                 // card full
        e[26] = (uint8_t)(ncl ? clus : 0); e[27] = (uint8_t)((ncl ? clus : 0) >> 8);
        for (int i = 0; i < 4; i++) e[28 + i] = (uint8_t)(f.data.size() >> (8 * i));
        for (int k = 0; k < ncl; k++) {
            setFat(clus + k, k < ncl - 1 ? clus + k + 1 : 0xFFF);
            for (int s = 0; s < spc; s++) {
                size_t off = (size_t)(k * spc + s) * 512;
                if (off >= f.data.size()) break;
                auto& d = S(dataStart + (clus + k - 2) * spc + s);
                size_t n2 = f.data.size() - off; if (n2 > 512) n2 = 512;
                std::memcpy(d.data(), &f.data[off], n2);
            }
        }
        clus += ncl;
    }
    for (int i = 0; i < nfat; i++) for (int s = 0; s < fatSz; s++)
        std::memcpy(S(hidden + rsv + i * fatSz + s).data(), &fat[s * 512], 512);
    for (int s = 0; s < rootEnt * 32 / 512; s++)
        std::memcpy(S(hidden + rsv + nfat * fatSz + s).data(), &root[s * 512], 512);

    // physical layout: block 0 = CIS, logical block n -> physical block n+1
    blank();
    auto put = [&](int pblk, int pg, const uint8_t* data, int lba) {
        uint8_t* p = &mem[((size_t)pblk * 16 + pg) * kPage];
        std::memcpy(p, data, 512);
        uint8_t* s = p + 512;
        std::memset(s, 0xFF, 16);
        uint16_t a = lba >= 0 ? blockAddrField(lba) : 0;
        s[6] = (uint8_t)(a >> 8); s[7] = (uint8_t)a; s[11] = (uint8_t)(a >> 8); s[12] = (uint8_t)a;
        ecc256(data + 256, s + 8);
        ecc256(data, s + 13);
    };
    uint8_t cis[512]; std::memset(cis, 0, sizeof cis);
    std::memcpy(cis, kCis, sizeof kCis); std::memcpy(cis + 256, kCis, sizeof kCis);
    put(0, 0, cis, -1); put(0, 1, cis, -1);
    static const uint8_t zero[512] = {};
    for (int lb = 0; lb < logBlocks; lb++)
        for (int pg = 0; pg < 16; pg++) {
            int n = lb * 16 + pg;
            put(lb + 1, pg, sec[n].empty() ? zero : sec[n].data(), lb);
        }
    present = true;
    dirty = true;
}

// ---------------------------------------------------------------------------
// Reading files back (logical blocks are found through the spare area)
// ---------------------------------------------------------------------------
bool SmartMedia::readFiles(std::vector<File>& out) const
{
    out.clear();
    const int blocks = kPages / 16;
    std::vector<int> map(1024, -1);                    // logical block -> physical block
    for (int pb = 0; pb < blocks; pb++) {
        const uint8_t* s = &mem[((size_t)pb * 16) * kPage + 512];
        uint16_t a = (uint16_t)(s[6] << 8 | s[7]);
        if ((a & 0xF800) != 0x1000) { a = (uint16_t)(s[11] << 8 | s[12]); if ((a & 0xF800) != 0x1000) continue; }
        int lba = (a >> 1) & 0x3FF;
        if (map[lba] < 0) map[lba] = pb;
    }
    auto sector = [&](uint32_t n) -> const uint8_t* {
        int lb = (int)(n / 16);
        if (lb >= 1024 || map[lb] < 0) return nullptr;
        return &mem[((size_t)map[lb] * 16 + n % 16) * kPage];
    };
    const uint8_t* mbr = sector(0);
    if (!mbr || mbr[510] != 0x55 || mbr[511] != 0xAA) return false;
    uint32_t start = mbr[0x1C6] | mbr[0x1C7] << 8 | mbr[0x1C8] << 16 | (uint32_t)mbr[0x1C9] << 24;
    const uint8_t* bs = sector(start);
    if (!bs) return false;
    int bps = bs[11] | bs[12] << 8, spc = bs[13], rsv = bs[14] | bs[15] << 8, nfat = bs[16];
    int rootEnt = bs[17] | bs[18] << 8, fatSz = bs[22] | bs[23] << 8;
    if (bps != 512 || spc <= 0 || nfat <= 0 || fatSz <= 0 || rootEnt <= 0) return false;
    std::vector<uint8_t> fat((size_t)fatSz * 512);
    for (int i = 0; i < fatSz; i++) { const uint8_t* p = sector(start + rsv + i); if (!p) return false; std::memcpy(&fat[(size_t)i * 512], p, 512); }
    auto next = [&](int c) { size_t o = (size_t)c * 3 / 2; if (o + 1 >= fat.size()) return 0xFFF;
                             int v = fat[o] | fat[o + 1] << 8; return (c & 1) ? v >> 4 : v & 0xFFF; };
    uint32_t rootStart = start + rsv + nfat * fatSz, dataStart = rootStart + (uint32_t)(rootEnt * 32 + 511) / 512;
    for (int e = 0; e < rootEnt; e++) {
        const uint8_t* d = sector(rootStart + e * 32 / 512);
        if (!d) break;
        d += (e * 32) % 512;
        if (d[0] == 0) break;
        if (d[0] == 0xE5 || (d[11] & 0x18)) continue;      // deleted, volume label, directory
        std::string base((const char*)d, 8), ext((const char*)d + 8, 3);
        while (!base.empty() && base.back() == ' ') base.pop_back();
        while (!ext.empty() && ext.back() == ' ') ext.pop_back();
        File f; f.name83 = ext.empty() ? base : base + "." + ext;
        uint32_t size = d[28] | d[29] << 8 | d[30] << 16 | (uint32_t)d[31] << 24;
        int c = d[26] | d[27] << 8, guard = 0;
        while (f.data.size() < size && c >= 2 && c < 0xFF0 && guard++ < 4096) {
            for (int s = 0; s < spc && f.data.size() < size; s++) {
                const uint8_t* p = sector(dataStart + (uint32_t)(c - 2) * spc + s);
                if (!p) break;
                size_t n = std::min<size_t>(512, size - f.data.size());
                f.data.insert(f.data.end(), p, p + n);
            }
            c = next(c);
        }
        out.push_back(std::move(f));
    }
    return true;
}

} // namespace pc2
