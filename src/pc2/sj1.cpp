// PrintClubEmu2 - SJ1 photo files (Sega Digio SJ-1 digital camera)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "sj1.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace pc2 {

// ---------------------------------------------------------------------------
// picture fitting
// ---------------------------------------------------------------------------
void fitPicture(const uint32_t* src, int w, int h, std::vector<uint32_t>& out)
{
    const int W = 320, H = 240;
    out.assign((size_t)W * H, 0);
    if (!src || w <= 0 || h <= 0) return;
    // centre crop to 4:3
    double cx = 0, cy = 0, cw = w, ch = h;
    if ((double)w * 3 > (double)h * 4) { cw = h * 4.0 / 3.0; cx = (w - cw) / 2; }
    else { ch = w * 3.0 / 4.0; cy = (h - ch) / 2; }
    double sx = cw / W, sy = ch / H;
    for (int y = 0; y < H; y++) {
        double y0 = cy + y * sy, y1 = y0 + sy;
        for (int x = 0; x < W; x++) {
            double x0 = cx + x * sx, x1 = x0 + sx;
            double acc[3] = {}, wsum = 0;
            if (sx <= 1.0 && sy <= 1.0) {                  // enlarging: bilinear
                double fx = (x + 0.5) * sx + cx - 0.5, fy = (y + 0.5) * sy + cy - 0.5;
                int ix = (int)std::floor(fx), iy = (int)std::floor(fy);
                double ax = fx - ix, ay = fy - iy;
                for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {
                    int px = std::clamp(ix + i, 0, w - 1), py = std::clamp(iy + j, 0, h - 1);
                    double wt = (i ? ax : 1 - ax) * (j ? ay : 1 - ay);
                    uint32_t p = src[(size_t)py * w + px];
                    acc[0] += wt * ((p >> 16) & 255); acc[1] += wt * ((p >> 8) & 255); acc[2] += wt * (p & 255);
                    wsum += wt;
                }
            } else {                                        // shrinking: area average
                for (int py = (int)y0; py < (int)std::ceil(y1) && py < h; py++) {
                    double wy = std::min(y1, py + 1.0) - std::max(y0, (double)py);
                    if (wy <= 0) continue;
                    for (int px = (int)x0; px < (int)std::ceil(x1) && px < w; px++) {
                        double wx = std::min(x1, px + 1.0) - std::max(x0, (double)px);
                        if (wx <= 0) continue;
                        uint32_t p = src[(size_t)py * w + px];
                        double wt = wx * wy;
                        acc[0] += wt * ((p >> 16) & 255); acc[1] += wt * ((p >> 8) & 255); acc[2] += wt * (p & 255);
                        wsum += wt;
                    }
                }
            }
            if (wsum <= 0) continue;
            int r = (int)std::lround(acc[0] / wsum), g = (int)std::lround(acc[1] / wsum), b = (int)std::lround(acc[2] / wsum);
            out[(size_t)y * W + x] = (uint32_t)(std::clamp(r, 0, 255) << 16 | std::clamp(g, 0, 255) << 8 | std::clamp(b, 0, 255));
        }
    }
}

// ---------------------------------------------------------------------------
// baseline JPEG encoder
// ---------------------------------------------------------------------------
namespace {

const uint8_t kZigzag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };

// ITU T.81 Annex K example tables
const uint8_t kQLum[64] = {
    16, 11, 10, 16, 24, 40, 51, 61,  12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56,  14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68,109,103, 77,  24, 35, 55, 64, 81,104,113, 92,
    49, 64, 78, 87,103,121,120,101,  72, 92, 95, 98,112,100,103, 99 };
const uint8_t kQChr[64] = {
    17, 18, 24, 47, 99, 99, 99, 99,  18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,  47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,  99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,  99, 99, 99, 99, 99, 99, 99, 99 };

