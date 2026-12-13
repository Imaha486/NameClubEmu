// PrintClubEmu2 - sticker sheet layout (portable)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "sheet.h"
#include <algorithm>
#include <cmath>

namespace pc2 {

void SheetLayout::applySplit(int s, bool wide)
{
    switch (s) {
    case 1: cols = 1; rows = 1; break;
    case 2: if (wide) { cols = 2; rows = 1; } else { cols = 1; rows = 2; } break;
    case 4: cols = 2; rows = 2; break;
    default: s = 16; cols = 4; rows = 4; break;
    }
    split = s; splitWide = (s == 2) && wide;
    tiled = true;
    sheetW = kSheetW; sheetH = kSheetH;
    marginL = marginR = (kSheetW - kImageW) / 2;
    marginT = marginB = (kSheetH - kImageH) / 2;
    gapX = gapY = 0;
}

void SheetLayout::applyCards(int n, double aspect)
{
    marginL = marginR = marginT = marginB = 0;
    switch (n) {
    case 1: cols = 1; rows = 1; break;
    case 10: cols = 2; rows = 5; marginL = marginR = 14; marginT = marginB = 11; break;
    default: n = 6; cols = 2; rows = 3; break;
    }
    cards = n;
    tiled = true;
    sheetW = cols * kCardW + marginL + marginR;      // 10: 210 x 297 = A4
    sheetH = rows * kCardH + marginT + marginB;
    gapX = gapY = 0;
    fit = Whole; sourceAspect = aspect; aspectPercent = 100;
}

bool SheetLayout::cellSize(double& cw, double& ch) const
{
    int c = cols < 1 ? 1 : cols, r = rows < 1 ? 1 : rows;
    cw = (sheetW - marginL - marginR - (c - 1) * gapX) / c;
    ch = (sheetH - marginT - marginB - (r - 1) * gapY) / r;
    return cw >= 1.0 && ch >= 1.0;
}

void resampleInto(const uint32_t* src, int sw, int sh, double rx, double ry, double rw, double rh,
                  uint32_t* dst, int stride, int dw, int dh)
{
    if (dw <= 0 || dh <= 0 || rw <= 0 || rh <= 0) return;
    const double sx = rw / dw, sy = rh / dh;
    for (int y = 0; y < dh; y++) {
        double y0 = ry + y * sy, y1 = y0 + sy;
        for (int x = 0; x < dw; x++) {
            double x0 = rx + x * sx, x1 = x0 + sx;
            double acc[3] = {}, wsum = 0;
            if (sx <= 1.0 && sy <= 1.0) {                       // enlarging: bilinear
                double fx = x0 + sx / 2 - 0.5, fy = y0 + sy / 2 - 0.5;
                int ix = (int)std::floor(fx), iy = (int)std::floor(fy);
                double ax = fx - ix, ay = fy - iy;
                for (int j = 0; j < 2; j++)
                    for (int i = 0; i < 2; i++) {
                        int px = std::clamp(ix + i, 0, sw - 1), py = std::clamp(iy + j, 0, sh - 1);
                        double wt = (i ? ax : 1 - ax) * (j ? ay : 1 - ay);
                        uint32_t p = src[(size_t)py * sw + px];
                        acc[0] += wt * ((p >> 16) & 255); acc[1] += wt * ((p >> 8) & 255); acc[2] += wt * (p & 255);
                        wsum += wt;
                    }
            } else {                                            // shrinking: area average
                int ya = std::max(0, (int)std::floor(y0)), yb = std::min(sh, (int)std::ceil(y1));
                int xa = std::max(0, (int)std::floor(x0)), xb = std::min(sw, (int)std::ceil(x1));
                for (int py = ya; py < yb; py++) {
                    double wy = std::min(y1, py + 1.0) - std::max(y0, (double)py);
                    if (wy <= 0) continue;
                    for (int px = xa; px < xb; px++) {
                        double wx = std::min(x1, px + 1.0) - std::max(x0, (double)px);
                        if (wx <= 0) continue;
                        uint32_t p = src[(size_t)py * sw + px];
                        double wt = wx * wy;
                        acc[0] += wt * ((p >> 16) & 255); acc[1] += wt * ((p >> 8) & 255); acc[2] += wt * (p & 255);
                        wsum += wt;
                    }
                }
            }
            if (wsum <= 0) continue;
            uint32_t o = 0;
            for (int c = 0; c < 3; c++) o = o << 8 | (uint32_t)std::clamp((int)std::lround(acc[c] / wsum), 0, 255);
            dst[(size_t)y * stride + x] = o;
        }
    }
}

void renderSheet(const uint32_t* pic, int pw, int ph, const SheetLayout& L, double pxPerMm,
                 std::vector<uint32_t>& out, int& ow, int& oh, double shiftX, double shiftY)
{
    ow = std::max(1, (int)std::lround(L.sheetW * pxPerMm));
    oh = std::max(1, (int)std::lround(L.sheetH * pxPerMm));
    out.assign((size_t)ow * oh, 0xFFFFFF);
    double cw, ch;
    if (!pic || pw <= 0 || ph <= 0 || !L.cellSize(cw, ch)) return;

    // the shape the picture is printed in (Stretch: the cell's own)
    const double asp = L.printAspect();
    // Packed: every picture has that shape, fitted to the cell, and the whole
    // grid is centred in the printing area
    double pw_mm = cw, ph_mm = ch, startX = L.marginL, startY = L.marginT;
    if (L.fit == SheetLayout::Packed) {
        pw_mm = ch * asp; ph_mm = ch;
        if (pw_mm > cw) { pw_mm = cw; ph_mm = cw / asp; }
        double areaW = L.sheetW - L.marginL - L.marginR, areaH = L.sheetH - L.marginT - L.marginB;
        startX += (areaW - (L.cols * pw_mm + (L.cols - 1) * L.gapX)) / 2;
        startY += (areaH - (L.rows * ph_mm + (L.rows - 1) * L.gapY)) / 2;
    }
    // the part of the picture that goes into a cell (in picture pixels)
    double rx = 0, ry = 0, rw = pw, rh = ph;
    if (L.fit == SheetLayout::Crop) {
        // cut so that, printed in the chosen shape, the picture fills the cell
        const double cellAspect = cw / ch;
        if (asp > cellAspect) { rw = pw * cellAspect / asp; rx = (pw - rw) / 2; }
        else if (asp < cellAspect) { rh = ph * asp / cellAspect; ry = (ph - rh) / 2; }
    }
    const int line = std::max(1, (int)std::lround(pxPerMm * 0.1));
    for (int r = 0; r < L.rows; r++)
        for (int c = 0; c < L.cols; c++) {
            double xmm = shiftX + startX + c * (pw_mm + L.gapX), ymm = shiftY + startY + r * (ph_mm + L.gapY);
            int x0 = (int)std::lround(xmm * pxPerMm), y0 = (int)std::lround(ymm * pxPerMm);
            int x1 = (int)std::lround((xmm + pw_mm) * pxPerMm), y1 = (int)std::lround((ymm + ph_mm) * pxPerMm);
            int dx0 = x0, dy0 = y0, dx1 = x1, dy1 = y1;
            if (L.fit == SheetLayout::Whole) {               // keep the shape inside the cell
                double w = x1 - x0, h = y1 - y0, dw = w, dh = w / asp;
                if (dh > h) { dh = h; dw = h * asp; }
                dx0 = x0 + (int)std::lround((w - dw) / 2); dy0 = y0 + (int)std::lround((h - dh) / 2);
                dx1 = dx0 + (int)std::lround(dw); dy1 = dy0 + (int)std::lround(dh);
            }
            // clip to the sheet
            int cx0 = std::max(dx0, 0), cy0 = std::max(dy0, 0), cx1 = std::min(dx1, ow), cy1 = std::min(dy1, oh);
            if (cx1 > cx0 && cy1 > cy0) {
                double fx = rw / (dx1 - dx0), fy = rh / (dy1 - dy0);
                resampleInto(pic, pw, ph, rx + (cx0 - dx0) * fx, ry + (cy0 - dy0) * fy, (cx1 - cx0) * fx, (cy1 - cy0) * fy,
                             &out[(size_t)cy0 * ow + cx0], ow, cx1 - cx0, cy1 - cy0);
            }
            if (L.guides) {
                auto px = [&](int x, int y) { if (x >= 0 && y >= 0 && x < ow && y < oh) out[(size_t)y * ow + x] = 0xA0A0A0; };
                for (int t = 0; t < line; t++) {
                    for (int x = x0; x < x1; x++) { px(x, y0 + t); px(x, y1 - 1 - t); }
                    for (int y = y0; y < y1; y++) { px(x0 + t, y); px(x1 - 1 - t, y); }
                }
            }
        }
}

void rotatePicture(const std::vector<uint32_t>& in, int w, int h, int deg,
                   std::vector<uint32_t>& out, int& ow, int& oh)
{
    int rot = ((deg % 360) + 360) % 360;
    rot = ((rot + 45) / 90 % 4) * 90;
    if (rot == 0) { out = in; ow = w; oh = h; return; }
    bool q = rot == 90 || rot == 270;
    ow = q ? h : w; oh = q ? w : h;
    out.assign((size_t)ow * oh, 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int dx, dy;
            switch (rot) {
            case 90:  dx = h - 1 - y; dy = x; break;
            case 180: dx = w - 1 - x; dy = h - 1 - y; break;
            default:  dx = y; dy = w - 1 - x; break;
            }
            out[(size_t)dy * ow + dx] = in[(size_t)y * w + x];
        }
}

} // namespace pc2
