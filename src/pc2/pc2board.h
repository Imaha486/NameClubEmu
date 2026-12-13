// PrintClubEmu2 - Print Club 2 cabinet peripherals
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// What the game talks to (worked out by observing the game program):
//  * Extension board at 0x00500000-0x005FFFFF
//      0x500003  Bt video chip programming (bit-banged, not needed here)
//      0x500004  read: bit4 = printer remote busy
//      0x500005  write: bit0 = wired "infrared remote" output to the video
//                printer (Sony SIRC: MEMORY IN = 0x10, PRINT = 0x11, device 0xF9)
//      0x500011+2n  16550-compatible UART (COM0)
//      0x580001+2n  16550-compatible UART (COM1)
//      0x500000/1 write: control word; bit1 = 1 captures the camera picture and
//                 freezes the live picture on it (the shot is shown for
//                 confirmation); bit1 = 0 (shot accepted) makes it live again
//      0x500006/7 write: live picture again (start of the shooting screen, and
//                 after CANCEL for a retake; bit1 is not cleared then)
//      0x540000  read word: captured picture, (G << 8) | R, then next pixel
//      0x540002  read word: captured picture, B in the low byte, then next pixel
//      0x540004  read: restart both read pointers at the first pixel
//                (picture = 640 x 240, one field, in the order shown on screen,
//                 i.e. mirrored like the live preview)
//  * Frame memory 0x600000-0x7FFFFF: 1024 x 512 pixels, 16-bit words:
//      0x600000 + (y * 1024 + x) * 2 = (G << 8) | R,  0x700000 + ... = B (low byte)
//    The game composes the sticker picture there; it goes to the video printer.
//    Printed area: x 94..717, y 46..503.
//  * Live camera: VDP2 external input (EXTEN bit0 = EXBGEN) shows the camera
//    where nothing else is drawn (in place of the back screen).
//  * SSFDC unit (SmartMedia "digital film") on the ST-V IOGA serial port:
//      TXD2=reg, TXD1=0x73 select register; TXD2=val, TXD1=0x77 write;
//      TXD1=0xF7 read -> RXD2. Registers: 0 control (CE/CLE/ALE), 2 data,
//      4 bit0 ready, 8 bit0 card inserted.
//  * Printer status on IOGA PORT-G: bit0 = 1 printer ready, bit2/bit3 = trouble.
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <vector>
#include "../stv/stv.h"
#include "smartmedia.h"

namespace pc2 {

class Uart16550 {
public:
    uint8_t read(int r);
    void write(int r, uint8_t v);
    std::deque<uint8_t> rx;
    std::function<void(uint8_t)> onTx;
private:
    uint8_t ier_ = 0, lcr_ = 0, mcr_ = 0, scr_ = 0, dll_ = 0, dlm_ = 0;
};

class Pc2Board : public StvExtension {
public:
    explicit Pc2Board(Stv& stv);
    void reset();

    SmartMedia film;
    // frame memory on the extension board, 0x600000-0x7FFFFF
    std::vector<uint8_t> fmem = std::vector<uint8_t>(0x200000, 0);
    // picture in the frame memory that the video printer receives (RGB, 0x00RRGGBB)
    static const int kPrintX = 94, kPrintY = 46, kPrintW = 624, kPrintH = 458;
    void printImage(std::vector<uint32_t>& out, int& w, int& h) const;

    // camera: the newest picture from the webcam (0x00RRGGBB, as the camera
    // sees it, not mirrored). Without one a test picture is used.
    void setCameraFrame(const uint32_t* rgb, int w, int h);
    void clearCamera() { camW_ = camH_ = 0; cam_.clear(); }
    // true while the game shows the live camera picture, and for a few seconds
    // after (the front end opens the webcam only then)
    bool cameraWanted() const { return camIdle_ < 180; }
    uint32_t captureCount() const { return captures_; }   // shots taken since power-on
    Uart16550 com0, com1;
    bool uartLoopback = false;             // test plug for "SIO CHECK" in the test menu

    // Video printer events (SIRC commands received from the game)
    std::function<void()> onMemoryIn;      // capture the current picture
    std::function<void()> onPrint;         // print the captured picture
    std::function<void(int cmd, int dev)> onRemoteCommand;   // every decoded command (debug)

    uint8_t extRead8(uint32_t a) override;
    void extWrite8(uint32_t a, uint8_t v) override;
    void frameTick() override;

private:
    Stv& stv_;
    // IOGA serial register bridge
    uint8_t tx2_ = 0, rx1_ = 0, rx2_ = 0, flag_ = 0, regSel_ = 0;
    uint8_t ssfdcRegs_[16]{};
    void bridgeCommand(uint8_t tx1);

    // SIRC decoder
    int remoteLevel_ = 0;
    uint64_t remoteEdge_ = 0;
    int remoteRun_ = 0;
    std::vector<std::pair<int, int>> pulses_;        // (level, number of time slots)
    void remoteWrite(int level);
    void remoteDecode();
    int lastCmd_ = -1; uint64_t lastCmdTime_ = 0;
    uint8_t extRead8Impl(uint32_t a);

    // camera / capture
    std::vector<uint32_t> cam_; int camW_ = 0, camH_ = 0;
    int camIdle_ = 1000000; bool lastExbg_ = false; uint32_t captures_ = 0;
    std::vector<uint32_t> capture_;          // 640 x 240, mirrored
    uint32_t capPtrA_ = 0, capPtrB_ = 0;
    uint8_t ctrl_[2]{};                      // control word at 0x500000
    bool frozen_ = false;                    // live picture held on the last capture
    uint32_t testFrame_ = 0;
    uint32_t cameraPixel(int x, int y, int w, int h);   // mirrored view, scaled to w x h
    void updatePreview();
    void doCapture();
    uint64_t now() const { return stv_.master.totalCycles; }
};

} // namespace pc2