const uint8_t kDcLumBits[16] = { 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 };
const uint8_t kDcChrBits[16] = { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0 };
const uint8_t kDcVals[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
const uint8_t kAcLumBits[16] = { 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d };
const uint8_t kAcLumVals[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
    0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
    0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
    0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
    0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
    0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa };
const uint8_t kAcChrBits[16] = { 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77 };
const uint8_t kAcChrVals[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71,
    0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0,
    0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26,
    0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
    0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
    0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
    0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5,
    0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
    0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa };

struct Huff { uint16_t code[256]; uint8_t len[256]; };

void buildHuff(const uint8_t bits[16], const uint8_t* vals, Huff& h)
{
    std::memset(&h, 0, sizeof h);
    int code = 0, k = 0;
    for (int l = 1; l <= 16; l++) {
        for (int i = 0; i < bits[l - 1]; i++, k++) { h.code[vals[k]] = (uint16_t)code; h.len[vals[k]] = (uint8_t)l; code++; }
        code <<= 1;
    }
}

struct BitWriter {
    std::vector<uint8_t>& out;
    uint32_t acc = 0; int n = 0;
    explicit BitWriter(std::vector<uint8_t>& o) : out(o) {}
    void put(uint32_t bits, int len)
    {
        for (int i = len - 1; i >= 0; i--) {
            acc = (acc << 1) | ((bits >> i) & 1);
            if (++n == 8) { out.push_back((uint8_t)acc); if (acc == 0xFF) out.push_back(0); acc = 0; n = 0; }
        }
    }
    void flush() { while (n) put(1, 1); }      // pad with 1 bits
};

// 2-D forward DCT of one 8x8 block (level shifted), straightforward separable form
void fdct(const float in[64], float out[64])
{
    static float c[8][8];
    static bool init = false;
    if (!init) {
        for (int u = 0; u < 8; u++)
            for (int x = 0; x < 8; x++)
                c[u][x] = (float)((u == 0 ? std::sqrt(0.125) : 0.5) * std::cos((2 * x + 1) * u * 3.14159265358979323846 / 16));
        init = true;
    }
    float tmp[64];
    for (int y = 0; y < 8; y++)
        for (int u = 0; u < 8; u++) {
            float s = 0; for (int x = 0; x < 8; x++) s += c[u][x] * in[y * 8 + x];
            tmp[y * 8 + u] = s;
        }
    for (int u = 0; u < 8; u++)
        for (int v = 0; v < 8; v++) {
            float s = 0; for (int y = 0; y < 8; y++) s += c[v][y] * tmp[y * 8 + u];
            out[v * 8 + u] = s;
        }
}

int category(int v) { v = v < 0 ? -v : v; int n = 0; while (v) { n++; v >>= 1; } return n; }

void encodeBlock(BitWriter& bw, const float blk[64], const uint8_t q[64], int& prevDc, const Huff& dc, const Huff& ac)
{
    float f[64];
    fdct(blk, f);
    int z[64];
    for (int i = 0; i < 64; i++) z[i] = (int)std::lround(f[kZigzag[i]] / q[kZigzag[i]]);
    int diff = z[0] - prevDc; prevDc = z[0];
    int c = category(diff);
    bw.put(dc.code[c], dc.len[c]);
    if (c) bw.put((uint32_t)(diff < 0 ? diff + (1 << c) - 1 : diff), c);
    int run = 0;
    for (int i = 1; i < 64; i++) {
        if (z[i] == 0) { run++; continue; }
        while (run > 15) { bw.put(ac.code[0xF0], ac.len[0xF0]); run -= 16; }
        int cat = category(z[i]);
        int sym = run << 4 | cat;
        bw.put(ac.code[sym], ac.len[sym]);
        bw.put((uint32_t)(z[i] < 0 ? z[i] + (1 << cat) - 1 : z[i]), cat);
        run = 0;
    }
    if (run) bw.put(ac.code[0x00], ac.len[0x00]);
}

} // namespace

std::vector<uint8_t> encodeJpeg(const uint32_t* rgb, int w, int h, int quality)
{
    quality = std::clamp(quality, 1, 100);
    int scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
    uint8_t ql[64], qc[64];
    for (int i = 0; i < 64; i++) {
        ql[i] = (uint8_t)std::clamp((kQLum[i] * scale + 50) / 100, 1, 255);
        qc[i] = (uint8_t)std::clamp((kQChr[i] * scale + 50) / 100, 1, 255);
    }
    Huff dcL, dcC, acL, acC;
    buildHuff(kDcLumBits, kDcVals, dcL); buildHuff(kDcChrBits, kDcVals, dcC);
    buildHuff(kAcLumBits, kAcLumVals, acL); buildHuff(kAcChrBits, kAcChrVals, acC);

    std::vector<uint8_t> o;
    auto w16 = [&](int v) { o.push_back((uint8_t)(v >> 8)); o.push_back((uint8_t)v); };
    auto marker = [&](int m) { o.push_back(0xFF); o.push_back((uint8_t)m); };
    marker(0xD8);                                                     // SOI
    marker(0xE0); w16(16); o.insert(o.end(), { 'J', 'F', 'I', 'F', 0, 1, 1, 0 }); w16(1); w16(1); o.push_back(0); o.push_back(0);
    marker(0xDB); w16(2 + 65 * 2);                                    // DQT
    o.push_back(0); for (int i = 0; i < 64; i++) o.push_back(ql[kZigzag[i]]);
    o.push_back(1); for (int i = 0; i < 64; i++) o.push_back(qc[kZigzag[i]]);
    marker(0xC0); w16(17); o.push_back(8); w16(h); w16(w); o.push_back(3);   // SOF0
    o.insert(o.end(), { 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1 });          // Y 2x2, Cb/Cr 1x1
    auto dht = [&](int cls, const uint8_t bits[16], const uint8_t* vals) {
        int n = 0; for (int i = 0; i < 16; i++) n += bits[i];
        marker(0xC4); w16(2 + 1 + 16 + n); o.push_back((uint8_t)cls);
        o.insert(o.end(), bits, bits + 16); o.insert(o.end(), vals, vals + n);
    };
    dht(0x00, kDcLumBits, kDcVals); dht(0x10, kAcLumBits, kAcLumVals);
    dht(0x01, kDcChrBits, kDcVals); dht(0x11, kAcChrBits, kAcChrVals);
    marker(0xDA); w16(12); o.push_back(3);                            // SOS
    o.insert(o.end(), { 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0 });

    BitWriter bw(o);
    int dcY = 0, dcCb = 0, dcCr = 0;
    auto px = [&](int x, int y) { x = std::clamp(x, 0, w - 1); y = std::clamp(y, 0, h - 1); return rgb[(size_t)y * w + x]; };
    for (int my = 0; my < h; my += 16)
        for (int mx = 0; mx < w; mx += 16) {
            float Y[4][64], Cb[64], Cr[64];
            float cbs[16][16], crs[16][16];
            for (int y = 0; y < 16; y++)
                for (int x = 0; x < 16; x++) {
                    uint32_t p = px(mx + x, my + y);
                    float r = (float)((p >> 16) & 255), g = (float)((p >> 8) & 255), b = (float)(p & 255);
                    float yy = 0.299f * r + 0.587f * g + 0.114f * b;
                    cbs[y][x] = -0.168736f * r - 0.331264f * g + 0.5f * b;
                    crs[y][x] = 0.5f * r - 0.418688f * g - 0.081312f * b;
                    Y[(y / 8) * 2 + x / 8][(y % 8) * 8 + x % 8] = yy - 128.0f;
                }
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++) {
                    Cb[y * 8 + x] = (cbs[2 * y][2 * x] + cbs[2 * y][2 * x + 1] + cbs[2 * y + 1][2 * x] + cbs[2 * y + 1][2 * x + 1]) * 0.25f;
                    Cr[y * 8 + x] = (crs[2 * y][2 * x] + crs[2 * y][2 * x + 1] + crs[2 * y + 1][2 * x] + crs[2 * y + 1][2 * x + 1]) * 0.25f;
                }
            for (int i = 0; i < 4; i++) encodeBlock(bw, Y[i], ql, dcY, dcL, acL);
            encodeBlock(bw, Cb, qc, dcCb, dcC, acC);
            encodeBlock(bw, Cr, qc, dcCr, dcC, acC);
        }
    bw.flush();
    marker(0xD9);                                                     // EOI
    return o;
}

