// PrintClubEmu2 - VDP2 rendering on a worker thread
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// At the start of vertical blank the emulator hands a copy of the VDP2 state
// (VRAM, CRAM, registers) and of the displayed VDP1 frame buffer to a worker
// thread, which renders it while the CPUs run the next frame. The picture is
// the same as the synchronous renderer's, shown one frame later.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>
#include "vdp2.h"

namespace pc2 {

class Vdp2Async {
public:
    Vdp2Async();
    ~Vdp2Async();
    Vdp2Async(const Vdp2Async&) = delete;
    Vdp2Async& operator=(const Vdp2Async&) = delete;

    // start rendering this state (waits for the previous frame first)
    void submit(const std::vector<uint8_t>& vram, const std::vector<uint8_t>& cram, const uint8_t* regs,
                const uint8_t* spriteFb, const std::vector<uint32_t>* ext = nullptr, int extW = 0, int extH = 0);
    // last completed frame (0x00RRGGBB, stride = width)
    const std::vector<uint32_t>& frame() const { return done_; }
    int width = 320, height = 224;

private:
    std::vector<uint8_t> vram_, cram_, spr_;
    std::vector<uint32_t> ext_;
    uint8_t regs_[0x200]{};
    Vdp2 r_{vram_, cram_, regs_};
    std::vector<uint32_t> done_ = std::vector<uint32_t>(704 * 512, 0);

    std::thread th_;
    std::mutex m_;
    std::condition_variable cv_;
    bool job_ = false, quit_ = false, haveResult_ = false;
    void worker();
    void waitIdle(std::unique_lock<std::mutex>& lk) { cv_.wait(lk, [this] { return !job_; }); }
};

} // namespace pc2
