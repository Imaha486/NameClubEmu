// PrintClubEmu2 - camera picture adjustment (portable)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "camera_look.h"
#include <algorithm>

namespace pc2 {

void areaScale(const uint32_t* src, int sw, int cx, int cy, int cw, int ch,
               std::vector<uint32_t>& dst, int dw, int dh)
{
    dst.resize((size_t)dw * dh);
    for (int y = 0; y < dh; y++) {
        int y0 = cy + (int)((long long)y * ch / dh), y1 = cy + (int)((long long)(y + 1) * ch / dh);
        if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < dw; x++) {
            int x0 = cx + (int)((long long)x * cw / dw), x1 = cx + (int)((long long)(x + 1) * cw / dw);
            if (x1 <= x0) x1 = x0 + 1;
            uint32_t r = 0, g = 0, b = 0, n = 0;
            for (int sy = y0; sy < y1; sy++) {
                const uint32_t* row = src + (size_t)sy * sw;
                for (int sx = x0; sx < x1; sx++) {
                    uint32_t p = row[sx];
                    r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255; n++;
                }
            }
            if (!n) n = 1;
            dst[(size_t)y * dw + x] = (r / n) << 16 | (g / n) << 8 | (b / n);
        }
    }
}

void CameraProcessor::process(const uint32_t* src, int w, int h, const CameraTune& t,
                              std::vector<uint32_t>& out, int& ow, int& oh)
{
    // 1. 4:3 crop and the working size
    int cw = w, ch = h, cx = 0, cy = 0;
    if ((long long)w * 3 > (long long)h * 4) { cw = h * 4 / 3; cx = (w - cw) / 2; }
    else if ((long long)w * 3 < (long long)h * 4) { ch = w * 3 / 4; cy = (h - ch) / 2; }
    int tw = cw, th = ch;
    if (tw > 640) { tw = 640; th = 480; }
    if (t.softW > 0 && t.softH > 0 && t.softW < tw) { tw = t.softW; th = t.softH; }
    if (t.ccd && tw > 320) {
        // the look works on the cabinet's own field: with a soft size set the
        // picture keeps that size, otherwise QVGA
        if (!(t.softW > 0 && t.softH > 0)) { tw = 320; th = 240; }
    }
    if (tw == cw && th == ch && cx == 0 && cy == 0) out.assign(src, src + (size_t)w * h);
    else areaScale(src, w, cx, cy, cw, ch, out, tw, th);
    ow = tw; oh = th;

    // 2. vertical flip
    if (t.flipV)
        for (int y = 0; y < oh / 2; y++)
            std::swap_ranges(out.begin() + (size_t)y * ow, out.begin() + (size_t)(y + 1) * ow, out.begin() + (size_t)(oh - 1 - y) * ow);

    // 3. colour balance, contrast, brightness, saturation
    if (t.brightness || t.contrast || t.saturation || t.gainR != 100 || t.gainG != 100 || t.gainB != 100) {
        const float con = 1.0f + t.contrast / 100.0f, sat = 1.0f + t.saturation / 100.0f;
        const float gr = t.gainR / 100.0f, gg = t.gainG / 100.0f, gb = t.gainB / 100.0f;
        const float bri = (float)t.brightness;
        for (auto& p : out) {
            float c[3] = { (float)((p >> 16) & 255) * gr, (float)((p >> 8) & 255) * gg, (float)(p & 255) * gb };
            for (float& v : c) v = (v - 128.0f) * con + 128.0f + bri;
            if (t.saturation) {
                float l = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
                for (float& v : c) v = l + (v - l) * sat;
            }
            uint32_t o = 0;
            for (int i = 0; i < 3; i++) o = o << 8 | (uint32_t)std::clamp((int)(c[i] + 0.5f), 0, 255);
            p = o;
        }
    }

    // 4. analogue CCD look (same algorithm as PrintClubEmu)
    if (!t.ccd) return;
    const size_t n = (size_t)ow * oh;
    y_.resize(n); cb_.resize(n); cr_.resize(n);
    for (size_t i = 0; i < n; i++) {
        float r = (float)((out[i] >> 16) & 255), g = (float)((out[i] >> 8) & 255), b = (float)(out[i] & 255);
        y_[i] = 0.299f * r + 0.587f * g + 0.114f * b;
        cb_[i] = -0.168736f * r - 0.331264f * g + 0.5f * b;
        cr_[i] = 0.5f * r - 0.418688f * g - 0.081312f * b;
    }
    const int bleedPx = 1 + (t.ccdBleed * 7) / 100;            // chroma bandwidth: horizontal box blur
    if (bleedPx > 1) {
        std::vector<float> tb((size_t)ow), tr((size_t)ow);
        for (int y = 0; y < oh; y++) {
            float* cb = &cb_[(size_t)y * ow]; float* cr = &cr_[(size_t)y * ow];
            for (int x = 0; x < ow; x++) {
                float sb = 0, sr = 0; int cnt = 0;
                for (int k = -bleedPx; k <= bleedPx; k++) {
                    int sx = x + k; if (sx < 0 || sx >= ow) continue;
                    sb += cb[sx]; sr += cr[sx]; cnt++;
                }
                tb[(size_t)x] = sb / cnt; tr[(size_t)x] = sr / cnt;
            }
            std::copy(tb.begin(), tb.end(), cb); std::copy(tr.begin(), tr.end(), cr);
        }
    }
    const float soft = t.ccdStrength / 100.0f;                  // luminance band limit
    if (soft > 0) {
        std::vector<float> line((size_t)ow);
        const float a = 0.25f * soft;
        for (int y = 0; y < oh; y++) {
            float* row = &y_[(size_t)y * ow];
            for (int x = 0; x < ow; x++) {
                float l = row[x > 0 ? x - 1 : 0], r = row[x < ow - 1 ? x + 1 : ow - 1];
                line[(size_t)x] = l * a + row[x] * (1.0f - 2.0f * a) + r * a;
            }
            std::copy(line.begin(), line.end(), row);
        }
        const float v = 0.18f * soft;
        for (int y = oh - 1; y > 0; y--) {
            float* row = &y_[(size_t)y * ow]; const float* prev = &y_[(size_t)(y - 1) * ow];
            for (int x = 0; x < ow; x++) row[x] = row[x] * (1.0f - v) + prev[x] * v;
        }
    }
    const float noiseAmp = t.ccdNoise * 0.22f, scan = t.ccdScanlines / 100.0f * 0.25f;
    for (int y = 0; y < oh; y++) {
        const float lineGain = (y & 1) ? 1.0f - scan : 1.0f;
        float* yr = &y_[(size_t)y * ow]; float* cb = &cb_[(size_t)y * ow]; float* cr = &cr_[(size_t)y * ow];
        for (int x = 0; x < ow; x++) {
            if (noiseAmp > 0) {
                seed_ = seed_ * 1664525u + 1013904223u; float r1 = ((seed_ >> 16) & 0xFF) / 255.0f - 0.5f;
                seed_ = seed_ * 1664525u + 1013904223u; float r2 = ((seed_ >> 16) & 0xFF) / 255.0f - 0.5f;
                yr[x] += r1 * noiseAmp; cb[x] += r2 * noiseAmp * 0.5f; cr[x] -= r2 * noiseAmp * 0.5f;
            }
            yr[x] *= lineGain;
        }
    }
    for (size_t i = 0; i < n; i++) {
        float Y = y_[i], Cb = cb_[i], Cr = cr_[i];
        int r = (int)(Y + 1.402f * Cr), g = (int)(Y - 0.344136f * Cb - 0.714136f * Cr), b = (int)(Y + 1.772f * Cb);
        out[i] = (uint32_t)std::clamp(r, 0, 255) << 16 | (uint32_t)std::clamp(g, 0, 255) << 8 | (uint32_t)std::clamp(b, 0, 255);
    }
}

} // namespace pc2
