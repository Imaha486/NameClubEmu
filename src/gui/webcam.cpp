// PrintClubEmu2 - Windows webcam input (Media Foundation)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#ifndef UNICODE
#define UNICODE
#endif
#include "webcam.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace pc2 {

template <class T> static void release(T*& p) { if (p) { p->Release(); p = nullptr; } }

struct WebCam::Impl {
    IMFSourceReader* reader = nullptr;
    IMFMediaSource* source = nullptr;
    int width = 0, height = 0;
    LONG stride = 0;
};

static bool g_mfStarted = false;

static HRESULT enumDevices(IMFActivate*** list, UINT32* count)
{
    IMFAttributes* attr = nullptr;
    HRESULT hr = MFCreateAttributes(&attr, 1);
    if (SUCCEEDED(hr)) hr = attr->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    if (SUCCEEDED(hr)) hr = MFEnumDeviceSources(attr, list, count);
    release(attr);
    return hr;
}

std::vector<std::wstring> WebCam::listDevices()
{
    std::vector<std::wstring> names;
    if (!g_mfStarted && SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET))) g_mfStarted = true;
    IMFActivate** list = nullptr; UINT32 n = 0;
    if (SUCCEEDED(enumDevices(&list, &n))) {
        for (UINT32 i = 0; i < n; i++) {
            WCHAR* name = nullptr; UINT32 len = 0;
            if (SUCCEEDED(list[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &name, &len))) {
                names.push_back(name);
                CoTaskMemFree(name);
            } else names.push_back(L"(camera)");
            list[i]->Release();
        }
        CoTaskMemFree(list);
    }
    return names;
}

WebCam::WebCam()
{
    if (!g_mfStarted && SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET))) g_mfStarted = true;
    th_ = std::thread([this] { worker(); });
}

WebCam::~WebCam()
{
    { std::lock_guard<std::mutex> lk(cm_); quit_ = true; }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}

void WebCam::select(int index, const std::wstring& name, int wantW, int wantH)
{
    {
        std::lock_guard<std::mutex> lk(cm_);
        if (index == index_ && name == name_ && wantW == wantW_ && wantH == wantH_) return;
        index_ = index; name_ = name; wantW_ = wantW; wantH_ = wantH; gen_++;
    }
    cv_.notify_all();
}

void WebCam::setTune(const CameraTune& t)
{
    std::lock_guard<std::mutex> lk(m_);
    tune_ = t;
}

std::vector<WebCam::Mode> WebCam::modes()
{
    std::lock_guard<std::mutex> lk(m_);
    return modes_;
}

void WebCam::captureSize(int& w, int& h)
{
    std::lock_guard<std::mutex> lk(m_);
    w = capW_; h = capH_;
}

void WebCam::want(bool on)
{
    {
        std::lock_guard<std::mutex> lk(cm_);
        if (want_ == on) return;
        want_ = on;
    }
    cv_.notify_all();
}

std::wstring WebCam::lastError()
{
    std::lock_guard<std::mutex> lk(m_);
    return err_;
}

bool WebCam::latest(std::vector<uint32_t>& rgb, int& w, int& h, uint32_t& serial)
{
    std::lock_guard<std::mutex> lk(m_);
    if (serial_ == serial) return false;
    rgb = frame_; w = w_; h = h_; serial = serial_;     // w = h = 0: no picture (camera starting or off)
    return true;
}

