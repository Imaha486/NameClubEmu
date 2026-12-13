// PrintClubEmu2 - sticker sheet layout (portable)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// The cabinet's video printer divided the picture it was sent into a sheet of
// stickers; the game itself only says "print". The geometry is that of the
// Sony YP-1201 used by PrintClubEmu (the Print Club 2 service menu offers the
// YP-1201, YP-2301 and CP-710): A6 media (140 x 100 mm) carrying a 720 x 472
// pixel image at 150 dpi, i.e. 121.92 x 79.93 mm centred on the sheet, divided
// into 1, 2, 4 or 16 pictures. The sheet is drawn here as a bitmap so the same
// code serves the saved image, the Windows printer and the tests.
#pragma once
#include <cstdint>
#include <vector>

namespace pc2 {

struct SheetLayout {
    static constexpr double kSheetW = 140.0, kSheetH = 100.0;
    static constexpr double kImageW = 720.0 / 150.0 * 25.4;   // 121.92
    static constexpr double kImageH = 472.0 / 150.0 * 25.4;   //  79.93

    bool tiled = true;                 // false: one picture fitted to the page
    double sheetW = kSheetW, sheetH = kSheetH;
    int cols = 4, rows = 4;
    int split = 16;                    // 1, 2, 4 or 16
    bool splitWide = false;            // 2 pictures side by side instead of stacked
    double marginL = (kSheetW - kImageW) / 2, marginR = (kSheetW - kImageW) / 2;
    double marginT = (kSheetH - kImageH) / 2, marginB = (kSheetH - kImageH) / 2;
    double gapX = 0, gapY = 0;
    double offsetX = 0, offsetY = 0;   // printer-only position correction (+right, +down)
    // Crop: fill the cell, cutting the picture; Whole: the picture inside the cell
    // with white around; Stretch: pulled to the cell's shape; Packed: pictures
    // of the chosen shape set side by side (no cutting, no white between them),
    // the grid centred in the printing area - how the prints looked
    enum Fit { Crop = 0, Whole = 1, Stretch = 2, Packed = 3 };
    int fit = Packed;
    double sourceAspect = 4.0 / 3.0;   // shape of the picture on the monitor
    // printed width relative to a true 4:3 picture, in percent. Print Club
    // prints came out slightly tall (people look slimmer), so the default is 95.
    int aspectPercent = 95;
    double printAspect() const { return sourceAspect * aspectPercent / 100.0; }
    bool guides = false;               // thin outline around each picture

    // loads one of the printer's division modes (margins and gaps back to the printer's)
    void applySplit(int s, bool wide);
    // Name Club: 91 x 55 mm name cards. n = 1: one card (sheet = the card),
    // 6: two columns of three, as the cabinet gave six cards, 10: the Japanese
    // standard A4 sheet of ten (2 x 5, 14 mm left/right and 11 mm top/bottom).
    // The card picture (aspect = width / height) is put whole inside each card.
    static constexpr double kCardW = 91.0, kCardH = 55.0;
    void applyCards(int n, double aspect);
    int cards = 0;                     // 0 = not a card layout
    // picture size the margins and gaps leave; false if under 1 mm
    bool cellSize(double& cw, double& ch) const;
};

// The whole sheet as a 0x00RRGGBB bitmap at pxPerMm, white background. The
// shift (mm) moves every picture, for the printer position correction.
void renderSheet(const uint32_t* pic, int pw, int ph, const SheetLayout& L, double pxPerMm,
                 std::vector<uint32_t>& out, int& ow, int& oh, double shiftX = 0, double shiftY = 0);

// Turns a bitmap clockwise by 0, 90, 180 or 270 degrees.
void rotatePicture(const std::vector<uint32_t>& in, int w, int h, int deg,
                   std::vector<uint32_t>& out, int& ow, int& oh);

// Scales the rectangle (rx, ry, rw, rh) of a picture into a dw x dh block of
// dst (row stride `stride`): area average when shrinking, bilinear when enlarging.
void resampleInto(const uint32_t* src, int sw, int sh, double rx, double ry, double rw, double rh,
                  uint32_t* dst, int stride, int dw, int dh);

} // namespace pc2
