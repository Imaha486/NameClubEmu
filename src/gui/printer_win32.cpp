// PrintClubEmu2 - video printer stand-in on a Windows printer
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "printer_win32.h"
#include <winspool.h>
#include <commdlg.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "../util/png.h"

namespace pc2 {

static std::string utf8(const std::wstring& w)
{
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

SheetPrinter::SheetPrinter() { th_ = std::thread([this] { worker(); }); }

SheetPrinter::~SheetPrinter()
{
    { std::lock_guard<std::mutex> lk(m_); quit_ = true; }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}

void SheetPrinter::submit(const uint32_t* px, int w, int h, const PrintSettings& s, HWND notify, UINT msg)
{
    if (!px || w <= 0 || h <= 0) return;
    Job j; j.px.assign(px, px + (size_t)w * h); j.w = w; j.h = h; j.s = s; j.notify = notify; j.msg = msg;
    {
        std::lock_guard<std::mutex> lk(m_);
        if (q_.size() > 8) q_.pop_front();
        q_.push_back(std::move(j));
    }
    cv_.notify_one();
}

int SheetPrinter::pending()
{
    std::lock_guard<std::mutex> lk(m_);
    return (int)q_.size() + (busy_ ? 1 : 0);
}

std::vector<std::wstring> SheetPrinter::printers()
{
    std::vector<std::wstring> out;
    DWORD needed = 0, n = 0;
    EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 2, nullptr, 0, &needed, &n);
    if (!needed) return out;
    std::vector<BYTE> buf(needed);
    if (!EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 2, buf.data(), needed, &needed, &n)) return out;
    auto* info = reinterpret_cast<PRINTER_INFO_2W*>(buf.data());
    for (DWORD i = 0; i < n; i++) if (info[i].pPrinterName) out.emplace_back(info[i].pPrinterName);
    return out;
}

std::wstring SheetPrinter::defaultPrinter()
{
    DWORD len = 0;
    GetDefaultPrinterW(nullptr, &len);
    if (!len) return L"";
    std::wstring name(len, L'\0');
    if (!GetDefaultPrinterW(&name[0], &len)) return L"";
    name.resize(len ? len - 1 : 0);
    return name;
}

void SheetPrinter::worker()
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);     // some drivers expect COM
    for (;;) {
        Job j;
        {
            std::unique_lock<std::mutex> lk(m_);
            cv_.wait(lk, [this] { return quit_ || !q_.empty(); });
            if (quit_ && q_.empty()) break;
            j = std::move(q_.front()); q_.pop_front(); busy_ = true;
        }
        std::wstring st = run(j);
        { std::lock_guard<std::mutex> lk(m_); busy_ = false; }
        if (j.notify) {
            auto* msg = new std::wstring(st);
            if (!PostMessageW(j.notify, j.msg, 0, (LPARAM)msg)) delete msg;
        }
    }
    CoUninitialize();
}

static void drawBits(HDC dc, int x, int y, int w, int h, const std::vector<uint32_t>& px, int pw, int ph)
{
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = pw; bi.bmiHeader.biHeight = -ph; bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, x, y, w, h, 0, 0, pw, ph, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
}