void WebCam::worker()
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::vector<uint32_t> buf;
    int openGen = -1;
    bool isOpen = false;
    ULONGLONG retryAt = 0;
    auto publish = [&](bool clear) {
        CameraTune t;
        { std::lock_guard<std::mutex> lk(m_); t = tune_; }
        int pw = 0, ph = 0;
        if (!clear) proc_.process(buf.data(), impl_->width, impl_->height, t, procBuf_, pw, ph);   // outside the lock
        std::lock_guard<std::mutex> lk(m_);
        if (clear) { frame_.clear(); w_ = h_ = 0; capW_ = capH_ = 0; }
        else { frame_.swap(procBuf_); w_ = pw; h_ = ph; capW_ = impl_->width; capH_ = impl_->height; }
        serial_++;
    };
    for (;;) {
        int index, gen, ww, wh; std::wstring name; bool want;
        {
            std::unique_lock<std::mutex> lk(cm_);
            if (!isOpen) cv_.wait_for(lk, std::chrono::milliseconds(100), [&] { return quit_ || (want_ && index_ >= 0); });
            if (quit_) break;
            index = index_; gen = gen_; name = name_; want = want_; ww = wantW_; wh = wantH_;
        }
        if (isOpen && (!want || gen != openGen)) {                 // not needed any more, or another camera chosen
            closeDevice(); isOpen = false; publish(true);
            state_ = State::Off; retryAt = 0;
            continue;
        }
        if (!isOpen) {
            if (!want || index < 0) continue;
            if (retryAt && GetTickCount64() < retryAt) continue;
            state_ = State::Starting;
            if (!openDevice(index, name, ww, wh)) {
                state_ = State::Failed; retryAt = GetTickCount64() + 3000; openGen = gen;
                continue;
            }
            isOpen = true; openGen = gen; retryAt = 0;
            { std::lock_guard<std::mutex> lk(m_); err_.clear(); }
        }
        int r = readFrame(buf);
        if (r < 0) {                                            // device lost: try again shortly
            closeDevice(); isOpen = false; publish(true);
            state_ = State::Failed; retryAt = GetTickCount64() + 1000;
            std::lock_guard<std::mutex> lk(m_); err_ = L"カメラの映像が止まりました（再接続します）";
            continue;
        }
        if (r == 0) continue;
        state_ = State::Running;
        publish(false);
    }
    if (isOpen) closeDevice();
    CoUninitialize();
}

bool WebCam::openDevice(int index, const std::wstring& name, int wantW, int wantH)
{
    impl_ = new Impl;
    Impl& d = *impl_;
    IMFActivate** list = nullptr; UINT32 n = 0;
    HRESULT hr = enumDevices(&list, &n);
    if (SUCCEEDED(hr)) {
        // the device with the chosen name; fall back to the index
        int pick = -1;
        for (UINT32 i = 0; i < n && pick < 0; i++) {
            WCHAR* nm = nullptr; UINT32 len = 0;
            if (SUCCEEDED(list[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &nm, &len))) {
                if (name == nm) pick = (int)i;
                CoTaskMemFree(nm);
            }
        }
        if (pick < 0 && (UINT32)index < n) pick = index;
        if (pick >= 0) hr = list[pick]->ActivateObject(__uuidof(IMFMediaSource), (void**)&d.source);
        else hr = E_INVALIDARG;
    }
    if (list) { for (UINT32 i = 0; i < n; i++) list[i]->Release(); CoTaskMemFree(list); }

    IMFAttributes* attr = nullptr;
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&attr, 1);
    if (SUCCEEDED(hr)) hr = attr->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromMediaSource(d.source, attr, &d.reader);
    release(attr);

    // native format: the requested size, else the one closest to 640 x 480 (4:3 preferred)
    if (SUCCEEDED(hr)) {
        IMFMediaType* best = nullptr; long bestScore = 0x7FFFFFFF;
        std::vector<Mode> list;
        for (DWORD i = 0;; i++) {
            IMFMediaType* t = nullptr;
            if (FAILED(d.reader->GetNativeMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, i, &t))) break;
            UINT32 w = 0, h = 0;
            if (SUCCEEDED(MFGetAttributeSize(t, MF_MT_FRAME_SIZE, &w, &h)) && w && h) {
                UINT32 num = 0, den = 0; int fps = 0;
                if (SUCCEEDED(MFGetAttributeRatio(t, MF_MT_FRAME_RATE, &num, &den)) && den) fps = (int)((num + den / 2) / den);
                bool dup = false;
                for (auto& m : list) if (m.w == (int)w && m.h == (int)h) { if (fps > m.fps) m.fps = fps; dup = true; }
                if (!dup) list.push_back({ (int)w, (int)h, fps });
                long score;
                if (wantW > 0 && wantH > 0) score = std::labs((long)w - wantW) * 4 + std::labs((long)h - wantH) * 4 - fps;
                else {
                    score = std::labs((long)w - 640) + std::labs((long)h - 480);
                    if ((long)w * 3 != (long)h * 4) score += 200;
                    if (w < 320) score += 1000;
                    score -= fps;
                }
                if (score < bestScore) { bestScore = score; release(best); best = t; t = nullptr; }
            }
            release(t);
        }
        if (best) { d.reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, best); release(best); }
        std::sort(list.begin(), list.end(), [](const Mode& a, const Mode& b) { return (long long)a.w * a.h > (long long)b.w * b.h; });
        std::lock_guard<std::mutex> lk(m_);
        modes_ = list;
    }
    IMFMediaType* out = nullptr;
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&out);
    if (SUCCEEDED(hr)) hr = out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (SUCCEEDED(hr)) hr = out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (SUCCEEDED(hr)) hr = d.reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, out);
    release(out);
    IMFMediaType* cur = nullptr;
    if (SUCCEEDED(hr)) hr = d.reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur);
    if (SUCCEEDED(hr)) {
        UINT32 w = 0, h = 0;
        MFGetAttributeSize(cur, MF_MT_FRAME_SIZE, &w, &h);
        d.width = (int)w; d.height = (int)h;
        UINT32 s = 0;
        if (SUCCEEDED(cur->GetUINT32(MF_MT_DEFAULT_STRIDE, &s))) d.stride = (LONG)(INT32)s;
        else d.stride = (LONG)w * 4;
        if (!w || !h) hr = E_FAIL;
    }
    release(cur);
    if (FAILED(hr)) {
        closeDevice();
        std::lock_guard<std::mutex> lk(m_);
        err_ = L"カメラを開けませんでした（他のアプリが使用中の可能性があります）";
        return false;
    }
    return true;
}

