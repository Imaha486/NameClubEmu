// PrintClubEmu2 - Print Club 2 cabinet peripherals
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "pc2board.h"
#include <cstdio>
#include <cstdlib>

namespace pc2 {

// ---------------------------------------------------------------------------
// 16550 UART (registers 0-7). Transmission is immediate.
// ---------------------------------------------------------------------------
uint8_t Uart16550::read(int r)
{
    bool dlab = (lcr_ & 0x80) != 0;
    switch (r & 7) {
    case 0: if (dlab) return dll_; { if (rx.empty()) return 0; uint8_t v = rx.front(); rx.pop_front(); return v; }
    case 1: return dlab ? dlm_ : ier_;
    case 2: return rx.empty() ? 0xC1 : 0xC4;          // FIFOs enabled; RX data available
    case 3: return lcr_;
    case 4: return mcr_;
    case 5: return (uint8_t)(0x60 | (rx.empty() ? 0 : 1));   // THR empty, TX empty, data ready
    case 6: return 0xB0;                              // DCD, DSR, CTS asserted
    default: return scr_;
    }
}

void Uart16550::write(int r, uint8_t v)
{
    bool dlab = (lcr_ & 0x80) != 0;
    switch (r & 7) {
    case 0: if (dlab) dll_ = v; else if (onTx) onTx(v); break;
    case 1: if (dlab) dlm_ = v; else ier_ = v; break;
    case 2: if (v & 2) rx.clear(); break;            // FCR: RX FIFO reset
    case 3: lcr_ = v; break;
    case 4: mcr_ = v; break;
    case 7: scr_ = v; break;
    }
}

// ---------------------------------------------------------------------------
Pc2Board::Pc2Board(Stv& stv) : stv_(stv)
{
    com0.onTx = [this](uint8_t v) { if (uartLoopback) com1.rx.push_back(v); };
    com1.onTx = [this](uint8_t v) { if (uartLoopback) com0.rx.push_back(v); };
    stv_.ext = this;
    reset();
    // the frame memory is plain RAM: give the CPUs direct access (not with the debug log)
    if (!std::getenv("PC2_FMEMLOG")) stv_.mapMemory(0x00600000, fmem.data(), (uint32_t)fmem.size());
}

void Pc2Board::reset()
{
    tx2_ = rx1_ = rx2_ = flag_ = regSel_ = 0;
    for (auto& r : ssfdcRegs_) r = 0;
    com0.rx.clear(); com1.rx.clear();
    pulses_.clear();
    remoteLevel_ = 0; remoteRun_ = 0; remoteEdge_ = now();
    ctrl_[0] = ctrl_[1] = 0; capPtrA_ = capPtrB_ = 0; frozen_ = false;
    stv_.inputs.port[6] = 0x01;            // PORT-G: bit0 = printer ready, bit2/bit3 = trouble (0 = OK)
}

// ---- IOGA serial (SSFDC unit) ----
void Pc2Board::bridgeCommand(uint8_t tx1)
{
    switch (tx1) {
    case 0x73: regSel_ = tx2_ & 15; rx1_ = 0; rx2_ = 0; break;
    case 0x77:
        ssfdcRegs_[regSel_] = tx2_;
        if (regSel_ == 0) film.setControl(tx2_);
        else if (regSel_ == 2) film.writeData(tx2_);
        rx1_ = 0; rx2_ = 0;
        break;
    case 0xF7:
        rx1_ = 0;
        switch (regSel_) {
        case 2: rx2_ = film.readData(); break;
        case 4: rx2_ = 0x01; break;                       // ready
        case 8: rx2_ = film.present ? 0x01 : 0x00; break; // card inserted
        default: rx2_ = ssfdcRegs_[regSel_]; break;
        }
        break;
    default: rx1_ = 0; rx2_ = 0; break;
    }
    flag_ |= 0x0C;                                         // both receive bytes ready
}

static FILE* extLog()
{
    static FILE* f = [] { const char* p = std::getenv("PC2_EXTLOG"); return p ? std::fopen(p, "w") : nullptr; }();
    return f;
}

uint8_t Pc2Board::extRead8(uint32_t a)
{
    uint8_t v = extRead8Impl(a);
    static const bool fmemLog = std::getenv("PC2_FMEMLOG") != nullptr;
    if (a >= 0x600000 && !fmemLog) return v;
    if (FILE* f = extLog()) if (true) std::fprintf(f, "%llu R %06X=%02X pc=%08X\n", (unsigned long long)stv_.frameCount, a, v, stv_.master.PC);
    return v;
}

uint8_t Pc2Board::extRead8Impl(uint32_t a)
{
    if (a >= 0x600000 && a < 0x800000) return fmem[a - 0x600000];
    switch (a) {
    case 0x400017: flag_ &= ~0x04; return rx1_;          // RXD1
    case 0x400019: flag_ &= ~0x08; return rx2_;          // RXD2
    case 0x40001B: return flag_;                         // FLAG
    }
    if (a >= 0x500010 && a < 0x500020) return (a & 1) ? com0.read((int)((a - 0x500011) >> 1)) : 0;
    if (a >= 0x580000 && a < 0x580010) return (a & 1) ? com1.read((int)((a - 0x580001) >> 1)) : 0;
    if (a == 0x500004 || a == 0x500005) return 0x00;     // printer remote not busy
    if (a >= 0x540000 && a < 0x540006) {                   // captured picture read port
        uint32_t px;
        switch (a - 0x540000) {
        case 0: px = capPtrA_ < capture_.size() ? capture_[capPtrA_] : 0; return (uint8_t)(px >> 8);          // G
        case 1: px = capPtrA_ < capture_.size() ? capture_[capPtrA_] : 0; capPtrA_++; return (uint8_t)(px >> 16);   // R
        case 2: return 0;
        case 3: px = capPtrB_ < capture_.size() ? capture_[capPtrB_] : 0; capPtrB_++; return (uint8_t)px;     // B
        default: capPtrA_ = capPtrB_ = 0; return 0;      // restart
        }
    }
    return 0;
}

void Pc2Board::extWrite8(uint32_t a, uint8_t v)
{
    if (a >= 0x600000 && a < 0x800000) {
        fmem[a - 0x600000] = v;
        static const bool lg = std::getenv("PC2_FMEMLOG") != nullptr;
        if (lg) if (FILE* f = extLog()) std::fprintf(f, "%llu W %06X=%02X pc=%08X\n", (unsigned long long)stv_.frameCount, a, v, stv_.master.PC);
        return;
    }
    if (FILE* f = extLog()) if (true) std::fprintf(f, "%llu W %06X=%02X pc=%08X t=%llu\n", (unsigned long long)stv_.frameCount, a, v, stv_.master.PC, (unsigned long long)now());
    switch (a) {
    case 0x400013: bridgeCommand(v); return;             // TXD1
    case 0x400015: tx2_ = v; return;                     // TXD2
    }
    if (a >= 0x500010 && a < 0x500020) { if (a & 1) com0.write((int)((a - 0x500011) >> 1), v); return; }
    if (a >= 0x580000 && a < 0x580010) { if (a & 1) com1.write((int)((a - 0x580001) >> 1), v); return; }
    if (a == 0x500005) { remoteWrite(v & 1); return; }
    if (a == 0x500000 || a == 0x500001) {
        ctrl_[a & 1] = v;
        if (a == 0x500001) {
            if ((v & 0x02) && !frozen_) { doCapture(); frozen_ = true; }   // shoot: capture and hold the picture
            else if (!(v & 0x02)) frozen_ = false;                         // shot accepted: live again
        }
        return;
    }
    if (a == 0x500006 || a == 0x500007) { frozen_ = false; return; }      // (re)start of the shooting screen / retake: live
}

// ---------------------------------------------------------------------------
// camera and capture
// ---------------------------------------------------------------------------
void Pc2Board::setCameraFrame(const uint32_t* rgb, int w, int h)
{
    if (w <= 0 || h <= 0) { clearCamera(); return; }
    cam_.assign(rgb, rgb + (size_t)w * h);
    camW_ = w; camH_ = h;
}

// Pixel (x, y) of the mirrored camera view scaled to w x h. The camera picture
// is cropped to 4:3 around its centre first.
uint32_t Pc2Board::cameraPixel(int x, int y, int w, int h)
{
    if (camW_ && camH_) {
        int cw = camW_, ch = camH_, ox = 0, oy = 0;
        if (cw * 3 > ch * 4) { int nw = ch * 4 / 3; ox = (cw - nw) / 2; cw = nw; }
        else if (cw * 3 < ch * 4) { int nh = cw * 3 / 4; oy = (ch - nh) / 2; ch = nh; }
        int sx = ox + (w - 1 - x) * cw / w;              // mirrored
        int sy = oy + y * ch / h;
        return cam_[(size_t)sy * camW_ + sx];
    }
    // test picture: colour gradient with a moving bright square and a grid
    int u = x * 256 / w, v = y * 256 / h;
    uint32_t r = (uint32_t)u, g = (uint32_t)v, b = (uint32_t)(255 - u);
    int t = (int)(testFrame_ % 240);
    int bx = t * w / 240, by = h / 3;
    if (x >= bx && x < bx + w / 8 && y >= by && y < by + h / 6) r = g = b = 255;
    if ((x * 16 / w) != ((x + 1) * 16 / w) || (y * 12 / h) != ((y + 1) * 12 / h)) r = g = b = 40;
    return r << 16 | g << 8 | b;
}

void Pc2Board::updatePreview()
{
    // the picture for the VDP2 external input, 320 x 240. From the capture until
    // the player accepts the shot (bit1 cleared) or retakes it (0x500006
    // written) the board shows the captured picture instead of the live camera.
    const int w = 320, h = 240;
    stv_.extVideo.resize((size_t)w * h);
    bool frozen = frozen_ && capture_.size() == (size_t)640 * 240;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            stv_.extVideo[(size_t)y * w + x] = frozen ? capture_[(size_t)y * 640 + x * 2] : cameraPixel(x, y, w, h);
    stv_.extVideoW = w; stv_.extVideoH = h;
}

void Pc2Board::doCapture()
{
    // one field of 640 x 240 pixels as shown on screen (mirrored)
    const int w = 640, h = 240;
    capture_.resize((size_t)w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) capture_[(size_t)y * w + x] = cameraPixel(x, y * 2, w, h * 2);
    capPtrA_ = capPtrB_ = 0;
    captures_++;
}

void Pc2Board::printImage(std::vector<uint32_t>& out, int& w, int& h) const
{
    w = kPrintW; h = kPrintH;
    out.resize((size_t)w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            size_t o = ((size_t)(y + kPrintY) * 1024 + (size_t)(x + kPrintX)) * 2;
            uint32_t r = fmem[o + 1], g = fmem[o], b = fmem[0x100000 + o + 1];
            out[(size_t)y * w + x] = r << 16 | g << 8 | b;
        }
}

// ---- SIRC (Sony remote protocol, sent on a wire to the video printer) ----
// The game writes the line level to 0x500005 bit0 once per protocol time slot
// (~600 us); the extension board clocks the slots out, so a frame is decoded by
// counting writes: start mark = 4 slots, then per bit a 1-slot space and a mark
// of 1 slot ("0") or 2 slots ("1"), 12/15/20 bits LSB first, then a long space.
void Pc2Board::remoteWrite(int level)
{
    if (level == remoteLevel_) { remoteRun_++; }
    else {
        if (remoteRun_) pulses_.push_back({ remoteLevel_, remoteRun_ });
        remoteLevel_ = level; remoteRun_ = 1;
    }
    remoteEdge_ = now();
    // 8 idle slots end a frame
    if (level == 0 && remoteRun_ == 8) { remoteDecode(); pulses_.clear(); }
}

void Pc2Board::remoteDecode()
{
    // pulses_: alternating (level, slots); the mark level is 1
    size_t i = 0;
    while (i < pulses_.size() && !(pulses_[i].first == 1 && pulses_[i].second >= 3)) i++;   // start mark
    if (i >= pulses_.size()) return;
    uint32_t bits = 0; int n = 0;
    for (i++; i < pulses_.size() && n < 20; i++) {
        if (pulses_[i].first != 1) continue;
        if (pulses_[i].second >= 3) return;                      // unexpected second start
        if (pulses_[i].second == 2) bits |= 1u << n;
        n++;
    }
    if (n != 12 && n != 15 && n != 20) return;
    int cmd = bits & 0x7F, dev = (int)(bits >> 7);
    // each key press repeats the frame several times: act once
    uint64_t t = now();
    bool repeat = cmd == lastCmd_ && t - lastCmdTime_ < 28636360ull / 4;
    lastCmd_ = cmd; lastCmdTime_ = t;
    if (repeat) return;
    if (onRemoteCommand) onRemoteCommand(cmd, dev);
    if (cmd == 0x10 && onMemoryIn) onMemoryIn();
    if (cmd == 0x11 && onPrint) onPrint();
}

} // namespace pc2

namespace pc2 {
void Pc2Board::frameTick()
{
    testFrame_++;
    bool exbg = stv_.vdp2Reg(0x002) & 1;
    if (exbg) { updatePreview(); camIdle_ = 0; }          // camera shown only while EXBGEN is on
    else { stv_.extVideoW = 0; if (camIdle_ < 1000000) camIdle_++; }
    if (exbg != lastExbg_) {
        lastExbg_ = exbg;
        static const bool camLog = std::getenv("PC2_CAMLOG") != nullptr;
        if (camLog) std::fprintf(stderr, "[cam] frame %u EXBGEN %d\n", testFrame_, (int)exbg);
    }
    // a frame that ended without enough idle slots: flush it after one frame of silence
    if (!pulses_.empty() && now() - remoteEdge_ > 28636360ull / 60) {
        if (remoteRun_) pulses_.push_back({ remoteLevel_, remoteRun_ });
        remoteRun_ = 0;
        remoteDecode(); pulses_.clear();
    }
}
}
