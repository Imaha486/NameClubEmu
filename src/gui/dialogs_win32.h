// PrintClubEmu2 - camera tuning and sheet margin windows
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Both are built at run time (no .rc dialog templates), as in PrintClubEmu.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "../pc2/camera_look.h"
#include "../pc2/sheet.h"

namespace pc2 {

struct CameraTuneHooks {
    HWND owner = nullptr;
    CameraTune* tune = nullptr;          // edited in place
    int* captureW = nullptr;             // requested capture size (0 = automatic), edited in place
    int* captureH = nullptr;
    std::function<void()> apply;         // pass the tune to the camera
    std::function<void()> restart;       // reopen the camera at the chosen capture size
    struct Mode { int w, h, fps; };
    std::function<std::vector<Mode>()> modes;
    // newest adjusted picture; false if there is none
    std::function<bool(std::vector<uint32_t>&, int&, int&)> frame;
    std::function<std::wstring()> info;  // one line about the camera
};

// Modal; the picture in the window shows the result live (mirrored, as the game
// shows it). Returns true if anything changed.
bool showCameraTune(const CameraTuneHooks& h);

// Margins, gaps and the printer position correction of the sheet (mm).
// Returns true when OK was pressed (L is then updated).
bool showMarginDialog(HWND owner, SheetLayout& L);

} // namespace pc2
