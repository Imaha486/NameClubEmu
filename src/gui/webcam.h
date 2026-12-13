// PrintClubEmu2 - Windows webcam input (Media Foundation)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// A background thread owns the capture device. The caller only says which
// device to use and whether the picture is needed right now; the thread opens
// the device when it is needed and closes it when it is not, so the camera
// (and its LED) is on only while the game shows or takes a picture.
// Opening and closing never block the caller. Note that many cameras send
// dark frames for a second or two after they start, so the front end starts
// the camera ahead of time (when a coin is inserted).
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../pc2/camera_look.h"

namespace pc2 {

class WebCam {
public:
    enum class State { Off, Starting, Running, Failed };

    WebCam();
    ~WebCam();
    WebCam(const WebCam&) = delete;
    WebCam& operator=(const WebCam&) = delete;

    // names of the video capture devices
    static std::vector<std::wstring> listDevices();

    // device to use (index in listDevices order, by name); -1 = none.
    // wantW/wantH: capture size to ask for (0 = the size closest to 640 x 480)
    void select(int index, const std::wstring& name, int wantW = 0, int wantH = 0);
    // picture adjustment, applied on the capture thread (see camera_look.h)
    void setTune(const CameraTune& t);
    struct Mode { int w, h, fps; };
    // capture sizes the open device offers (largest first); empty until it has been opened
    std::vector<Mode> modes();
    // size the device delivers (before adjustment), 0 x 0 when not running
    void captureSize(int& w, int& h);
    // true while the picture is needed; the device is opened/closed to match
    void want(bool on);
    State state() const { return state_; }
    std::wstring lastError();

    // copies the newest frame if there is one newer than `serial`; returns true then
    bool latest(std::vector<uint32_t>& rgb, int& w, int& h, uint32_t& serial);

private:
    struct Impl;
    Impl* impl_ = nullptr;
    std::thread th_;
    std::mutex cm_;
    std::condition_variable cv_;
    bool quit_ = false, want_ = false;
    int index_ = -1, gen_ = 0;        // gen_ changes on every select()
    int wantW_ = 0, wantH_ = 0;
    CameraTune tune_;
    std::vector<Mode> modes_;
    int capW_ = 0, capH_ = 0;
    CameraProcessor proc_;
    std::vector<uint32_t> procBuf_;
    std::wstring name_;
    std::atomic<State> state_{ State::Off };
    std::mutex m_;
    std::vector<uint32_t> frame_;
    int w_ = 0, h_ = 0;
    uint32_t serial_ = 0;
    std::wstring err_;
    void worker();
    bool openDevice(int index, const std::wstring& name, int wantW, int wantH);
    void closeDevice();
    int readFrame(std::vector<uint32_t>& buf);   // 1 frame, 0 nothing, -1 error
};

} // namespace pc2