void WebCam::closeDevice()
{
    if (!impl_) return;
    release(impl_->reader);
    if (impl_->source) { impl_->source->Shutdown(); release(impl_->source); }
    delete impl_; impl_ = nullptr;
}

int WebCam::readFrame(std::vector<uint32_t>& buf)
{
    Impl& d = *impl_;
    DWORD stream = 0, flags = 0; LONGLONG ts = 0;
    IMFSample* sample = nullptr;
    HRESULT hr = d.reader->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &stream, &flags, &ts, &sample);
    if (FAILED(hr) || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM))) { release(sample); return -1; }
    if (!sample) return 0;
    int got = 0;
    IMFMediaBuffer* mb = nullptr;
    if (SUCCEEDED(sample->GetBufferByIndex(0, &mb))) {
        BYTE* p = nullptr; LONG pitch = 0;
        IMF2DBuffer* b2 = nullptr;
        bool locked2d = false;
        DWORD maxLen = 0, curLen = 0;
        if (SUCCEEDED(mb->QueryInterface(__uuidof(IMF2DBuffer), (void**)&b2)) && SUCCEEDED(b2->Lock2D(&p, &pitch))) locked2d = true;
        else if (SUCCEEDED(mb->Lock(&p, &maxLen, &curLen))) {
            pitch = d.stride;
            if (pitch < 0) p += (size_t)(-pitch) * (d.height - 1);
        } else p = nullptr;
        if (p) {
            buf.resize((size_t)d.width * d.height);
            for (int y = 0; y < d.height; y++) {
                const uint32_t* src = (const uint32_t*)(p + (ptrdiff_t)pitch * y);
                uint32_t* dst = &buf[(size_t)y * d.width];
                for (int x = 0; x < d.width; x++) dst[x] = src[x] & 0xFFFFFF;
            }
            got = 1;
        }
        if (locked2d) b2->Unlock2D(); else if (p) mb->Unlock();
        release(b2);
        release(mb);
    }
    release(sample);
    return got;
}

} // namespace pc2
