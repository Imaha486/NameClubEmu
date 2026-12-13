// PrintClubEmu2 - camera tuning and sheet margin windows
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "dialogs_win32.h"
#include <commctrl.h>
#include <cstdio>
#include <cwchar>

namespace pc2 {

namespace {

HFONT messageFont()
{
    NONCLIENTMETRICSW ncm{}; ncm.cbSize = sizeof ncm;
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0)) return CreateFontIndirectW(&ncm.lfMessageFont);
    return nullptr;
}

// ---------------------------------------------------------------------------
// camera tuning
// ---------------------------------------------------------------------------
enum { kIdCapture = 4000, kIdSoft, kIdCcd, kIdFlip, kIdDefaults, kSliderBase = 4100 };
enum Slider { SL_BRIGHT, SL_CONTRAST, SL_SAT, SL_R, SL_G, SL_B, SL_SOFTNESS, SL_NOISE, SL_BLEED, SL_SCAN, SL_COUNT };
struct SliderSpec { const wchar_t* label; int lo, hi; bool ccdOnly; };
const SliderSpec kSliders[SL_COUNT] = {
    { L"明るさ", -100, 100, false }, { L"コントラスト", -100, 100, false }, { L"色の濃さ", -100, 100, false },
    { L"赤", 50, 150, false }, { L"緑", 50, 150, false }, { L"青", 50, 150, false },
    { L"画質の甘さ", 0, 100, true }, { L"ノイズ", 0, 100, true }, { L"色のにじみ", 0, 100, true }, { L"走査線", 0, 100, true },
};
struct SoftChoice { const wchar_t* label; int w, h; };
const SoftChoice kSoft[] = {
    { L"なし（そのまま）", 0, 0 }, { L"QVGA 320×240（当時相当）", 320, 240 },
    { L"256×192", 256, 192 }, { L"160×120（かなり粗い）", 160, 120 },
};
const int kSoftCount = (int)(sizeof kSoft / sizeof kSoft[0]);
const int kPrevX = 14, kPrevY = 14, kPrevW = 400, kPrevH = 300;

int& field(CameraTune& t, int i)
{
    switch (i) {
    case SL_BRIGHT: return t.brightness; case SL_CONTRAST: return t.contrast; case SL_SAT: return t.saturation;
    case SL_R: return t.gainR; case SL_G: return t.gainG; case SL_B: return t.gainB;
    case SL_SOFTNESS: return t.ccdStrength; case SL_NOISE: return t.ccdNoise; case SL_BLEED: return t.ccdBleed;
    default: return t.ccdScanlines;
    }
}

struct Tune {
    CameraTuneHooks h;
    HWND wnd = nullptr, slider[SL_COUNT]{}, value[SL_COUNT]{}, label[SL_COUNT]{};
    HWND capture = nullptr, soft = nullptr, ccd = nullptr, flip = nullptr, info = nullptr;
    HFONT font = nullptr;
    std::vector<CameraTuneHooks::Mode> modes;
    std::vector<uint32_t> pic; int pw = 0, ph = 0;
    bool done = false, changed = false;
};
Tune* g_tune = nullptr;

void fillCaptureList(Tune& t)
{
    t.modes = t.h.modes ? t.h.modes() : std::vector<CameraTuneHooks::Mode>{};
    SendMessageW(t.capture, CB_RESETCONTENT, 0, 0);
    SendMessageW(t.capture, CB_ADDSTRING, 0, (LPARAM)L"自動（640×480 に近いもの）");
    int sel = 0;
    for (size_t i = 0; i < t.modes.size(); i++) {
        wchar_t b[64];
        if (t.modes[i].fps > 0) swprintf(b, 64, L"%d × %d  (%d fps)", t.modes[i].w, t.modes[i].h, t.modes[i].fps);
        else swprintf(b, 64, L"%d × %d", t.modes[i].w, t.modes[i].h);
        SendMessageW(t.capture, CB_ADDSTRING, 0, (LPARAM)b);
        if (t.modes[i].w == *t.h.captureW && t.modes[i].h == *t.h.captureH) sel = (int)i + 1;
    }
    SendMessageW(t.capture, CB_SETCURSEL, (WPARAM)sel, 0);
}