std::wstring SheetPrinter::run(const Job& j)
{
    const PrintSettings& s = j.s;
    const SheetLayout& L = s.layout;
    std::wstring status;

    // 1. the image file: the sheet as laid out (never turned), 300 dpi
    if (s.saveImage) {
        CreateDirectoryW(s.outDir.c_str(), nullptr);
        SYSTEMTIME t; GetLocalTime(&t);
        wchar_t name[96];
        swprintf(name, 96, L"\\print_%04d%02d%02d_%02d%02d%02d_%03d.png", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, (int)t.wMilliseconds);
        bool ok;
        if (L.tiled) {
            std::vector<uint32_t> sheet; int sw = 0, sh = 0;
            renderSheet(j.px.data(), j.w, j.h, L, 300.0 / 25.4, sheet, sw, sh);
            ok = writePng(utf8(s.outDir + name), sheet.data(), sw, sh, sw);
        } else ok = writePng(utf8(s.outDir + name), j.px.data(), j.w, j.h, j.w);
        status = ok ? L"画像を保存しました" : L"画像を保存できませんでした";
    }
    if (!s.print) return status.empty() ? L"印刷しません" : status;

    // 2. the printer
    HDC dc = nullptr;
    if (s.showDialog) {
        PRINTDLGW pd{}; pd.lStructSize = sizeof pd;
        pd.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION;
        pd.nCopies = (WORD)s.copies;
        if (!PrintDlgW(&pd)) return L"印刷を取り消しました";
        dc = pd.hDC;
        if (pd.hDevMode) GlobalFree(pd.hDevMode);
        if (pd.hDevNames) GlobalFree(pd.hDevNames);
    } else {
        std::wstring target = s.printer.empty() ? defaultPrinter() : s.printer;
        if (target.empty()) return L"Windows のプリンターがありません";
        std::vector<BYTE> dmBuf;
        DEVMODEW* dm = nullptr;
        HANDLE hp = nullptr;
        if (OpenPrinterW(const_cast<LPWSTR>(target.c_str()), &hp, nullptr)) {
            LONG need = DocumentPropertiesW(nullptr, hp, const_cast<LPWSTR>(target.c_str()), nullptr, nullptr, 0);
            if (need > 0) {
                dmBuf.resize((size_t)need);
                dm = reinterpret_cast<DEVMODEW*>(dmBuf.data());
                if (DocumentPropertiesW(nullptr, hp, const_cast<LPWSTR>(target.c_str()), dm, nullptr, DM_OUT_BUFFER) != IDOK) dm = nullptr;
            }
            ClosePrinter(hp);
        }
        if (dm) {
            dm->dmFields |= DM_COPIES; dm->dmCopies = (short)s.copies;
            if (s.paper == Paper::Hagaki || s.paper == Paper::HagakiPortrait) {
                dm->dmFields |= DM_PAPERSIZE | DM_ORIENTATION;
                dm->dmPaperSize = DMPAPER_JAPANESE_POSTCARD; dm->dmOrientation = DMORIENT_PORTRAIT;
            } else if (s.paper == Paper::HagakiLandscape) {
                dm->dmFields |= DM_PAPERSIZE | DM_ORIENTATION;
                dm->dmPaperSize = DMPAPER_JAPANESE_POSTCARD; dm->dmOrientation = DMORIENT_LANDSCAPE;
            } else if (s.paper == Paper::A4) {
                dm->dmFields |= DM_PAPERSIZE | DM_ORIENTATION;
                dm->dmPaperSize = DMPAPER_A4; dm->dmOrientation = DMORIENT_PORTRAIT;
            } else if (s.paper == Paper::SheetSized) {
                dm->dmFields |= DM_PAPERSIZE | DM_PAPERWIDTH | DM_PAPERLENGTH | DM_ORIENTATION;
                dm->dmPaperSize = DMPAPER_USER;
                dm->dmPaperWidth = (short)std::lround(L.sheetW * 10); dm->dmPaperLength = (short)std::lround(L.sheetH * 10);
                dm->dmOrientation = DMORIENT_PORTRAIT;
            }
        }
        dc = CreateDCW(nullptr, target.c_str(), nullptr, dm);
    }
    if (!dc) return L"プリンターを開けません";

    const double pmx = GetDeviceCaps(dc, LOGPIXELSX) / 25.4, pmy = GetDeviceCaps(dc, LOGPIXELSY) / 25.4;
    const double pageW = GetDeviceCaps(dc, PHYSICALWIDTH) / pmx, pageH = GetDeviceCaps(dc, PHYSICALHEIGHT) / pmy;
    const double offX = GetDeviceCaps(dc, PHYSICALOFFSETX) / pmx, offY = GetDeviceCaps(dc, PHYSICALOFFSETY) / pmy;

    DOCINFOW di{}; di.cbSize = sizeof di; di.lpszDocName = L"Print Club 2";
    bool ok = StartDocW(dc, &di) > 0;
    if (ok && StartPage(dc) > 0) {
        // automatic turning: a quarter turn clockwise when the page stands the other way from the sheet
        int rot = 0;
        if (s.rotation < 0) {
            if (pageW > 0 && pageH > 0) rot = ((L.sheetW >= L.sheetH) != (pageW >= pageH)) ? 90 : 0;
        } else rot = ((s.rotation % 360) + 360) % 360 / 90 * 90;
        const bool q = rot == 90 || rot == 270;
        if (L.tiled) {
            // the sheet at up to 600 dpi, turned, then placed on the page in millimetres
            double dpi = std::min(600.0, std::max(GetDeviceCaps(dc, LOGPIXELSX), GetDeviceCaps(dc, LOGPIXELSY)) * 1.0);
            if (dpi < 150) dpi = 150;
            std::vector<uint32_t> sheet, turned; int sw = 0, sh = 0, tw = 0, th = 0;
            renderSheet(j.px.data(), j.w, j.h, L, dpi / 25.4, sheet, sw, sh, L.offsetX, L.offsetY);
            rotatePicture(sheet, sw, sh, rot, turned, tw, th);
            double footW = q ? L.sheetH : L.sheetW, footH = q ? L.sheetW : L.sheetH;
            double xmm = 0, ymm = 0;
            if (s.centre && pageW > 0 && pageH > 0) {
                xmm = std::max(0.0, (pageW - footW) / 2); ymm = std::max(0.0, (pageH - footH) / 2);
            }
            int x = (int)std::lround((xmm - offX) * pmx), y = (int)std::lround((ymm - offY) * pmy);
            drawBits(dc, x, y, (int)std::lround(footW * pmx), (int)std::lround(footH * pmy), turned, tw, th);
        } else {
            // one picture fitted to the printable area at 4:3
            std::vector<uint32_t> turned; int tw = 0, th = 0;
            rotatePicture(j.px, j.w, j.h, rot, turned, tw, th);
            int pw = GetDeviceCaps(dc, HORZRES), ph = GetDeviceCaps(dc, VERTRES);
            int mx = pw * s.marginPercent / 100, my = ph * s.marginPercent / 100;
            int aw = pw - 2 * mx, ah = ph - 2 * my;
            double asp = q ? 3.0 / 4.0 : 4.0 / 3.0;
            int dw = aw, dh = (int)(aw / asp);
            if (dh > ah) { dh = ah; dw = (int)(ah * asp); }
            drawBits(dc, (pw - dw) / 2, (ph - dh) / 2, dw, dh, turned, tw, th);
        }
        if (EndPage(dc) <= 0) ok = false;
    } else ok = false;
    if (ok) EndDoc(dc); else AbortDoc(dc);
    DeleteDC(dc);
    return ok ? L"印刷しました" : L"印刷に失敗しました";
}

} // namespace pc2
