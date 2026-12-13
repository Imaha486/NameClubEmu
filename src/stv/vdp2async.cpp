// PrintClubEmu2 - VDP2 rendering on a worker thread
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "vdp2async.h"
#include <cstring>

namespace pc2 {

Vdp2Async::Vdp2Async()
    : vram_(0x80000, 0), cram_(0x1000, 0), spr_(0x40000, 0)
{
    r_.spriteFb = spr_.data();
    th_ = std::thread([this] { worker(); });
}

Vdp2Async::~Vdp2Async()
{
    { std::lock_guard<std::mutex> lk(m_); quit_ = true; }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}

void Vdp2Async::submit(const std::vector<uint8_t>& vram, const std::vector<uint8_t>& cram, const uint8_t* regs,
                       const uint8_t* spriteFb, const std::vector<uint32_t>* ext, int extW, int extH)
{
    std::unique_lock<std::mutex> lk(m_);
    waitIdle(lk);
    if (haveResult_) {                            // publish the frame finished meanwhile
        width = r_.width; height = r_.height;
        std::memcpy(done_.data(), r_.frame.data(), (size_t)width * height * 4);
        haveResult_ = false;
    }
    std::memcpy(vram_.data(), vram.data(), vram_.size() < vram.size() ? vram_.size() : vram.size());
    std::memcpy(cram_.data(), cram.data(), cram_.size() < cram.size() ? cram_.size() : cram.size());
    std::memcpy(regs_, regs, sizeof regs_);
    std::memcpy(spr_.data(), spriteFb, spr_.size());
    if (ext && extW > 0 && extH > 0) {
        ext_.assign(ext->begin(), ext->begin() + (size_t)extW * extH);
        r_.extVideo = ext_.data(); r_.extW = extW; r_.extH = extH;
    } else { r_.extVideo = nullptr; r_.extW = r_.extH = 0; }
    job_ = true;
    lk.unlock();
    cv_.notify_all();
}

void Vdp2Async::worker()
{
    std::unique_lock<std::mutex> lk(m_);
    for (;;) {
        cv_.wait(lk, [this] { return job_ || quit_; });
        if (quit_) return;
        lk.unlock();
        r_.renderFrame();                         // only the worker touches r_ while job_ is set
        lk.lock();
        job_ = false; haveResult_ = true;
        cv_.notify_all();
    }
}

} // namespace pc2
