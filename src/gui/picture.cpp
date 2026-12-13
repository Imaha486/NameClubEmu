// PrintClubEmu2 - picture files through Windows Imaging Component
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#ifndef UNICODE
#define UNICODE
#endif
#include "picture.h"
#include <windows.h>
#include <wincodec.h>

namespace pc2 {

template <class T> static void release(T*& p) { if (p) { p->Release(); p = nullptr; } }

// EXIF orientation tag (1 = as stored) of the frame, read from JPEG or TIFF metadata
static int exifOrientation(IWICBitmapFrameDecode* frame)
{
    IWICMetadataQueryReader* q = nullptr;
    if (FAILED(frame->GetMetadataQueryReader(&q))) return 1;
    int o = 1;
    const wchar_t* paths[] = { L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}" };
    for (const wchar_t* p : paths) {
        PROPVARIANT v; PropVariantInit(&v);
        if (SUCCEEDED(q->GetMetadataByName(p, &v))) {
            if (v.vt == VT_UI2) o = v.uiVal;
            PropVariantClear(&v);
            break;
        }
        PropVariantClear(&v);
    }
    release(q);
    return o >= 1 && o <= 8 ? o : 1;
}

bool loadPicture(const std::wstring& path, std::vector<uint32_t>& px, int& w, int& h, std::wstring& err)
{
    IWICImagingFactory* f = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICBitmapFlipRotator* rot = nullptr;
    IWICFormatConverter* conv = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    if (SUCCEEDED(hr)) hr = f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec);
    if (SUCCEEDED(hr)) hr = dec->GetFrame(0, &frame);
    IWICBitmapSource* src = frame;
    if (SUCCEEDED(hr)) {
        static const WICBitmapTransformOptions tr[9] = {
            WICBitmapTransformRotate0, WICBitmapTransformRotate0,
            WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180,
            WICBitmapTransformFlipVertical,
            (WICBitmapTransformOptions)(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal),
            WICBitmapTransformRotate90,
            (WICBitmapTransformOptions)(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal),
            WICBitmapTransformRotate270 };
        int o = exifOrientation(frame);
        if (o != 1 && SUCCEEDED(f->CreateBitmapFlipRotator(&rot)) && SUCCEEDED(rot->Initialize(frame, tr[o]))) src = rot;
    }
    if (SUCCEEDED(hr)) hr = f->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr)) hr = conv->Initialize(src, GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    UINT cw = 0, ch = 0;
    if (SUCCEEDED(hr)) hr = conv->GetSize(&cw, &ch);
    if (SUCCEEDED(hr) && (cw == 0 || ch == 0 || (uint64_t)cw * ch > 100000000ull)) hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        px.resize((size_t)cw * ch);
        hr = conv->CopyPixels(nullptr, cw * 4, (UINT)(px.size() * 4), (BYTE*)px.data());
        for (auto& p : px) p &= 0xFFFFFF;               // BGRX in memory = 0x00RRGGBB
        w = (int)cw; h = (int)ch;
    }
    release(conv); release(rot); release(frame); release(dec); release(f);
    if (FAILED(hr)) { err = L"画像を読み込めません"; return false; }
    return true;
}

} // namespace pc2
