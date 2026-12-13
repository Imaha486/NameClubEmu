// PrintClubEmu2 - camera picture adjustment (portable)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Turns a webcam frame into the picture the cabinet's camera would have given:
// exposure and colour trims, an optional software reduction, and an optional
// "analogue CCD" look (band-limited luminance, smeared colour, grain and the
// line structure of an interlaced picture). Same controls as PrintClubEmu.
#pragma once
#include <cstdint>
#include <vector>

namespace pc2 {

struct CameraTune {
    int brightness = 0;        // -100..100
    int contrast = 0;          // -100..100
    int saturation = 0;        // -100..100
    int gainR = 100, gainG = 100, gainB = 100;   // colour balance, percent (50..150)
    int softW = 0, softH = 0;  // software reduction (0 = none), e.g. 320 x 240
    bool flipV = false;        // upside-down camera
    bool ccd = false;          // analogue CCD look
    int ccdStrength = 60;      // luminance softness 0..100
    int ccdNoise = 35;         // grain 0..100
    int ccdBleed = 60;         // colour smearing 0..100
    int ccdScanlines = 15;     // line structure 0..100

    bool identity() const
    {
        return !brightness && !contrast && !saturation && gainR == 100 && gainG == 100 && gainB == 100 &&
               !softW && !flipV && !ccd;
    }
};

class CameraProcessor {
public:
    // Crops the frame (0x00RRGGBB) to 4:3 around its centre and scales it to
    // at most 640 x 480 (the soft size when set; 320 x 240 with the CCD look,
    // the resolution of the cabinet's field), then applies the adjustments.
    void process(const uint32_t* src, int w, int h, const CameraTune& t,
                 std::vector<uint32_t>& out, int& ow, int& oh);
private:
    std::vector<float> y_, cb_, cr_;
    uint32_t seed_ = 0x13579BDFu;
};

// Area average of a 0x00RRGGBB picture region into dw x dh.
void areaScale(const uint32_t* src, int sw, int cx, int cy, int cw, int ch,
               std::vector<uint32_t>& dst, int dw, int dh);

} // namespace pc2
