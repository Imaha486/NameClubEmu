// PrintClubEmu2 - minimal ZIP archive reader (stored and deflate entries)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Written from the published format descriptions: PKWARE APPNOTE.TXT for the
// archive structure and RFC 1951 for the DEFLATE bit stream.
#include "zip.h"
#include "fileio.h"
#include <algorithm>
#include <cstring>

namespace pc2 {

// ---------------------------------------------------------------------------
// DEFLATE decoder
// ---------------------------------------------------------------------------
namespace {

class BitReader {
public:
    BitReader(const uint8_t* p, size_t n) : p_(p), n_(n) {}
    // make at least 'need' (<= 25) bits available; past the end zeros are fed
    void fill(int need)
    {
        while (cnt_ < need) {
            uint32_t b = 0;
            if (pos_ < n_) b = p_[pos_]; else over_++;
            pos_++;
            acc_ |= b << cnt_;
            cnt_ += 8;
        }
    }
    uint32_t peek(int n) { fill(n); return acc_ & ((1u << n) - 1); }
    void drop(int n) { acc_ >>= n; cnt_ -= n; }
    uint32_t get(int n) { if (n == 0) return 0; uint32_t v = peek(n); drop(n); return v; }
    void alignByte() { drop(cnt_ & 7); }
    // whole bytes for stored blocks (the bit buffer is byte aligned here)
    bool copyBytes(uint8_t* dst, size_t len)
    {
        while (len && cnt_ >= 8) { *dst++ = (uint8_t)acc_; drop(8); len--; }
        if (len > n_ - std::min(pos_, n_)) return false;
        std::memcpy(dst, p_ + pos_, len);
        pos_ += len;
        return true;
    }
    bool overrun() const { return over_ > 4; }    // a little look-ahead past the end is normal

private:
    const uint8_t* p_;
    size_t n_;
    size_t pos_ = 0;
    uint32_t acc_ = 0;
    int cnt_ = 0;
    int over_ = 0;
};

// Canonical Huffman code. Codes up to kFastBits long are resolved with one
// table look-up; longer ones are walked one length at a time.
class Huffman {
public:
    static const int kFastBits = 9;
    static const int kMaxBits = 15;

    bool build(const uint8_t* lens, int n)
    {
        int perLen[kMaxBits + 1] = {};
        for (int i = 0; i < n; i++) perLen[lens[i]]++;
        perLen[0] = 0;
        // reject codes with more leaves than a binary tree can hold
        int room = 1;
        for (int l = 1; l <= kMaxBits; l++) {
            room = room * 2 - perLen[l];
            if (room < 0) return false;
        }
        // symbols ordered by (length, value) = order of their canonical codes
        int start[kMaxBits + 2] = {};
        for (int l = 1; l <= kMaxBits; l++) start[l + 1] = start[l] + perLen[l];
        for (int i = 0; i < n; i++) if (lens[i]) sorted_[start[lens[i]]++] = (uint16_t)i;
        // first code value and first sorted index of every length
        int code = 0, index = 0;
        for (int l = 1; l <= kMaxBits; l++) {
            firstCode_[l] = code;
            firstIndex_[l] = index;
            count_[l] = perLen[l];
            code = (code + perLen[l]) << 1;
            index += perLen[l];
        }
        // fast table: index = next kFastBits stream bits (first code bit in bit 0)
        std::memset(fast_, 0, sizeof fast_);
        for (int l = 1; l <= kFastBits; l++) {
            for (int k = 0; k < count_[l]; k++) {
                uint32_t c = (uint32_t)(firstCode_[l] + k);
                uint32_t rev = 0;
                for (int b = 0; b < l; b++) rev |= ((c >> b) & 1) << (l - 1 - b);
                uint16_t entry = (uint16_t)(sorted_[firstIndex_[l] + k] | (l << 12));
                for (uint32_t x = rev; x < (1u << kFastBits); x += 1u << l) fast_[x] = entry;
            }
        }
        return true;
    }

