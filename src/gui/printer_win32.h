// PrintClubEmu2 - video printer stand-in on a Windows printer
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// The picture the game sends to the video printer is laid out as the
// printer's sticker sheet (see pc2/sheet.h) and printed on a Windows printer,
// and/or saved as an image. Jobs run on a worker thread so the game never
// waits for the printer driver. Ported from PrintClubEmu.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../pc2/sheet.h"

namespace pc2 {

// Which paper the job asks the printer for. A landscape sheet on a postcard
// can be produced by asking the driver for landscape, but drivers disagree on
// which way they turn the page; `Hagaki` keeps the card in its normal portrait
// feed and turns the sheet here, which comes out the same on every printer.
enum class Paper : int {
    PrinterDefault = 0,     // whatever the printer is set to
    Hagaki = 1,             // postcard fed as usual; the sheet is turned here
    HagakiPortrait = 2,     // postcard, sheet drawn upright (not turned)
    HagakiLandscape = 3,    // postcard, landscape done by the driver
    SheetSized = 4,         // paper exactly the size of the sheet
    A4 = 5,                 // A4 upright
};

struct PrintSettings {
    bool print = true;              // send to a Windows printer
    bool saveImage = true;          // also save the sheet as PNG
    bool showDialog = false;        // Windows print dialog for every job
    std::wstring printer;           // empty = Windows default
    int copies = 1;
    Paper paper = Paper::Hagaki;
    int rotation = -1;              // -1 automatic, else 0/90/180/270 clockwise
    bool centre = true;             // centre the sheet on the page
    int marginPercent = 5;          // single-picture print only
    std::wstring outDir;            // where the images go
    SheetLayout layout;
};

class SheetPrinter {
public:
    SheetPrinter();
    ~SheetPrinter();
    // Queues a picture (0x00RRGGBB); when the job ends a std::wstring* with
    // the status text is posted to `notify` as `msg` (the receiver deletes it).
    void submit(const uint32_t* px, int w, int h, const PrintSettings& s, HWND notify, UINT msg);
    int pending();

    static std::vector<std::wstring> printers();
    static std::wstring defaultPrinter();

private:
    struct Job { std::vector<uint32_t> px; int w = 0, h = 0; PrintSettings s; HWND notify = nullptr; UINT msg = 0; };
    void worker();
    std::wstring run(const Job& j);
    std::thread th_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<Job> q_;
    bool quit_ = false, busy_ = false;
};

} // namespace pc2
