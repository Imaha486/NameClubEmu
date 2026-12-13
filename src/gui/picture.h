// PrintClubEmu2 - picture files through Windows Imaging Component
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pc2 {

// Loads a picture file (JPEG, PNG, BMP, GIF, TIFF and whatever codecs Windows
// has) as 0x00RRGGBB pixels. The EXIF orientation of camera pictures is
// applied. COM must be initialised on the calling thread.
bool loadPicture(const std::wstring& path, std::vector<uint32_t>& px, int& w, int& h, std::wstring& err);

} // namespace pc2