    int decode(BitReader& br) const
    {
        uint32_t bits = br.peek(kMaxBits);
        uint16_t e = fast_[bits & ((1u << kFastBits) - 1)];
        if (e) { br.drop(e >> 12); return e & 0xFFF; }
        int code = 0;
        for (int l = 1; l <= kMaxBits; l++) {
            code = (code << 1) | (int)((bits >> (l - 1)) & 1);
            int d = code - firstCode_[l];
            if (d >= 0 && d < count_[l]) {
                br.drop(l);
                return sorted_[firstIndex_[l] + d];
            }
        }
        return -1;
    }

private:
    uint16_t fast_[1 << kFastBits];
    uint16_t sorted_[288];
    int firstCode_[kMaxBits + 1] = {};
    int firstIndex_[kMaxBits + 1] = {};
    int count_[kMaxBits + 1] = {};
};

struct LengthTables {
    uint16_t lenBase[29]; uint8_t lenExtra[29];
    uint16_t distBase[30]; uint8_t distExtra[30];
    LengthTables()
    {
        // length codes 257..284: four codes per extra-bit count after the first eight
        int base = 3;
        for (int i = 0; i < 28; i++) {
            int extra = i < 8 ? 0 : i / 4 - 1;
            lenBase[i] = (uint16_t)base; lenExtra[i] = (uint8_t)extra;
            base += 1 << extra;
        }
        lenBase[28] = 258; lenExtra[28] = 0;
        // distance codes: two codes per extra-bit count after the first four
        base = 1;
        for (int i = 0; i < 30; i++) {
            int extra = i < 4 ? 0 : i / 2 - 1;
            distBase[i] = (uint16_t)base; distExtra[i] = (uint8_t)extra;
            base += 1 << extra;
        }
    }
};

} // namespace

bool inflateRaw(const uint8_t* in, size_t inLen, uint8_t* out, size_t outLen)
{
    static const LengthTables T;
    static const uint8_t kCodeLenOrder[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    BitReader br(in, inLen);
    Huffman lit, dist;
    size_t o = 0;
    bool last = false;
    while (!last) {
        last = br.get(1) != 0;
        int type = (int)br.get(2);
        if (type == 0) {                                   // stored
            br.alignByte();
            uint32_t len = br.get(16), nlen = br.get(16);
            if ((len ^ 0xFFFF) != nlen || o + len > outLen) return false;
            if (!br.copyBytes(out + o, len)) return false;
            o += len;
            continue;
        }
        if (type == 1) {                                   // fixed codes
            uint8_t l[288];
            for (int i = 0; i < 288; i++) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            uint8_t d[30];
            std::memset(d, 5, sizeof d);
            lit.build(l, 288); dist.build(d, 30);
        } else if (type == 2) {                            // dynamic codes
            int nLit = (int)br.get(5) + 257, nDist = (int)br.get(5) + 1, nCl = (int)br.get(4) + 4;
            if (nLit > 286 || nDist > 30) return false;
            uint8_t cl[19] = {};
            for (int i = 0; i < nCl; i++) cl[kCodeLenOrder[i]] = (uint8_t)br.get(3);
            Huffman clh;
            if (!clh.build(cl, 19)) return false;
            uint8_t lens[286 + 30] = {};
            int i = 0;
            while (i < nLit + nDist) {
                int s = clh.decode(br);
                if (s < 0) return false;
                if (s < 16) { lens[i++] = (uint8_t)s; continue; }
                int rep, v = 0;
                if (s == 16) { if (i == 0) return false; v = lens[i - 1]; rep = 3 + (int)br.get(2); }
                else if (s == 17) rep = 3 + (int)br.get(3);
                else rep = 11 + (int)br.get(7);
                if (i + rep > nLit + nDist) return false;
                while (rep--) lens[i++] = (uint8_t)v;
            }
            if (lens[256] == 0) return false;              // no end-of-block code
            if (!lit.build(lens, nLit) || !dist.build(lens + nLit, nDist)) return false;
        } else {
            return false;
        }
        for (;;) {
            int s = lit.decode(br);
            if (s < 0 || br.overrun()) return false;
            if (s < 256) {
                if (o >= outLen) return false;
                out[o++] = (uint8_t)s;
                continue;
            }
            if (s == 256) break;
            s -= 257;
            if (s >= 29) return false;
            size_t len = T.lenBase[s] + br.get(T.lenExtra[s]);
            int ds = dist.decode(br);
            if (ds < 0 || ds >= 30) return false;
            size_t back = T.distBase[ds] + br.get(T.distExtra[ds]);
            if (back > o || o + len > outLen) return false;
            uint8_t* dst = out + o;
            const uint8_t* src = dst - back;
            for (size_t k = 0; k < len; k++) dst[k] = src[k];     // overlapping copies repeat the pattern
            o += len;
        }
    }
    return o == outLen && !br.overrun();
}

// ---------------------------------------------------------------------------
// archive structure
// ---------------------------------------------------------------------------
static uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

ZipReader::~ZipReader() { close(); }

void ZipReader::close()
{
    if (f_) std::fclose(f_);
    f_ = nullptr;
    entries_.clear();
    path_.clear();
}

bool ZipReader::open(const std::string& path)
{
    close();
    f_ = openUtf8(path, "rb");
    if (!f_) return false;
    path_ = path;
    // the end-of-central-directory record sits in the last 22..65557 bytes
    std::fseek(f_, 0, SEEK_END);
    long fileLen = std::ftell(f_);
    if (fileLen < 22) { close(); return false; }
    long tailLen = fileLen < 65557 ? fileLen : 65557;
    std::vector<uint8_t> tail((size_t)tailLen);
    std::fseek(f_, fileLen - tailLen, SEEK_SET);
    if (std::fread(tail.data(), 1, tail.size(), f_) != tail.size()) { close(); return false; }
    long eocd = -1;
    for (long i = tailLen - 22; i >= 0; i--)
        if (le32(&tail[(size_t)i]) == 0x06054B50) { eocd = i; break; }
    if (eocd < 0) { close(); return false; }
    const uint8_t* e = &tail[(size_t)eocd];
    uint32_t count = le16(e + 10), dirSize = le32(e + 12), dirOfs = le32(e + 16);
    if ((long)dirOfs + (long)dirSize > fileLen) { close(); return false; }
    std::vector<uint8_t> dir(dirSize);
    std::fseek(f_, (long)dirOfs, SEEK_SET);
    if (dirSize && std::fread(dir.data(), 1, dirSize, f_) != dirSize) { close(); return false; }
    size_t p = 0;
    for (uint32_t i = 0; i < count && p + 46 <= dir.size(); i++) {
        const uint8_t* h = &dir[p];
        if (le32(h) != 0x02014B50) break;
        size_t nameLen = le16(h + 28), extraLen = le16(h + 30), commentLen = le16(h + 32);
        if (p + 46 + nameLen > dir.size()) break;
        ZipEntry z;
        z.flags = le16(h + 8);
        z.method = le16(h + 10);
        z.crc = le32(h + 16);
        z.packedSize = le32(h + 20);
        z.size = le32(h + 24);
        z.headerOffset = le32(h + 42);
        std::string full((const char*)h + 46, nameLen);
        size_t slash = full.find_last_of("/\\");
        z.name = slash == std::string::npos ? full : full.substr(slash + 1);
        p += 46 + nameLen + extraLen + commentLen;
        if (z.name.empty()) continue;                      // folder entry
        if (z.size == 0xFFFFFFFFu || z.packedSize == 0xFFFFFFFFu) continue;   // ZIP64: never needed for ROM chips
        entries_.push_back(z);
    }
    return true;
}

bool ZipReader::read(const ZipEntry& e, std::vector<uint8_t>& out, std::string* err)
{
    auto fail = [&](const char* m) { if (err) *err = m; return false; };
    if (!f_) return fail("archive not open");
    if (e.flags & 1) return fail("encrypted entry");
    if (e.method != 0 && e.method != 8) return fail("unsupported compression method");
    uint8_t lh[30];
    std::fseek(f_, (long)e.headerOffset, SEEK_SET);
    if (std::fread(lh, 1, 30, f_) != 30 || le32(lh) != 0x04034B50) return fail("broken local header");
    long dataOfs = (long)e.headerOffset + 30 + le16(lh + 26) + le16(lh + 28);
    std::vector<uint8_t> packed(e.packedSize);
    std::fseek(f_, dataOfs, SEEK_SET);
    if (e.packedSize && std::fread(packed.data(), 1, e.packedSize, f_) != e.packedSize) return fail("truncated archive");
    out.resize(e.size);
    if (e.method == 0) {
        if (e.packedSize != e.size) return fail("size mismatch");
        if (e.size) std::memcpy(out.data(), packed.data(), e.size);
    } else if (!inflateRaw(packed.data(), packed.size(), out.data(), out.size())) {
        return fail("corrupt deflate data");
    }
    if (crc32(out.data(), out.size()) != e.crc) return fail("CRC error");
    return true;
}

} // namespace pc2