// ---------------------------------------------------------------------------
// SJ1
// ---------------------------------------------------------------------------
std::vector<uint8_t> makeSj1(const uint32_t* rgb, int quality)
{
    const int W = 320, H = 240;
    std::vector<uint8_t> f(0xA00, 0);
    std::memcpy(&f[0], "SJPX", 4);
    f[4] = 1; f[5] = 0;
    f[0x30] = W >> 8; f[0x31] = W & 255; f[0x32] = H >> 8; f[0x33] = H & 255;
    f[0x41] = 1;                          // already a finished picture: no brightness correction
    // thumbnail 32 x 24 (area average of 10 x 10 pixels), rows 4..27 of a 32 x 32 grid
    for (int ty = 0; ty < 24; ty++)
        for (int tx = 0; tx < 32; tx++) {
            int r = 0, g = 0, b = 0;
            for (int y = 0; y < 10; y++)
                for (int x = 0; x < 10; x++) {
                    uint32_t p = rgb[(size_t)(ty * 10 + y) * W + tx * 10 + x];
                    r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255;
                }
            r = (r + 50) / 100; g = (g + 50) / 100; b = (b + 50) / 100;
            uint16_t v = (uint16_t)((b >> 3) << 10 | (g >> 3) << 5 | (r >> 3));
            size_t o = 0x200 + ((size_t)(ty + 4) * 32 + tx) * 2;
            f[o] = (uint8_t)(v >> 8); f[o + 1] = (uint8_t)v;
        }
    std::vector<uint8_t> j = encodeJpeg(rgb, W, H, quality);
    uint32_t off = 0xA00, len = (uint32_t)j.size();
    for (int i = 0; i < 4; i++) { f[0x38 + i] = (uint8_t)(off >> (24 - 8 * i)); f[0x3C + i] = (uint8_t)(len >> (24 - 8 * i)); }
    f.insert(f.end(), j.begin(), j.end());
    return f;
}

std::vector<uint8_t> sj1Jpeg(const std::vector<uint8_t>& f)
{
    if (f.size() < 0x40 || std::memcmp(&f[0], "SJPX", 4) != 0) return {};
    uint32_t off = (uint32_t)f[0x38] << 24 | f[0x39] << 16 | f[0x3A] << 8 | f[0x3B];
    uint32_t len = (uint32_t)f[0x3C] << 24 | f[0x3D] << 16 | f[0x3E] << 8 | f[0x3F];
    if (off < f.size() && off + 2 <= f.size() && f[off] == 0xFF && f[off + 1] == 0xD8) {
        if (len == 0 || off + len > f.size()) len = (uint32_t)(f.size() - off);
        return std::vector<uint8_t>(f.begin() + off, f.begin() + off + len);
    }
    // otherwise: the first FF D8 in the file, as the game does
    for (size_t i = 0x200; i + 1 < f.size(); i++)
        if (f[i] == 0xFF && f[i + 1] == 0xD8) return std::vector<uint8_t>(f.begin() + i, f.end());
    return {};
}

} // namespace pc2