void refresh(Tune& t)
{
    CameraTune& c = *t.h.tune;
    for (int i = 0; i < SL_COUNT; i++) {
        wchar_t b[16]; int v = field(c, i);
        if (i >= SL_R && i <= SL_B) swprintf(b, 16, L"%d%%", v);
        else if (i >= SL_SOFTNESS) swprintf(b, 16, L"%d", v);
        else swprintf(b, 16, L"%+d", v);
        SetWindowTextW(t.value[i], b);
        if (kSliders[i].ccdOnly) { EnableWindow(t.slider[i], c.ccd); EnableWindow(t.label[i], c.ccd); EnableWindow(t.value[i], c.ccd); }
    }
    if (t.h.info) SetWindowTextW(t.info, t.h.info().c_str());
}

void changed(Tune& t) { if (t.h.apply) t.h.apply(); t.changed = true; refresh(t); }

LRESULT CALLBACK tuneProc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    Tune* t = g_tune;
    switch (msg) {
    case WM_TIMER:
        if (t) {
            if (t->h.frame && t->h.frame(t->pic, t->pw, t->ph)) {
                RECT r{ kPrevX, kPrevY, kPrevX + kPrevW, kPrevY + kPrevH };
                InvalidateRect(w, &r, FALSE);
            }
            if (t->modes.empty() && t->h.modes && !t->h.modes().empty()) fillCaptureList(*t);   // the camera has opened
            if (t->h.info) { wchar_t cur[160]; GetWindowTextW(t->info, cur, 160); std::wstring n = t->h.info(); if (n != cur) SetWindowTextW(t->info, n.c_str()); }
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(w, &ps);
        RECT r{ kPrevX, kPrevY, kPrevX + kPrevW, kPrevY + kPrevH };
        if (t && t->pw > 0 && t->ph > 0) {
            // mirrored, as the game shows the camera
            std::vector<uint32_t> m(t->pic.size());
            for (int y = 0; y < t->ph; y++)
                for (int x = 0; x < t->pw; x++) m[(size_t)y * t->pw + x] = t->pic[(size_t)y * t->pw + (t->pw - 1 - x)];
            BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = t->pw; bi.bmiHeader.biHeight = -t->ph; bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
            SetStretchBltMode(dc, COLORONCOLOR);
            StretchDIBits(dc, r.left, r.top, kPrevW, kPrevH, 0, 0, t->pw, t->ph, m.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
        } else {
            FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
            SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
            if (t && t->font) SelectObject(dc, t->font);
            DrawTextW(dc, L"カメラの映像を待っています…", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        EndPaint(w, &ps);
        return 0; }
    case WM_HSCROLL:
        if (t) for (int i = 0; i < SL_COUNT; i++)
            if (t->slider[i] == (HWND)lp) { field(*t->h.tune, i) = (int)SendMessageW((HWND)lp, TBM_GETPOS, 0, 0); changed(*t); break; }
        return 0;
    case WM_COMMAND: {
        if (!t) break;
        int id = LOWORD(wp);
        CameraTune& c = *t->h.tune;
        if (id == kIdCcd) { c.ccd = SendMessageW(t->ccd, BM_GETCHECK, 0, 0) == BST_CHECKED; changed(*t); return 0; }
        if (id == kIdFlip) { c.flipV = SendMessageW(t->flip, BM_GETCHECK, 0, 0) == BST_CHECKED; changed(*t); return 0; }
        if (id == kIdSoft && HIWORD(wp) == CBN_SELCHANGE) {
            int s = (int)SendMessageW(t->soft, CB_GETCURSEL, 0, 0);
            if (s >= 0 && s < kSoftCount) { c.softW = kSoft[s].w; c.softH = kSoft[s].h; changed(*t); }
            return 0;
        }
        if (id == kIdCapture && HIWORD(wp) == CBN_SELCHANGE) {
            int s = (int)SendMessageW(t->capture, CB_GETCURSEL, 0, 0);
            if (s == 0) { *t->h.captureW = 0; *t->h.captureH = 0; }
            else if (s - 1 < (int)t->modes.size()) { *t->h.captureW = t->modes[(size_t)s - 1].w; *t->h.captureH = t->modes[(size_t)s - 1].h; }
            t->changed = true;
            if (t->h.restart) t->h.restart();
            return 0;
        }
        if (id == kIdDefaults) {
            CameraTune d; d.flipV = c.flipV;            // the flip belongs to the camera, not the look
            c = d;
            for (int i = 0; i < SL_COUNT; i++) SendMessageW(t->slider[i], TBM_SETPOS, TRUE, field(c, i));
            SendMessageW(t->ccd, BM_SETCHECK, BST_UNCHECKED, 0);
            SendMessageW(t->soft, CB_SETCURSEL, 0, 0);
            changed(*t);
            return 0;
        }
        if (id == IDOK || id == IDCANCEL) { DestroyWindow(w); return 0; }
        break; }
    case WM_CLOSE: DestroyWindow(w); return 0;
    case WM_DESTROY: if (t) t->done = true; return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

// ---------------------------------------------------------------------------
// margins
// ---------------------------------------------------------------------------
const int kFields = 8, kEditBase = 3000, kMarginDefaults = 3100;
const wchar_t* const kFieldLabels[kFields] = {
    L"上の余白", L"下の余白", L"左の余白", L"右の余白", L"写真の横の間隔", L"写真の縦の間隔",
    L"印刷位置の補正・横 (+で右へ)", L"印刷位置の補正・縦 (+で下へ)" };
struct Margin {
    HWND wnd = nullptr, edit[kFields]{}, info = nullptr;
    HFONT font = nullptr;
    SheetLayout L;
    double v[kFields]{};
    bool done = false, accepted = false;
};
Margin* g_margin = nullptr;

void toValues(const SheetLayout& L, double v[kFields])
{
    v[0] = L.marginT; v[1] = L.marginB; v[2] = L.marginL; v[3] = L.marginR;
    v[4] = L.gapX; v[5] = L.gapY; v[6] = L.offsetX; v[7] = L.offsetY;
}
void fromValues(SheetLayout& L, const double v[kFields])
{
    L.marginT = v[0]; L.marginB = v[1]; L.marginL = v[2]; L.marginR = v[3];
    L.gapX = v[4]; L.gapY = v[5]; L.offsetX = v[6]; L.offsetY = v[7];
}
void setNumber(HWND e, double v)
{
    wchar_t b[32]; swprintf(b, 32, L"%.2f", v);
    size_t n = wcslen(b);
    while (n > 0 && b[n - 1] == L'0') b[--n] = 0;
    if (n > 0 && b[n - 1] == L'.') b[--n] = 0;
    SetWindowTextW(e, b);
}
bool readFields(Margin& d, double v[kFields])
{
    for (int i = 0; i < kFields; i++) {
        wchar_t b[64]{}; GetWindowTextW(d.edit[i], b, 64);
        wchar_t* end = nullptr; v[i] = wcstod(b, &end);
        if (end == b) return false;
        while (*end == L' ') end++;
        if (*end) return false;
        if (i < 6 && v[i] < 0) return false;
    }
    return true;
}
bool refreshInfo(Margin& d)
{
    double v[kFields];
    if (!readFields(d, v)) { SetWindowTextW(d.info, L"数値を正しく入力してください（余白と間隔は 0 以上）"); return false; }
    SheetLayout L = d.L; fromValues(L, v);
    double cw, ch; bool ok = L.cellSize(cw, ch);
    wchar_t b[160];
    if (ok) swprintf(b, 160, L"写真 1 枚のサイズ： %.1f × %.1f mm（%d × %d 面）", cw, ch, L.cols, L.rows);
    else swprintf(b, 160, L"余白と間隔が大きすぎて写真が入りません");
    SetWindowTextW(d.info, b);
    return ok;
}
LRESULT CALLBACK marginProc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    Margin* d = g_margin;
    switch (msg) {
    case WM_COMMAND: {
        if (!d) break;
        int id = LOWORD(wp);
        if (id >= kEditBase && id < kEditBase + kFields && HIWORD(wp) == EN_CHANGE) { refreshInfo(*d); return 0; }
        if (id == IDOK) {
            if (!refreshInfo(*d) || !readFields(*d, d->v)) { MessageBeep(MB_ICONWARNING); return 0; }
            d->accepted = true; DestroyWindow(w); return 0;
        }
        if (id == IDCANCEL) { DestroyWindow(w); return 0; }
        if (id == kMarginDefaults) {
            SheetLayout def = d->L; if (d->L.cards) def.applyCards(d->L.cards, d->L.sourceAspect); else def.applySplit(d->L.split, d->L.splitWide);
            def.offsetX = def.offsetY = 0;
            double v[kFields]; toValues(def, v);
            for (int i = 0; i < kFields; i++) setNumber(d->edit[i], v[i]);
            refreshInfo(*d);
            return 0;
        }
        break; }
    case WM_CLOSE: DestroyWindow(w); return 0;
    case WM_DESTROY: if (d) d->done = true; return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

HWND makeChild(HWND parent, HFONT font, const wchar_t* cls, const wchar_t* text, DWORD st, int x, int y, int w, int h, int id)
{
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | st, x, y, w, h, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    if (font) SendMessageW(c, WM_SETFONT, (WPARAM)font, FALSE);
    return c;
}

// runs a window until it is destroyed, with the owner disabled
bool runModal(HWND owner, HWND wnd, const bool& done)
{
    EnableWindow(owner, FALSE);
    ShowWindow(wnd, SW_SHOW);
    MSG m; bool quit = false;
    while (!done) {
        BOOL r = GetMessageW(&m, nullptr, 0, 0);
        if (r == 0) { quit = true; break; }
        if (r < 0) break;
        if (!IsDialogMessageW(wnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    if (!done && IsWindow(wnd)) DestroyWindow(wnd);
    if (quit) PostQuitMessage((int)m.wParam);
    return !quit;
}

HWND makeWindow(const wchar_t* cls, WNDPROC proc, const wchar_t* title, HWND owner, int cw, int ch)
{
    static int registered = 0;
    WNDCLASSEXW wc{ sizeof wc };
    if (!GetClassInfoExW(GetModuleHandleW(nullptr), cls, &wc)) {
        wc = WNDCLASSEXW{ sizeof wc };
        wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = cls;
        RegisterClassExW(&wc);
        registered++;
    }
    RECT rc{ 0, 0, cw, ch };
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectEx(&rc, style, FALSE, WS_EX_DLGMODALFRAME);
    int ww = rc.right - rc.left, wh = rc.bottom - rc.top;
    RECT o{}; GetWindowRect(owner, &o);
    RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = o.left + ((o.right - o.left) - ww) / 2, y = o.top + ((o.bottom - o.top) - wh) / 2;
    if (x + ww > work.right) x = work.right - ww;
    if (y + wh > work.bottom) y = work.bottom - wh;
    if (x < work.left) x = work.left;
    if (y < work.top) y = work.top;
    return CreateWindowExW(WS_EX_DLGMODALFRAME, cls, title, style, x, y, ww, wh, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
}

} // namespace

bool showCameraTune(const CameraTuneHooks& hooks)
{
    if (!hooks.tune || !hooks.captureW || !hooks.captureH) return false;
    INITCOMMONCONTROLSEX icc{ sizeof icc, ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    Tune t; t.h = hooks; g_tune = &t;
    t.font = messageFont();
    const int cw = kPrevX + kPrevW + 16 + 440, ch = 14 + 26 * 4 + SL_COUNT * 28 + 60 + 50;
    t.wnd = makeWindow(L"PrintClubEmu2CameraTune", tuneProc, L"カメラの画質調整", hooks.owner, cw, ch < kPrevH + 120 ? kPrevH + 120 : ch);
    if (!t.wnd) { g_tune = nullptr; if (t.font) DeleteObject(t.font); return false; }
    HWND w = t.wnd; HFONT f = t.font;
    CameraTune& c = *hooks.tune;
    const int lx = kPrevX + kPrevW + 16;
    makeChild(w, f, L"STATIC", L"左の映像は、ゲームの撮影画面と同じく鏡のように左右反転しています。閉じると設定を保存します。",
              0, kPrevX, kPrevY + kPrevH + 10, kPrevW, 60, -1);
    int y = 14;
    makeChild(w, f, L"STATIC", L"キャプチャ解像度", SS_RIGHT, lx, y + 4, 130, 20, -1);
    t.capture = makeChild(w, f, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, lx + 138, y, 280, 300, kIdCapture);
    fillCaptureList(t);
    y += 30;
    makeChild(w, f, L"STATIC", L"ソフトで縮小", SS_RIGHT, lx, y + 4, 130, 20, -1);
    t.soft = makeChild(w, f, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, lx + 138, y, 280, 200, kIdSoft);
    int ss = 0;
    for (int i = 0; i < kSoftCount; i++) { SendMessageW(t.soft, CB_ADDSTRING, 0, (LPARAM)kSoft[i].label); if (kSoft[i].w == c.softW && kSoft[i].h == c.softH) ss = i; }
    SendMessageW(t.soft, CB_SETCURSEL, (WPARAM)ss, 0);
    y += 30;
    t.flip = makeChild(w, f, L"BUTTON", L"上下反転（逆さまに映るカメラ用）", BS_AUTOCHECKBOX | WS_TABSTOP, lx + 20, y, 400, 22, kIdFlip);
    SendMessageW(t.flip, BM_SETCHECK, c.flipV ? BST_CHECKED : BST_UNCHECKED, 0);
    y += 26;
    t.info = makeChild(w, f, L"STATIC", L"", 0, lx + 20, y, 400, 20, -1);
    y += 26;
    for (int i = 0; i < SL_COUNT; i++) {
        if (i == SL_SOFTNESS) {
            t.ccd = makeChild(w, f, L"BUTTON", L"アナログCCDカメラ風に画質を落とす", BS_AUTOCHECKBOX | WS_TABSTOP, lx + 20, y, 400, 22, kIdCcd);
            SendMessageW(t.ccd, BM_SETCHECK, c.ccd ? BST_CHECKED : BST_UNCHECKED, 0);
            y += 26;
        }
        t.label[i] = makeChild(w, f, L"STATIC", kSliders[i].label, SS_RIGHT, lx, y + 4, 130, 20, -1);
        t.slider[i] = makeChild(w, f, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, lx + 134, y, 230, 24, kSliderBase + i);
        SendMessageW(t.slider[i], TBM_SETRANGE, TRUE, MAKELPARAM(kSliders[i].lo, kSliders[i].hi));
        SendMessageW(t.slider[i], TBM_SETPOS, TRUE, field(c, i));
        t.value[i] = makeChild(w, f, L"STATIC", L"", 0, lx + 370, y + 4, 50, 20, -1);
        y += 28;
    }
    RECT cr; GetClientRect(w, &cr);
    makeChild(w, f, L"BUTTON", L"既定に戻す", WS_TABSTOP | BS_PUSHBUTTON, lx + 20, cr.bottom - 44, 130, 30, kIdDefaults);
    makeChild(w, f, L"BUTTON", L"閉じる", WS_TABSTOP | BS_DEFPUSHBUTTON, cr.right - 130, cr.bottom - 44, 116, 30, IDOK);
    refresh(t);
    if (hooks.apply) hooks.apply();
    SetTimer(w, 1, 33, nullptr);
    runModal(hooks.owner, w, t.done);
    if (t.font) DeleteObject(t.font);
    g_tune = nullptr;
    return t.changed;
}

bool showMarginDialog(HWND owner, SheetLayout& L)
{
    Margin d; d.L = L; g_margin = &d;
    d.font = messageFont();
    const int cw = 440, ch = 76 + kFields * 30 + 100;
    d.wnd = makeWindow(L"PrintClubEmu2Margins", marginProc, L"余白と印刷位置の調整", owner, cw, ch);
    if (!d.wnd) { g_margin = nullptr; if (d.font) DeleteObject(d.font); return false; }
    makeChild(d.wnd, d.font, L"STATIC",
              L.cards ? L"用紙（保存される画像と同じ向き）を基準に mm で指定します。名刺1枚の枠の大きさは余白と間隔から自動で決まります。印刷位置の補正はプリンターへの出力だけに効きます。" :
              L"台紙（140×100mm 横。保存される画像と同じ向き）を基準に mm で指定します。写真のサイズは余白と間隔から自動で決まります。印刷位置の補正はプリンターへの出力だけに効きます。",
              0, 14, 10, cw - 28, 54, -1);
    double v[kFields]; toValues(L, v);
    int y = 72;
    for (int i = 0; i < kFields; i++) {
        if (i == 6) y += 8;
        makeChild(d.wnd, d.font, L"STATIC", kFieldLabels[i], SS_RIGHT, 14, y + 3, 250, 20, -1);
        d.edit[i] = makeChild(d.wnd, d.font, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_RIGHT | ES_AUTOHSCROLL, 274, y, 90, 24, kEditBase + i);
        makeChild(d.wnd, d.font, L"STATIC", L"mm", 0, 370, y + 3, 40, 20, -1);
        setNumber(d.edit[i], v[i]);
        y += 30;
    }
    d.info = makeChild(d.wnd, d.font, L"STATIC", L"", 0, 14, y + 6, cw - 28, 20, -1);
    refreshInfo(d);
    makeChild(d.wnd, d.font, L"BUTTON", L"既定に戻す", WS_TABSTOP | BS_PUSHBUTTON, 14, ch - 44, 120, 30, kMarginDefaults);
    makeChild(d.wnd, d.font, L"BUTTON", L"OK", WS_TABSTOP | BS_DEFPUSHBUTTON, cw - 214, ch - 44, 96, 30, IDOK);
    makeChild(d.wnd, d.font, L"BUTTON", L"キャンセル", WS_TABSTOP | BS_PUSHBUTTON, cw - 110, ch - 44, 96, 30, IDCANCEL);
    SetFocus(d.edit[0]);
    runModal(owner, d.wnd, d.done);
    if (d.font) DeleteObject(d.font);
    g_margin = nullptr;
    if (d.accepted) fromValues(L, d.v);
    return d.accepted;
}

} // namespace pc2
