// PrintClubEmu2 - SJ1 photo files (Sega Digio SJ-1 digital camera)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Layout of SEGA_nnn.SJ1 as Print Club 2 reads it (found by tracing the game):
//   0x000  "SJPX", 0x01 (version), flag (0 or 1)
//   0x030  width, height (16-bit big-endian; 320 x 240)
//   0x038  offset of the JPEG stream (32-bit BE), 0x03C its length (32-bit BE)
//   0x041  bit0 = 1: the game skips its brightness/contrast correction
//   0x200  thumbnail, 32 x 32 16-bit BE words, rows 4..27 hold the 32 x 24
//          picture: Saturn RGB555 (B<<10 | G<<5 | R) with bit15 = 0
//          (bit15 = 1 is drawn transparent). The game enlarges it to 64 x 48.
//   0xA00  baseline JPEG (the game searches for FF D8 and decodes it itself)
// The game's file system assumes 8 sectors (4 KB) per cluster.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pc2 {

// Scales/crops any picture (0x00RRGGBB) to 320 x 240: the centre 4:3 part,
// area-averaged when shrinking.
void fitPicture(const uint32_t* src, int w, int h, std::vector<uint32_t>& out320x240);

// Baseline JPEG (4:2:0, JFIF) of a 0x00RRGGBB picture.
std::vector<uint8_t> encodeJpeg(const uint32_t* rgb, int w, int h, int quality);

// SJ1 file from a 320 x 240 picture.
std::vector<uint8_t> makeSj1(const uint32_t* rgb320x240, int quality = 90);

// The JPEG stream inside an SJ1 file (empty if it is not one).
std::vector<uint8_t> sj1Jpeg(const std::vector<uint8_t>& sj1);

} // namespace pc2
