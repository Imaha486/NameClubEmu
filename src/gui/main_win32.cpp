// PrintClubEmu2 - Windows front-end (Win32 + GDI, no external libraries)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Keys (same layout as the original PrintClubEmu):
//   5 coin   1 start   arrows move   Enter OK   BackSpace cancel
//   F1 service   F2 test   F3 reset
// The picture "MEMORY IN" captured by the game is printed on the Windows
// default printer when the game sends PRINT to the video printer.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <mmsystem.h>
#include <algorithm>
#include <memory>
#include <thread>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>
#include "../stv/stv.h"
#include "../stv/romset.h"
#include "../version.h"
#include "../pc2/pc2board.h"
#include "../util/png.h"
#include "../util/winperf.h"
#include "webcam.h"
#include "picture.h"
#include "printer_win32.h"
#include "dialogs_win32.h"
#include "../pc2/sj1.h"
#include "../nc/ncboard.h"
#include "../stv/comp5838.h"

// One source, two programs: PrintClubEmu2 (Print Club 2) and, built with
// -DNAMECLUB, NameClubEmu (Name Club: light pen on the mouse, card printer).
#ifdef NAMECLUB
#define APP_W L"NameClubEmu"
#define APP_VERSION_W L"0.3.2"
#else
#define APP_W L"PrintClubEmu2"
#define APP_VERSION_W PC2_VERSION_WTEXT
#endif

using namespace pc2;

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------
static std::string toUtf8(const std::wstring& w)
{
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

static std::wstring exeDir()
{
    wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::wstring s = p; size_t k = s.find_last_of(L"\\/");
    return k == std::wstring::npos ? L"." : s.substr(0, k);
}

static bool fileExists(const std::wstring& p)
{
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// ---------------------------------------------------------------------------
// settings (PrintClubEmu2.ini next to the executable)
// ---------------------------------------------------------------------------
struct Config {
    std::wstring bios, romDir, film;
    std::wstring game;             // set name chosen in the game menu
    int scale = 2;
    bool sound = true;
    bool powerSave = false;        // sleep between frames (else keep the core busy so it stays at full clock)
    std::wstring camera;           // webcam name; "-" = test picture; empty = first camera
    int captureW = 0, captureH = 0;   // capture size asked of the camera (0 = automatic)
    CameraTune cam;                // picture adjustment
    PrintSettings print;           // printer, sheet layout and image saving

    std::wstring ini() const { return exeDir() + L"\\" APP_W L".ini"; }
    std::wstring get(const wchar_t* k, const wchar_t* def = L"", const wchar_t* sec = APP_W) const {
        wchar_t b[1024]; GetPrivateProfileStringW(sec, k, def, b, 1024, ini().c_str()); return b;
    }
    void put(const wchar_t* k, const std::wstring& v, const wchar_t* sec = APP_W) const { WritePrivateProfileStringW(sec, k, v.c_str(), ini().c_str()); }
    int geti(const wchar_t* sec, const wchar_t* k, int def) const { return _wtoi(get(k, std::to_wstring(def).c_str(), sec).c_str()); }
    double getd(const wchar_t* sec, const wchar_t* k, double def) const {
        std::wstring v = get(k, L"", sec); if (v.empty()) return def; return _wtof(v.c_str());
    }
    void puti(const wchar_t* sec, const wchar_t* k, int v) const { put(k, std::to_wstring(v), sec); }
    void putd(const wchar_t* sec, const wchar_t* k, double v) const { wchar_t b[32]; swprintf(b, 32, L"%.2f", v); put(k, b, sec); }
    void load() {
        bios = get(L"Bios"); romDir = get(L"RomFolder"); film = get(L"Film"); game = get(L"Game");
        scale = _wtoi(get(L"Scale", L"2").c_str()); if (scale < 1 || scale > 4) scale = 2;
        sound = _wtoi(get(L"Sound", L"1").c_str()) != 0;
        powerSave = _wtoi(get(L"PowerSave", L"0").c_str()) != 0;
        camera = get(L"Camera");
        const wchar_t* C = L"Camera";
        captureW = geti(C, L"CaptureWidth", 0); captureH = geti(C, L"CaptureHeight", 0);
        cam.brightness = geti(C, L"Brightness", 0); cam.contrast = geti(C, L"Contrast", 0); cam.saturation = geti(C, L"Saturation", 0);
        cam.gainR = geti(C, L"GainR", 100); cam.gainG = geti(C, L"GainG", 100); cam.gainB = geti(C, L"GainB", 100);
        cam.softW = geti(C, L"SoftWidth", 0); cam.softH = geti(C, L"SoftHeight", 0);
        cam.flipV = geti(C, L"FlipVertical", 0) != 0;
        cam.ccd = geti(C, L"Ccd", 0) != 0;
        cam.ccdStrength = geti(C, L"CcdStrength", 60); cam.ccdNoise = geti(C, L"CcdNoise", 35);
        cam.ccdBleed = geti(C, L"CcdBleed", 60); cam.ccdScanlines = geti(C, L"CcdScanlines", 15);
        const wchar_t* P = L"Printer";
#ifdef NAMECLUB
        print.print = _wtoi(get(L"Print", L"0").c_str()) != 0;     // trial version: save the card as PNG, print only when asked
#else
        print.print = _wtoi(get(L"Print", L"1").c_str()) != 0;
#endif
        print.saveImage = _wtoi(get(L"SavePng", L"1").c_str()) != 0;
        print.printer = get(L"Device", L"", P);
        print.showDialog = geti(P, L"ShowDialog", 0) != 0;
        print.copies = geti(P, L"Copies", 1); if (print.copies < 1) print.copies = 1;
        print.paper = (Paper)geti(P, L"Paper", 1);
        print.rotation = geti(P, L"Rotate", -1);
        print.centre = geti(P, L"Centre", 1) != 0;
        print.marginPercent = geti(P, L"MarginPercent", 5);
        SheetLayout& L = print.layout;
        L.applySplit(geti(P, L"Split", 16), geti(P, L"SplitWide", 0) != 0);
#ifdef NAMECLUB
        L.tiled = geti(P, L"Tiled", 0) != 0;        // a card is one picture, not a sticker sheet
#else
        L.tiled = geti(P, L"Tiled", 1) != 0;
#endif
        L.fit = geti(P, L"CellFit", SheetLayout::Packed);
        L.aspectPercent = geti(P, L"AspectPercent", 95);
        if (L.aspectPercent < 50 || L.aspectPercent > 150) L.aspectPercent = 95;
        L.guides = geti(P, L"Guides", 0) != 0;
        L.marginT = getd(P, L"MarginTop", L.marginT); L.marginB = getd(P, L"MarginBottom", L.marginB);
        L.marginL = getd(P, L"MarginLeft", L.marginL); L.marginR = getd(P, L"MarginRight", L.marginR);
        L.gapX = getd(P, L"GapX", 0); L.gapY = getd(P, L"GapY", 0);
        L.offsetX = getd(P, L"OffsetX", 0); L.offsetY = getd(P, L"OffsetY", 0);
        double cw, ch; if (!L.cellSize(cw, ch)) L.applySplit(L.split, L.splitWide);
#ifdef NAMECLUB
        // name cards: 1, 6 or 10 (A4) cards of 91 x 55 mm; margins and gaps can be tuned afterwards
        const double cardAspect = (double)NcBoard::kCardW / NcBoard::kCardH;
        int cards = geti(P, L"Cards", 0);
        const bool fresh = cards != 1 && cards != 6 && cards != 10;
        L.applyCards(fresh ? 6 : cards, cardAspect);
        if (fresh) print.paper = Paper::A4;
        else {
            L.marginT = getd(P, L"MarginTop", L.marginT); L.marginB = getd(P, L"MarginBottom", L.marginB);
            L.marginL = getd(P, L"MarginLeft", L.marginL); L.marginR = getd(P, L"MarginRight", L.marginR);
            L.gapX = getd(P, L"GapX", 0); L.gapY = getd(P, L"GapY", 0);
            if (!L.cellSize(cw, ch)) L.applyCards(L.cards, cardAspect);
        }
#endif
    }
    void save() const {
        put(L"Bios", bios); put(L"RomFolder", romDir); put(L"Film", film); put(L"Game", game);
        put(L"Scale", std::to_wstring(scale));
        put(L"Print", print.print ? L"1" : L"0"); put(L"SavePng", print.saveImage ? L"1" : L"0");
        put(L"Sound", sound ? L"1" : L"0");
        put(L"PowerSave", powerSave ? L"1" : L"0");
        put(L"Camera", camera);
        const wchar_t* C = L"Camera";
        puti(C, L"CaptureWidth", captureW); puti(C, L"CaptureHeight", captureH);
        puti(C, L"Brightness", cam.brightness); puti(C, L"Contrast", cam.contrast); puti(C, L"Saturation", cam.saturation);
        puti(C, L"GainR", cam.gainR); puti(C, L"GainG", cam.gainG); puti(C, L"GainB", cam.gainB);
        puti(C, L"SoftWidth", cam.softW); puti(C, L"SoftHeight", cam.softH);
        puti(C, L"FlipVertical", cam.flipV); puti(C, L"Ccd", cam.ccd);
        puti(C, L"CcdStrength", cam.ccdStrength); puti(C, L"CcdNoise", cam.ccdNoise);
        puti(C, L"CcdBleed", cam.ccdBleed); puti(C, L"CcdScanlines", cam.ccdScanlines);
        const wchar_t* P = L"Printer";
        put(L"Device", print.printer, P);
        puti(P, L"ShowDialog", print.showDialog); puti(P, L"Copies", print.copies);
        puti(P, L"Paper", (int)print.paper); puti(P, L"Rotate", print.rotation);
        puti(P, L"Centre", print.centre); puti(P, L"MarginPercent", print.marginPercent);
        const SheetLayout& L = print.layout;
        puti(P, L"Split", L.split); puti(P, L"SplitWide", L.splitWide); puti(P, L"Tiled", L.tiled);
        puti(P, L"CellFit", L.fit); puti(P, L"AspectPercent", L.aspectPercent); puti(P, L"Guides", L.guides);
        putd(P, L"MarginTop", L.marginT); putd(P, L"MarginBottom", L.marginB);
        putd(P, L"MarginLeft", L.marginL); putd(P, L"MarginRight", L.marginR);
        puti(P, L"Cards", L.cards);
        putd(P, L"GapX", L.gapX); putd(P, L"GapY", L.gapY);
        putd(P, L"OffsetX", L.offsetX); putd(P, L"OffsetY", L.offsetY);
    }
};

// ---------------------------------------------------------------------------
// sound output (waveOut, 44.1kHz stereo). The emulation is paced by the sound
// card: a new frame runs only when fewer than kAhead blocks are queued.
// ---------------------------------------------------------------------------
struct AudioOut {
    static const int kBlocks = 8, kAhead = 3;
    HWAVEOUT h = nullptr;
    HANDLE ev = nullptr;
    WAVEHDR hdr[kBlocks]{};
    std::vector<int16_t> buf[kBlocks];
    int next = 0;

    bool open() {
        WAVEFORMATEX wf{}; wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = 44100;
        wf.wBitsPerSample = 16; wf.nBlockAlign = 4; wf.nAvgBytesPerSec = 44100 * 4;
        ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (waveOutOpen(&h, WAVE_MAPPER, &wf, (DWORD_PTR)ev, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) { h = nullptr; return false; }
        return true;
    }
    int queued() const {
        int n = 0;
        for (const auto& w : hdr) if ((w.dwFlags & WHDR_PREPARED) && !(w.dwFlags & WHDR_DONE)) n++;
        return n;
    }
    void submit(const int16_t* p, size_t n) {
        if (!h || !n) return;
        WAVEHDR& w = hdr[next];
        if (w.dwFlags & WHDR_PREPARED) {
            if (!(w.dwFlags & WHDR_DONE)) return;               // all blocks busy: drop
            waveOutUnprepareHeader(h, &w, sizeof w);
        }
        buf[next].assign(p, p + n);
        w = WAVEHDR{};
        w.lpData = (LPSTR)buf[next].data(); w.dwBufferLength = (DWORD)(n * 2);
        waveOutPrepareHeader(h, &w, sizeof w);
        waveOutWrite(h, &w, sizeof w);
        next = (next + 1) % kBlocks;
    }
    void close() {
        if (!h) return;
        waveOutReset(h);
        for (auto& w : hdr) if (w.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(h, &w, sizeof w);
        waveOutClose(h); h = nullptr;
    }
};
static AudioOut g_audio;

// ---------------------------------------------------------------------------
// emulated machine
// ---------------------------------------------------------------------------
struct Machine {
    std::unique_ptr<Vdp2Async> render;     // VDP2 on a worker thread (declared first: destroyed last)
    std::unique_ptr<Stv> stv;
    std::unique_ptr<Pc2Board> board;
    std::unique_ptr<NcBoard> nc;           // Name Club only: card printer board
    std::unique_ptr<Comp5838> chip;        // Name Club only: data chip on the cartridge
    const GameInfo* game = nullptr;
    std::wstring eepromPath, filmPath;
    std::vector<uint32_t> capture; int capW = 0, capH = 0;
};

static Config g_cfg;
static std::unique_ptr<Machine> g_m;
static HWND g_wnd;
static bool g_paused = false;
static bool g_keys[256];
static std::wstring g_status;
static std::unique_ptr<WebCam> g_cam;     // created in wWinMain (it owns a worker thread)
static std::vector<std::wstring> g_camNames;
static std::vector<std::wstring> g_printers;
static std::vector<uint32_t> g_camFrame; static int g_camW = 0, g_camH = 0; static uint32_t g_camSerial = 0;

// Tell the camera thread which device to use. The device itself is opened
// only while the game shows the camera picture (see feedCamera).
static void openCamera()
{
    g_camNames = WebCam::listDevices();
    if (!g_cam) return;
    if (g_cfg.camera == L"-" || g_camNames.empty()) { g_cam->select(-1, L""); return; }
    int idx = 0;
    for (size_t i = 0; i < g_camNames.size(); i++) if (g_camNames[i] == g_cfg.camera) idx = (int)i;
    g_cam->select(idx, g_camNames[idx], g_cfg.captureW, g_cfg.captureH);
    g_cam->setTune(g_cfg.cam);
}

// Once per frame: switch the webcam on/off and pass the newest picture to the
// board. The camera runs
//  * while the game shows the camera picture (and 3 s after), and
//  * from a coin until the shot is finished, so that it has warmed up (many
//    cameras send dark frames for a second or two after they start) before
//    the shooting screen appears. Without a shot it stops after 5 minutes.
// While the camera is starting (or failed) the game sees a black picture;
// with no camera chosen it sees the test picture.
static void feedCamera()
{
    static ULONGLONG warmUntil = 0;
    static uint32_t warmShots = 0;
    static bool prevWanted = false;
    if (!g_cam) return;
    if (!g_m) { g_cam->want(false); return; }
    bool useCam = g_cfg.camera != L"-" && !g_camNames.empty();
    if (!useCam) { g_cam->want(false); g_m->board->clearCamera(); return; }
    ULONGLONG now = GetTickCount64();
    if (g_keys['5'] || g_keys[VK_NUMPAD5]) { warmUntil = now + 5 * 60 * 1000; warmShots = g_m->board->captureCount(); }
    bool wanted = g_m->board->cameraWanted();
    if (prevWanted && !wanted && g_m->board->captureCount() != warmShots) warmUntil = 0;   // shot finished
    prevWanted = wanted;
    g_cam->want(wanted || now < warmUntil);
    if (g_cam->latest(g_camFrame, g_camW, g_camH, g_camSerial) && g_camW > 0)
        g_m->board->setCameraFrame(g_camFrame.data(), g_camW, g_camH);
    if (g_cam->state() != WebCam::State::Running) {
        static const uint32_t black[16] = {};
        g_m->board->setCameraFrame(black, 4, 4);
    }
    static bool failShown = false;
    bool failed = g_cam->state() == WebCam::State::Failed;
    if (failed && !failShown) g_status = g_cam->lastError();
    failShown = failed;
}

static const wchar_t* cameraStateText()
{
    if (g_cfg.camera == L"-" || g_camNames.empty() || !g_cam) return L"テスト画像";
    switch (g_cam->state()) {
    case WebCam::State::Off: return L"待機";
    case WebCam::State::Starting: return L"起動中";
    case WebCam::State::Running: return L"動作中";
    default: return L"エラー";
    }
}

static int g_printCount = 0;
static double g_emuMs = 0;        // average emulation time per frame (diagnostics)
static double g_partMs[6];         // CPU, VDP2, VDP1, sound, display, other
static uint64_t qpcNow() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (uint64_t)t.QuadPart; }

// ROM sets found in the chosen folder / ZIP file
static RomLibrary g_lib;
static std::vector<const GameInfo*> g_avail;
static HMENU g_gameMenu;               // File > game list (rebuilt in updateMenu)

static void scanRoms()
{
    g_lib.setRoot(toUtf8(g_cfg.romDir), toUtf8(g_cfg.bios));
    g_avail = g_cfg.romDir.empty() ? std::vector<const GameInfo*>() : g_lib.availableGames();
}

static std::wstring widenUtf8(const std::string& s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n : 1, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    w.resize(wcslen(w.c_str()));
    return w;
}

// the set chosen in the menu if it is there, else the first playable one
static const GameInfo* chooseGame()
{
    // with nothing chosen yet, the set whose own folder or ZIP was selected
    std::wstring want = g_cfg.game;
    if (want.empty()) {
        std::wstring n = g_cfg.romDir;
        while (!n.empty() && (n.back() == L'\\' || n.back() == L'/')) n.pop_back();
        n = n.substr(n.find_last_of(L"\\/") + 1);
        for (auto& c : n) c = (wchar_t)towlower(c);
        if (n.size() > 4 && n.compare(n.size() - 4, 4, L".zip") == 0) n.resize(n.size() - 4);
        want = n;
    }
    const GameInfo* first = nullptr;
    for (const GameInfo* g : g_avail) {
        if (!g->supported) continue;
#ifdef NAMECLUB
        if (std::strncmp(g->id, "nclub", 5) != 0) continue;
#endif
        if (widenUtf8(g->id) == want) return g;
        if (!first) first = g;
    }
    return first;
}

static void loadEeprom(Stv& st, const std::wstring& saved, const std::vector<uint8_t>& factory)
{
    if (!saved.empty() && st.eeprom.load(toUtf8(saved))) return;
    if (factory.empty() || !st.eeprom.loadImage(factory.data(), factory.size())) st.eeprom.loadStvDefault1P();
    st.eeprom.dirty = true;
}

static void saveMachineState()
{
    if (!g_m) return;
    if (g_m->stv->eeprom.dirty) { CreateDirectoryW((exeDir() + L"\\nvram").c_str(), nullptr); g_m->stv->eeprom.save(toUtf8(g_m->eepromPath)); g_m->stv->eeprom.dirty = false; }
    if (!g_m->filmPath.empty() && g_m->board->film.present && g_m->board->film.dirty) {
        g_m->board->film.saveImage(toUtf8(g_m->filmPath)); g_m->board->film.dirty = false;
    }
}

// The picture goes to the sticker-sheet printer (worker thread: a printer
// driver can take a second or more, and the game must not wait for it).
static const UINT WM_PRINT_DONE = WM_APP + 1;      // lParam: std::wstring* status text
static std::unique_ptr<SheetPrinter> g_printer;

static void submitPrint(const uint32_t* px, int w, int h)
{
    if (!g_printer) return;
    PrintSettings ps = g_cfg.print;
    ps.outDir = exeDir() + L"\\prints";
    if (!ps.print && !ps.saveImage) { g_status = L"印刷も保存もしない設定です"; return; }
    g_printer->submit(px, w, h, ps, g_wnd, WM_PRINT_DONE);
    g_status = ps.print ? L"印刷中..." : L"保存中...";
}

static void onPrint()
{
    Machine& m = *g_m;
    if (!m.capW) return;
    g_printCount++;
    submitPrint(m.capture.data(), m.capW, m.capH);
}

static void resetMachine()
{
    if (!g_m) return;
    g_m->stv->reset(); g_m->board->reset();
    if (g_m->nc) { g_m->nc->reset(); g_m->nc->attach(); }
}

static bool startMachine(std::wstring& err)
{
    saveMachineState();
    g_m.reset();
    if (g_cfg.romDir.empty()) { err = L"ROMフォルダ（またはROMのZIPファイル）を選んでください。"; return false; }
    const GameInfo* g = chooseGame();
    if (!g) { 
#ifdef NAMECLUB
        err = L"選んだ場所に、ネーム倶楽部のROMセット（nclubv2）が見つかりません。"
#else
        err = L"選んだ場所に、動かせるプリント倶楽部2のROMセットが見つかりません。"
#endif
        ; return false; }

    auto m = std::make_unique<Machine>();
    m->stv = std::make_unique<Stv>();
    m->render = std::make_unique<Vdp2Async>();
    m->stv->vdp2Async = m->render.get();
    LoadReport rep;
    if (!g_lib.load(*g, *m->stv, rep)) {
        if (rep.error == "BIOS not found")
            err = L"ST-VのBIOSが見つかりません。stvbios.zip（または epr-17740.ic8）をROMと同じフォルダに置くか、[ファイル] → BIOSファイルを選択 で指定してください。";
        else
            err = L"ROMを読み込めません（" + widenUtf8(g->id) + L"）: " + widenUtf8(rep.error);
        return false;
    }
    m->game = g;
    m->eepromPath = exeDir() + L"\\nvram\\" + widenUtf8(g->id) + L".eeprom";
    loadEeprom(*m->stv, m->eepromPath, rep.nv);
    if (!rep.warnings.empty()) g_status = L"注意: " + widenUtf8(rep.warnings[0]);

    m->board = std::make_unique<Pc2Board>(*m->stv);
    if (!g_cfg.film.empty() && m->board->film.loadImage(toUtf8(g_cfg.film))) m->filmPath = g_cfg.film;
    Machine* mp = m.get();
    m->board->onMemoryIn = [mp]() {
        // the video printer receives the picture the game composed in the frame memory
        mp->board->printImage(mp->capture, mp->capW, mp->capH);
    };
    m->board->onPrint = []() { onPrint(); };
    if (std::strncmp(g->id, "nclub", 5) == 0) {
        m->nc = std::make_unique<NcBoard>(*m->stv);
        m->chip = std::make_unique<Comp5838>(*m->stv);
        m->stv->setCartIo(m->chip.get());
        m->nc->onPrintStart = [mp](int) {
            // the printer has the picture and the text: this is the card
            mp->nc->composeCard(mp->capture, mp->capW, mp->capH);
            onPrint();
        };
    }
    m->stv->reset();
    m->board->reset();
    if (m->nc) { m->nc->reset(); m->nc->attach(); }
    m->stv->profClock = qpcNow;
    g_m = std::move(m);
    if (rep.warnings.empty()) g_status.clear();
    return true;
}

// ---------------------------------------------------------------------------
// speed test: the same run as "pc2emu_cli --frames 1800" (no film), as fast
// as possible, without display or sound, in a separate machine
// ---------------------------------------------------------------------------
static void benchmark()
{
    const GameInfo* g = chooseGame();
    if (!g) { MessageBoxW(g_wnd, L"ROMフォルダを先に選んでください。", L"速度を測る", MB_OK); return; }
    auto st = std::make_unique<Stv>();
    LoadReport rep;
    if (!g_lib.load(*g, *st, rep)) return;
    st->eeprom.loadStvDefault1P();
    Pc2Board board(*st);
    st->reset(); board.reset();
    st->profClock = qpcNow;
    SetWindowTextW(g_wnd, APP_W L" - 速度を測っています（1800フレーム）…");
    SetCursor(LoadCursor(nullptr, IDC_WAIT));
    LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
    const int frames = 1800;
    for (int i = 0; i < frames; i++) {
        st->inputs.port[0] = st->inputs.port[2] = 0xFF;
        st->runFrame();
        st->scsp.out.clear();
    }
    QueryPerformanceCounter(&b);
    double secs = (double)(b.QuadPart - a.QuadPart) / f.QuadPart;
    auto ms = [&](int i) { return st->prof[i] * 1000.0 / f.QuadPart / frames; };
    wchar_t msg[512];
    swprintf(msg, 512, L"%d フレーム: %.2f 秒（%.1f fps）\n1フレーム %.2f ms\n\nCPU %.2f / VDP2 %.2f / VDP1 %.2f / 音 %.2f ms\n\n"
             L"（コマンドライン版の --frames 1800 と同じ条件です。\n開発環境の Xeon 2.1GHz では 1フレーム 6.65 ms）",
             frames, secs, frames / secs, secs * 1000.0 / frames, ms(0), ms(1), ms(2), ms(3));
    MessageBoxW(g_wnd, msg, L"速度を測る", MB_OK);
}

// ---------------------------------------------------------------------------
// printing (Windows default printer)
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// input: keyboard -> IOGA ports (active low)
// ---------------------------------------------------------------------------
static void updateInputs()
{
    StvInputs& in = g_m->stv->inputs;
    uint8_t a = 0xFF, c = 0xFF;
    auto k = [](int vk) { return g_keys[vk & 255]; };
    if (k(VK_RETURN)) a &= ~0x01;                      // OK      (P1 button 1)
    if (k(VK_BACK))   a &= ~0x02;                      // CANCEL  (P1 button 2)
    if (k(VK_DOWN))   a &= ~0x10;
    if (k(VK_UP))     a &= ~0x20;
    if (k(VK_RIGHT))  a &= ~0x40;
    if (k(VK_LEFT))   a &= ~0x80;
    if (k('5') || k(VK_NUMPAD5)) c &= ~0x01;           // coin
    if (k(VK_F2))     c &= ~0x04;                      // test
    if (k(VK_F1))     c &= ~0x08;                      // service
    if (k('1') || k(VK_NUMPAD1)) c &= ~0x10;           // start
    in.port[0] = a;
    in.port[2] = c;
    // Name Club: the light pen follows the mouse, the left button is its switch
    Stv& st = *g_m->stv;
    st.penX = st.penY = -1;
    in.port[4] = 0xFF;
    if (g_m->nc) {
        POINT pt; RECT rc;
        if (GetCursorPos(&pt) && ScreenToClient(g_wnd, &pt) && GetClientRect(g_wnd, &rc) && GetForegroundWindow() == g_wnd) {
            int cw = rc.right, ch = rc.bottom;
            int dw = cw, dh = cw * 3 / 4;
            if (dh > ch) { dh = ch; dw = ch * 4 / 3; }
            int x0 = (cw - dw) / 2, y0 = (ch - dh) / 2;
            int vw = st.displayWidth(), vh = st.displayHeight();
            if (dw > 0 && dh > 0 && vw > 0 && vh > 0 && pt.x >= x0 && pt.x < x0 + dw && pt.y >= y0 && pt.y < y0 + dh) {
                st.penX = (pt.x - x0) * vw / dw;
                st.penY = (pt.y - y0) * vh / dh;
                if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) in.port[4] &= ~0x10;   // pen switch
            }
        }
    }
}

// ---------------------------------------------------------------------------
// window
// ---------------------------------------------------------------------------
enum {
    ID_BIOS = 100, ID_ROMDIR, ID_ROMZIP, ID_RESCAN, ID_FILM, ID_FILM_NEW, ID_FILM_EJECT, ID_FILM_EXPORT, ID_RESET, ID_PAUSE, ID_EXIT,
    ID_SCALE1 = 200, ID_SCALE2, ID_SCALE3, ID_SCALE4,
    ID_PRINT_ENABLE = 300, ID_PRINT_PNG, ID_PRINT_FOLDER, ID_PRINT_DIALOG, ID_PRINT_TILED, ID_PRINT_GUIDES, ID_PRINT_MARGINS, ID_PRINT_SCREEN,
    ID_SPLIT1 = 320, ID_SPLIT2, ID_SPLIT2W, ID_SPLIT4, ID_SPLIT16,
    ID_FIT_CROP = 330, ID_FIT_WHOLE, ID_FIT_STRETCH, ID_FIT_PACKED,
    ID_ASPECT100 = 315, ID_ASPECT97, ID_ASPECT95, ID_ASPECT92, ID_ASPECT90,
    ID_PAPER0 = 340, ID_PAPER1, ID_PAPER2, ID_PAPER3, ID_PAPER4, ID_PAPER5,
    ID_CARDS1 = 310, ID_CARDS6, ID_CARDS10,
    ID_ROT_AUTO = 350, ID_ROT0, ID_ROT90, ID_ROT180, ID_ROT270,
    ID_PRINTER_DEFAULT = 360, ID_PRINTER_BASE = 361,
    ID_GAME_BASE = 800,
    ID_CAM_TUNE = 700, ID_CAM_FLIP, ID_KEYS = 400, ID_ABOUT, ID_SOUND = 500, ID_POWERSAVE, ID_BENCH, ID_CAM_TEST = 600, ID_CAM_REFRESH, ID_CAM_BASE = 610,
};

static void setClientSize()
{
    RECT r{ 0, 0, 320 * g_cfg.scale, 240 * g_cfg.scale };
    AdjustWindowRect(&r, GetWindowLongW(g_wnd, GWL_STYLE), TRUE);
    SetWindowPos(g_wnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
}

static void updateMenu()
{
    HMENU mb = GetMenu(g_wnd);
    for (int i = 0; i < 4; i++) CheckMenuItem(mb, ID_SCALE1 + i, g_cfg.scale == i + 1 ? MF_CHECKED : MF_UNCHECKED);
    // printer menu (rebuilt: the printer list can change)
    if (HMENU pm = GetSubMenu(mb, 2)) {
        while (GetMenuItemCount(pm) > 0) DeleteMenu(pm, 0, MF_BYPOSITION);
        const PrintSettings& P = g_cfg.print;
        const SheetLayout& L = P.layout;
        auto item = [](HMENU m, UINT id, const wchar_t* t, bool on) { AppendMenuW(m, MF_STRING | (on ? MF_CHECKED : 0), id, t); };
        item(pm, ID_PRINT_ENABLE, L"Windowsのプリンターで印刷する(&P)", P.print);
        item(pm, ID_PRINT_PNG, L"印刷画像をPNGでも保存する(&S)", P.saveImage);
        item(pm, ID_PRINT_DIALOG, L"印刷のたびに印刷ダイアログを表示する", P.showDialog);
        AppendMenuW(pm, MF_SEPARATOR, 0, nullptr);
#ifdef NAMECLUB
        HMENU cp = CreatePopupMenu();
        item(cp, ID_CARDS6, L"6枚（実機と同じ枚数・2列×3段）", L.cards == 6);
        item(cp, ID_CARDS1, L"1枚", L.cards == 1);
        item(cp, ID_CARDS10, L"A4 名刺用紙 10面（2列×5段）", L.cards == 10);
        AppendMenuW(pm, MF_POPUP, (UINT_PTR)cp, L"名刺の並べ方（1枚 91×55mm）(&D)");
        AppendMenuW(pm, MF_STRING | (L.guides ? MF_CHECKED : 0), ID_PRINT_GUIDES, L"カット位置の枠線を入れる(&G)");
        AppendMenuW(pm, MF_STRING, ID_PRINT_MARGINS, L"余白と印刷位置の調整(&M)...");
        HMENU pp = CreatePopupMenu();
        item(pp, ID_PAPER5, L"A4", P.paper == Paper::A4);
        item(pp, ID_PAPER0, L"プリンターの設定のまま", P.paper == Paper::PrinterDefault);
        item(pp, ID_PAPER4, L"並べた名刺と同じサイズの用紙（1枚なら 91×55mm）", P.paper == Paper::SheetSized);
        AppendMenuW(pm, MF_POPUP, (UINT_PTR)pp, L"用紙(&A)");
#else
        item(pm, ID_PRINT_TILED, L"シール台紙に分割して印刷する(&T)", L.tiled);
        HMENU sp = CreatePopupMenu();
        item(sp, ID_SPLIT1, L"1分割 (121.9×79.9mm)", L.split == 1);
        item(sp, ID_SPLIT2, L"2分割・上下 (121.9×40.0mm)", L.split == 2 && !L.splitWide);
        item(sp, ID_SPLIT2W, L"2分割・左右 (61.0×79.9mm)", L.split == 2 && L.splitWide);
        item(sp, ID_SPLIT4, L"4分割 (61.0×40.0mm)", L.split == 4);
        item(sp, ID_SPLIT16, L"16分割 (30.5×20.0mm)", L.split == 16);
        AppendMenuW(pm, MF_POPUP | (L.tiled ? 0 : MF_GRAYED), (UINT_PTR)sp, L"分割数（YP-1201 の分割設定）(&D)");
        HMENU fm = CreatePopupMenu();
        item(fm, ID_FIT_PACKED, L"縦横比を保って並べる（既定）", L.fit == SheetLayout::Packed);
        item(fm, ID_FIT_CROP, L"切り抜いて埋める", L.fit == SheetLayout::Crop);
        item(fm, ID_FIT_WHOLE, L"全体を入れる（余白つき）", L.fit == SheetLayout::Whole);
        item(fm, ID_FIT_STRETCH, L"セルに合わせて伸縮（横長になる）", L.fit == SheetLayout::Stretch);
        AppendMenuW(pm, MF_POPUP | (L.tiled ? 0 : MF_GRAYED), (UINT_PTR)fm, L"写真の入れ方(&F)");
        HMENU am = CreatePopupMenu();
        item(am, ID_ASPECT100, L"4:3 そのまま (100%)", L.aspectPercent == 100);
        item(am, ID_ASPECT97, L"ほんの少し縦長 (横 97%)", L.aspectPercent == 97);
        item(am, ID_ASPECT95, L"少し縦長 (横 95%・既定)", L.aspectPercent == 95);
        item(am, ID_ASPECT92, L"縦長 (横 92%)", L.aspectPercent == 92);
        item(am, ID_ASPECT90, L"かなり縦長 (横 90%)", L.aspectPercent == 90);
        AppendMenuW(pm, MF_POPUP | (L.tiled && L.fit != SheetLayout::Stretch ? 0 : MF_GRAYED), (UINT_PTR)am, L"写真の縦横比（痩せて見える）(&V)");
        AppendMenuW(pm, MF_STRING | (L.guides ? MF_CHECKED : 0) | (L.tiled ? 0 : MF_GRAYED), ID_PRINT_GUIDES, L"カット位置の枠線を入れる(&G)");
        AppendMenuW(pm, MF_STRING | (L.tiled ? 0 : MF_GRAYED), ID_PRINT_MARGINS, L"余白と印刷位置の調整(&M)...");
        HMENU pp = CreatePopupMenu();
        item(pp, ID_PAPER0, L"プリンターの設定のまま", P.paper == Paper::PrinterDefault);
        item(pp, ID_PAPER1, L"はがき（縦に給紙・台紙をこちらで回転）", P.paper == Paper::Hagaki);
        item(pp, ID_PAPER2, L"はがき縦（回転しない）", P.paper == Paper::HagakiPortrait);
        item(pp, ID_PAPER3, L"はがき横（ドライバに回転させる）", P.paper == Paper::HagakiLandscape);
        item(pp, ID_PAPER4, L"台紙と同じサイズの用紙 (140×100mm)", P.paper == Paper::SheetSized);
        AppendMenuW(pm, MF_POPUP, (UINT_PTR)pp, L"用紙(&A)");
#endif
        HMENU rm = CreatePopupMenu();
        item(rm, ID_ROT_AUTO, L"自動", P.rotation < 0);
        item(rm, ID_ROT0, L"0度", P.rotation == 0);
        item(rm, ID_ROT90, L"90度", P.rotation == 90);
        item(rm, ID_ROT180, L"180度", P.rotation == 180);
        item(rm, ID_ROT270, L"270度", P.rotation == 270);
        AppendMenuW(pm, MF_POPUP, (UINT_PTR)rm, L"印刷の向き(&R)");
        HMENU dm = CreatePopupMenu();
        item(dm, ID_PRINTER_DEFAULT, L"通常使うプリンター", P.printer.empty());
        g_printers = SheetPrinter::printers();
        for (size_t i = 0; i < g_printers.size() && i < 32; i++) item(dm, ID_PRINTER_BASE + (UINT)i, g_printers[i].c_str(), P.printer == g_printers[i]);
        AppendMenuW(pm, MF_POPUP, (UINT_PTR)dm, L"プリンター(&N)");
        AppendMenuW(pm, MF_SEPARATOR, 0, nullptr);
#ifndef NAMECLUB
        AppendMenuW(pm, MF_STRING, ID_PRINT_SCREEN, L"現在の画面を印刷(&C)");
#endif
        AppendMenuW(pm, MF_STRING, ID_PRINT_FOLDER, L"保存フォルダを開く(&O)");
    }
    CheckMenuItem(mb, ID_PAUSE, g_paused ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(mb, ID_SOUND, g_cfg.sound ? MF_CHECKED : MF_UNCHECKED);
    // camera menu (rebuilt: the device list can change)
#ifdef NAMECLUB
    HMENU cm = nullptr;                    // no camera on Name Club
#else
    HMENU cm = GetSubMenu(mb, 3);
#endif
    if (cm) {
        while (GetMenuItemCount(cm) > 0) DeleteMenu(cm, 0, MF_BYPOSITION);
        bool test = g_cfg.camera == L"-" || g_camNames.empty();
        for (size_t i = 0; i < g_camNames.size() && i < 16; i++) {
            bool on = !test && (g_cfg.camera == g_camNames[i] || (g_cfg.camera.empty() && i == 0));
            AppendMenuW(cm, MF_STRING | (on ? MF_CHECKED : 0), ID_CAM_BASE + (UINT)i, g_camNames[i].c_str());
        }
        AppendMenuW(cm, MF_STRING | (test ? MF_CHECKED : 0), ID_CAM_TEST, L"カメラを使わない（テスト画像）");
        AppendMenuW(cm, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(cm, MF_STRING | (test ? MF_GRAYED : 0), ID_CAM_TUNE, L"画質調整(&T)...");
        AppendMenuW(cm, MF_STRING | (g_cfg.cam.flipV ? MF_CHECKED : 0), ID_CAM_FLIP, L"上下反転(&V)");
        AppendMenuW(cm, MF_STRING, ID_CAM_REFRESH, L"カメラ一覧を更新");
        DrawMenuBar(g_wnd);
    }
    CheckMenuItem(mb, ID_POWERSAVE, g_cfg.powerSave ? MF_CHECKED : MF_UNCHECKED);
    // game menu: every known set; the ones not found are greyed out
    if (g_gameMenu) {
        while (GetMenuItemCount(g_gameMenu) > 0) DeleteMenu(g_gameMenu, 0, MF_BYPOSITION);
        int found = 0;
        for (int i = 0; i < kGameCount; i++) {
            const GameInfo& gi = kGameList[i];
#ifdef NAMECLUB
            if (std::strncmp(gi.id, "nclub", 5) != 0) continue;
#endif
            bool have = false;
            for (const GameInfo* a : g_avail) if (a == &gi) have = true;
            if (have) found++;
            std::wstring t = widenUtf8(gi.title) + L"  [" + widenUtf8(gi.id) + L"]";
            if (!gi.supported) t += L"（未対応：保護チップ）";
            UINT fl = MF_STRING;
            if (!have || !gi.supported) fl |= MF_GRAYED;
            if (g_m && g_m->game == &gi) fl |= MF_CHECKED;
#ifndef NAMECLUB
            if (i == 24) fl |= MF_MENUBARBREAK;
#endif
            AppendMenuW(g_gameMenu, fl, ID_GAME_BASE + (UINT)i, t.c_str());
        }
        (void)found;
    }
}

static HMENU buildMenu()
{
    HMENU file = CreatePopupMenu();
    g_gameMenu = CreatePopupMenu();
    AppendMenuW(file, MF_POPUP, (UINT_PTR)g_gameMenu, L"ゲームを選ぶ(&G)");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, ID_ROMDIR, L"ROMフォルダを選択(&R)...");
    AppendMenuW(file, MF_STRING, ID_ROMZIP, L"ROMのZIPファイルを選択(&Z)...");
    AppendMenuW(file, MF_STRING, ID_BIOS, L"BIOSファイルを選択（任意）(&B)...");
    AppendMenuW(file, MF_STRING, ID_RESCAN, L"ROMを探し直す(&U)");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
#ifndef NAMECLUB
    AppendMenuW(file, MF_STRING, ID_FILM, L"デジタルフィルムを入れる(&F)...");
    AppendMenuW(file, MF_STRING, ID_FILM_EJECT, L"デジタルフィルムを抜く(&E)");
    AppendMenuW(file, MF_STRING, ID_FILM_NEW, L"写真からデジタルフィルムを作る(&M)...");
    AppendMenuW(file, MF_STRING, ID_FILM_EXPORT, L"デジタルフィルムの写真を書き出す(&W)...");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
#endif
    AppendMenuW(file, MF_STRING, ID_RESET, L"リセット(&S)\tF3");
    AppendMenuW(file, MF_STRING, ID_PAUSE, L"一時停止(&P)\tPause");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, ID_EXIT, L"終了(&X)");
    HMENU view = CreatePopupMenu();
    AppendMenuW(view, MF_STRING, ID_SCALE1, L"1倍 (320x240)");
    AppendMenuW(view, MF_STRING, ID_SCALE2, L"2倍 (640x480)");
    AppendMenuW(view, MF_STRING, ID_SCALE3, L"3倍 (960x720)");
    AppendMenuW(view, MF_STRING, ID_SCALE4, L"4倍 (1280x960)");
    AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(view, MF_STRING, ID_SOUND, L"音を出す(&S)");
    AppendMenuW(view, MF_STRING, ID_POWERSAVE, L"省電力（フレームの合間にCPUを休ませる）(&E)");
    HMENU prn = CreatePopupMenu();                  // filled by updateMenu
    HMENU help = CreatePopupMenu();
    AppendMenuW(help, MF_STRING, ID_KEYS, L"キー操作(&K)");
    AppendMenuW(help, MF_STRING, ID_BENCH, L"速度を測る(&B)");
    AppendMenuW(help, MF_STRING, ID_ABOUT, APP_W L"について(&A)");
    HMENU mb = CreateMenu();
    AppendMenuW(mb, MF_POPUP, (UINT_PTR)file, L"ファイル(&F)");
    AppendMenuW(mb, MF_POPUP, (UINT_PTR)view, L"表示(&V)");
    AppendMenuW(mb, MF_POPUP, (UINT_PTR)prn, L"印刷(&P)");
#ifndef NAMECLUB
    AppendMenuW(mb, MF_POPUP, (UINT_PTR)CreatePopupMenu(), L"カメラ(&C)");
#endif
    AppendMenuW(mb, MF_POPUP, (UINT_PTR)help, L"ヘルプ(&H)");
    return mb;
}

static bool pickFile(std::wstring& out, const wchar_t* filter, bool save, const wchar_t* defExt = nullptr)
{
    wchar_t buf[MAX_PATH] = L"";
    if (!out.empty()) wcsncpy(buf, out.c_str(), MAX_PATH - 1);
    OPENFILENAMEW of{}; of.lStructSize = sizeof of; of.hwndOwner = g_wnd;
    of.lpstrFilter = filter; of.lpstrFile = buf; of.nMaxFile = MAX_PATH; of.lpstrDefExt = defExt;
    of.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    BOOL ok = save ? GetSaveFileNameW(&of) : GetOpenFileNameW(&of);
    if (ok) out = buf;
    return ok != 0;
}

static bool pickFolder(std::wstring& out, const wchar_t* title = L"ROMイメージがあるフォルダを選んでください")
{
    BROWSEINFOW bi{}; bi.hwndOwner = g_wnd; bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&bi);
    if (!id) return false;
    wchar_t p[MAX_PATH]; bool ok = SHGetPathFromIDListW(id, p) != 0;
    CoTaskMemFree(id);
    if (ok) out = p;
    return ok;
}

// ---------------------------------------------------------------------------
// digital film (inserted and removed while the game runs, like the real card)
// ---------------------------------------------------------------------------
static void ejectFilm()
{
    if (g_m) {
        saveMachineState();                       // write back what the game stored on the card
        g_m->board->film.present = false;
        g_m->filmPath.clear();
    }
    g_cfg.film.clear(); g_cfg.save();
}

static bool insertFilm(const std::wstring& path)
{
    g_cfg.film = path; g_cfg.save();
    if (!g_m) return true;
    saveMachineState();
    if (!g_m->board->film.loadImage(toUtf8(path))) {
        g_m->board->film.present = false; g_m->filmPath.clear();
        g_status = L"デジタルフィルムを読み込めません: " + path;
        return false;
    }
    g_m->filmPath = path;
    g_status = L"デジタルフィルムを入れました";
    return true;
}

// several picture files from one open dialog
static bool pickPictures(std::vector<std::wstring>& out)
{
    std::vector<wchar_t> buf(1 << 16, 0);
    OPENFILENAMEW of{}; of.lStructSize = sizeof of; of.hwndOwner = g_wnd;
    of.lpstrFilter = L"画像ファイル (*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tif;*.tiff;*.heic;*.webp)\0*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tif;*.tiff;*.heic;*.webp\0すべてのファイル\0*.*\0";
    of.lpstrFile = buf.data(); of.nMaxFile = (DWORD)buf.size();
    of.lpstrTitle = L"デジタルフィルムに入れる写真を選んでください（複数選べます）";
    of.Flags = OFN_NOCHANGEDIR | OFN_FILEMUSTEXIST | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
    if (!GetOpenFileNameW(&of)) return false;
    std::wstring first = buf.data();
    const wchar_t* p = buf.data() + first.size() + 1;
    if (!*p) { out.push_back(first); return true; }        // one file: full path
    while (*p) { out.push_back(first + L"\\" + p); p += wcslen(p) + 1; }
    return true;
}

// "make a film from pictures": every picture becomes SEGA_nnn.SJ1 (320 x 240)
static void makeFilmFromPictures()
{
    std::vector<std::wstring> pics;
    if (!pickPictures(pics) || pics.empty()) return;
    std::sort(pics.begin(), pics.end());
    const size_t kMax = 200;
    std::vector<SmartMedia::File> files;
    std::wstring failed;
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    size_t bytes = 0;
    bool full = false;
    for (const auto& path : pics) {
        if (files.size() >= kMax) { full = true; break; }
        std::vector<uint32_t> px, fit; int w = 0, h = 0; std::wstring err;
        if (!loadPicture(path, px, w, h, err)) { failed += L"\n" + path; continue; }
        fitPicture(px.data(), w, h, fit);
        char n[32]; std::snprintf(n, sizeof n, "SEGA_%03d.SJ1", (int)files.size() + 1);
        files.push_back({ n, makeSj1(fit.data()) });
        bytes += (files.back().data.size() + 4095) / 4096 * 4096;
        if (bytes > 3800000) { files.pop_back(); full = true; break; }     // card full
    }
    SetCursor(old);
    if (files.empty()) { MessageBoxW(g_wnd, (L"写真を読み込めませんでした。" + failed).c_str(), APP_W, MB_ICONWARNING); return; }

    std::wstring dir = exeDir() + L"\\films";
    CreateDirectoryW(dir.c_str(), nullptr);
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t name[64]; swprintf(name, 64, L"\\film_%04d%02d%02d_%02d%02d%02d.bin", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    std::wstring out = dir + name;
    if (!pickFile(out, L"デジタルフィルム イメージ (*.bin)\0*.bin\0", true, L"bin")) return;
    SmartMedia card;
    card.format(files);
    if (!card.saveImage(toUtf8(out))) { MessageBoxW(g_wnd, L"保存できませんでした。", APP_W, MB_ICONWARNING); return; }
    wchar_t msg[256];
    swprintf(msg, 256, L"%d 枚の写真が入ったデジタルフィルムを作りました。", (int)files.size());
    std::wstring m = msg;
    if (full) m += L"\n（フィルムがいっぱいのため、残りの写真は入れていません）";
    if (!failed.empty()) m += L"\n\n読み込めなかった画像:" + failed;
    m += L"\n\nこのフィルムを今すぐ入れますか？";
    if (MessageBoxW(g_wnd, m.c_str(), APP_W, MB_YESNO | MB_ICONINFORMATION) == IDYES) insertFilm(out);
}

// "export the photos": SEGA_nnn.SJ1 and the JPEG picture inside it
static void exportFilmPhotos()
{
    SmartMedia tmp;
    const SmartMedia* card = nullptr;
    if (g_m && g_m->board->film.present) { saveMachineState(); card = &g_m->board->film; }
    else {
        std::wstring p;
        if (!pickFile(p, L"デジタルフィルム イメージ (*.bin;*.smc)\0*.bin;*.smc\0すべてのファイル\0*.*\0", false)) return;
        if (!tmp.loadImage(toUtf8(p))) { MessageBoxW(g_wnd, L"デジタルフィルムを読み込めません。", APP_W, MB_ICONWARNING); return; }
        card = &tmp;
    }
    std::vector<SmartMedia::File> files;
    if (!card->readFiles(files)) { MessageBoxW(g_wnd, L"このデジタルフィルムは読み取れません（未フォーマット？）。", APP_W, MB_ICONWARNING); return; }
    int n = 0;
    for (const auto& f : files) if (!sj1Jpeg(f.data).empty()) n++;
    if (!n) { MessageBoxW(g_wnd, L"このデジタルフィルムには写真がありません。", APP_W, MB_ICONINFORMATION); return; }
    std::wstring dir;
    if (!pickFolder(dir, L"写真（JPEG）を書き出すフォルダを選んでください")) return;
    for (const auto& f : files) {
        std::vector<uint8_t> j = sj1Jpeg(f.data);
        if (j.empty()) continue;
        std::wstring base(f.name83.begin(), f.name83.end());
        size_t dot = base.find(L'.'); if (dot != std::wstring::npos) base = base.substr(0, dot);
        FILE* o = _wfopen((dir + L"\\" + base + L".jpg").c_str(), L"wb");
        if (o) { fwrite(j.data(), 1, j.size(), o); fclose(o); }
    }
    ShellExecuteW(g_wnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// "camera picture tuning": the game is held still while the window is open,
// and the window shows the adjusted camera picture live
static void cameraTune()
{
    if (!g_cam || g_cfg.camera == L"-" || g_camNames.empty()) return;
    bool paused = g_paused; g_paused = true;
    g_cam->want(true);
    CameraTuneHooks hk;
    hk.owner = g_wnd; hk.tune = &g_cfg.cam; hk.captureW = &g_cfg.captureW; hk.captureH = &g_cfg.captureH;
    hk.apply = [] { g_cam->setTune(g_cfg.cam); };
    hk.restart = [] { openCamera(); };
    hk.modes = [] {
        std::vector<CameraTuneHooks::Mode> r;
        for (const auto& m : g_cam->modes()) r.push_back({ m.w, m.h, m.fps });
        return r;
    };
    hk.frame = [](std::vector<uint32_t>& px, int& w, int& h) {
        static uint32_t serial = 0;
        return g_cam->latest(px, w, h, serial) && w > 0;
    };
    hk.info = [] {
        int w = 0, h = 0; g_cam->captureSize(w, h);
        wchar_t b[160];
        switch (g_cam->state()) {
        case WebCam::State::Running: swprintf(b, 160, L"取り込みサイズ: %d × %d", w, h); break;
        case WebCam::State::Failed: swprintf(b, 160, L"カメラを開けません"); break;
        default: swprintf(b, 160, L"カメラを起動しています…"); break;
        }
        return std::wstring(b);
    };
    if (showCameraTune(hk)) g_cfg.save();
    g_paused = paused;
    updateMenu();
}

static void restart()
{
    std::wstring err;
    if (!startMachine(err)) g_status = err;
    InvalidateRect(g_wnd, nullptr, TRUE);
}

static void present(HDC dc)
{
    RECT rc; GetClientRect(g_wnd, &rc);
    int cw = rc.right, ch = rc.bottom;
    int dw = cw, dh = cw * 3 / 4;
    if (dh > ch) { dh = ch; dw = ch * 4 / 3; }
    int x = (cw - dw) / 2, y = (ch - dh) / 2;
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RECT bars[4] = { { 0, 0, cw, y }, { 0, y + dh, cw, ch }, { 0, y, x, y + dh }, { x + dw, y, cw, y + dh } };
    for (auto& b : bars) if (b.right > b.left && b.bottom > b.top) FillRect(dc, &b, black);
    if (!g_m) {
        RECT r{ x, y, x + dw, y + dh }; FillRect(dc, &r, black);
        SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
        std::wstring msg = g_status.empty() ? L"ファイルメニューからROMフォルダ（またはROMのZIPファイル）を選んでください。" : g_status;
        msg += L"\n\n[ファイル] → ROMフォルダを選択 / ROMのZIPファイルを選択";
        DrawTextW(dc, msg.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_WORDBREAK);
        return;
    }
    const Stv& st = *g_m->stv;
    int vw = st.displayWidth(), vh = st.displayHeight();
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = vw; bi.bmiHeader.biHeight = -vh; bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, x, y, dw, dh, 0, 0, vw, vh, st.displayFrame().data(), &bi, DIB_RGB_COLORS, SRCCOPY);
}

static bool g_fast = false;              // TAB held: no-wait
static void updateTitle(double fps)
{
    std::wstring t = APP_W L" v" APP_VERSION_W;
    if (g_m) {
        t += L" - " + widenUtf8(g_m->game->title);
        if (!g_m->nc) {
            t += g_m->filmPath.empty() ? L" [フィルムなし]" : L" [フィルムあり]";
            t += L" [カメラ:"; t += cameraStateText(); t += L"]";
        } else if (g_m->nc->printing()) t += L" [カード印刷中]";
        wchar_t b[160];
        swprintf(b, 160, L" %.0ffps (1フレーム %.1fms: CPU %.1f / VDP2 %.1f / VDP1 %.1f / 音 %.1f / 表示 %.1f)",
                 fps, g_emuMs, g_partMs[0], g_partMs[1], g_partMs[2], g_partMs[3], g_partMs[4]);
        t += b;
        if (g_paused) t += L" (一時停止)";
        if (g_fast) t += L" (ノーウェイト)";
    }
    if (!g_status.empty() && g_m) t += L"  " + g_status;
    SetWindowTextW(g_wnd, t.c_str());
}

static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (wp == VK_F3) { resetMachine(); return 0; }
        if (wp == VK_PAUSE) { g_paused = !g_paused; updateMenu(); return 0; }
        if (wp < 256) g_keys[wp] = true;
        if (msg == WM_SYSKEYDOWN) break;            // keep Alt+F4 / Alt menu access
        return 0;
    case WM_KEYUP: case WM_SYSKEYUP:
        if (wp < 256) g_keys[wp] = false;
        break;
    case WM_KILLFOCUS:
        for (auto& k : g_keys) k = false;
        break;
    case WM_PRINT_DONE: {
        std::unique_ptr<std::wstring> msg((std::wstring*)lp);
        g_status = *msg;
        return 0; }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id >= ID_PRINTER_BASE && id < ID_PRINTER_BASE + 32 && (size_t)(id - ID_PRINTER_BASE) < g_printers.size()) {
            g_cfg.print.printer = g_printers[id - ID_PRINTER_BASE]; g_cfg.save(); updateMenu();
            return 0;
        }
        if (id >= ID_GAME_BASE && id < ID_GAME_BASE + kGameCount) {
            g_cfg.game = widenUtf8(kGameList[id - ID_GAME_BASE].id); g_cfg.save();
            restart(); updateMenu();
            return 0;
        }
        if (id >= ID_CAM_BASE && id < ID_CAM_BASE + 16 && (size_t)(id - ID_CAM_BASE) < g_camNames.size()) {
            g_cfg.camera = g_camNames[id - ID_CAM_BASE]; g_cfg.save();
            openCamera(); updateMenu();
            return 0;
        }
        switch (id) {
        case ID_BIOS:
            if (pickFile(g_cfg.bios, L"ST-V BIOS (epr-17740.ic8 / stvbios.zip)\0*.ic8;*.bin;*.zip\0すべてのファイル\0*.*\0", false)) { g_cfg.save(); scanRoms(); restart(); updateMenu(); }
            break;
        case ID_ROMDIR:
            if (pickFolder(g_cfg.romDir)) { g_cfg.save(); scanRoms(); restart(); updateMenu(); }
            break;
        case ID_ROMZIP: {
            std::wstring p = g_cfg.romDir;
            if (pickFile(p, L"ROMセット (*.zip)\0*.zip\0すべてのファイル\0*.*\0", false)) {
                g_cfg.romDir = p;
                // a set's own ZIP selects that set
                std::wstring n = p.substr(p.find_last_of(L"\\/") + 1);
                if (n.size() > 4) {
                    std::wstring id = n.substr(0, n.size() - 4);
                    for (auto& c : id) c = (wchar_t)towlower(c);
                    if (findGameInfo(toUtf8(id).c_str())) g_cfg.game = id;
                }
                g_cfg.save(); scanRoms(); restart(); updateMenu();
            }
            break; }
        case ID_RESCAN: scanRoms(); if (!g_m) restart(); updateMenu(); break;
        case ID_FILM: {
            std::wstring p = g_cfg.film;
            if (pickFile(p, L"デジタルフィルム イメージ (*.bin;*.smc)\0*.bin;*.smc\0すべてのファイル\0*.*\0", false)) insertFilm(p);
            break; }
        case ID_FILM_EJECT: ejectFilm(); g_status = L"デジタルフィルムを抜きました"; break;
        case ID_FILM_NEW: makeFilmFromPictures(); break;
        case ID_FILM_EXPORT: exportFilmPhotos(); break;
        case ID_RESET: resetMachine(); break;
        case ID_PAUSE: g_paused = !g_paused; updateMenu(); break;
        case ID_EXIT: DestroyWindow(h); break;
        case ID_SCALE1: case ID_SCALE2: case ID_SCALE3: case ID_SCALE4:
            g_cfg.scale = id - ID_SCALE1 + 1; g_cfg.save(); setClientSize(); updateMenu(); break;
        case ID_SOUND:
            g_cfg.sound = !g_cfg.sound; g_cfg.save(); updateMenu();
            if (g_cfg.sound) g_audio.open(); else g_audio.close();
            break;
        case ID_CAM_TEST:
            g_cfg.camera = L"-"; g_cfg.save(); openCamera();
            if (g_m) g_m->board->clearCamera();
            updateMenu(); break;
        case ID_CAM_REFRESH:
            g_camNames = WebCam::listDevices(); updateMenu(); break;
        case ID_POWERSAVE: g_cfg.powerSave = !g_cfg.powerSave; g_cfg.save(); updateMenu(); break;
        case ID_BENCH: {
            bool p = g_paused; g_paused = true;
            benchmark();
            g_paused = p; break; }
        case ID_PRINT_ENABLE: g_cfg.print.print = !g_cfg.print.print; g_cfg.save(); updateMenu(); break;
        case ID_PRINT_PNG: g_cfg.print.saveImage = !g_cfg.print.saveImage; g_cfg.save(); updateMenu(); break;
        case ID_PRINT_DIALOG: g_cfg.print.showDialog = !g_cfg.print.showDialog; g_cfg.save(); updateMenu(); break;
        case ID_PRINT_TILED: g_cfg.print.layout.tiled = !g_cfg.print.layout.tiled; g_cfg.save(); updateMenu(); break;
        case ID_PRINT_GUIDES: g_cfg.print.layout.guides = !g_cfg.print.layout.guides; g_cfg.save(); updateMenu(); break;
        case ID_SPLIT1: case ID_SPLIT2: case ID_SPLIT2W: case ID_SPLIT4: case ID_SPLIT16: {
            SheetLayout& L = g_cfg.print.layout;
            double ox = L.offsetX, oy = L.offsetY;
            int sp = id == ID_SPLIT1 ? 1 : id == ID_SPLIT4 ? 4 : id == ID_SPLIT16 ? 16 : 2;
            L.applySplit(sp, id == ID_SPLIT2W);
            L.offsetX = ox; L.offsetY = oy;              // the printer correction stays
            g_cfg.save(); updateMenu();
            double cw, ch; L.cellSize(cw, ch);
            wchar_t b[96]; swprintf(b, 96, L"%d分割（写真 %.1f×%.1fmm）", sp, cw, ch); g_status = b;
            break; }
        case ID_ASPECT100: case ID_ASPECT97: case ID_ASPECT95: case ID_ASPECT92: case ID_ASPECT90: {
            static const int pc[5] = { 100, 97, 95, 92, 90 };
            g_cfg.print.layout.aspectPercent = pc[id - ID_ASPECT100]; g_cfg.save(); updateMenu(); break; }
        case ID_FIT_CROP: case ID_FIT_WHOLE: case ID_FIT_STRETCH: case ID_FIT_PACKED:
            g_cfg.print.layout.fit = id - ID_FIT_CROP; g_cfg.save(); updateMenu(); break;
        case ID_CARDS1: case ID_CARDS6: case ID_CARDS10: {
            SheetLayout& L = g_cfg.print.layout;
            L.applyCards(id == ID_CARDS1 ? 1 : id == ID_CARDS10 ? 10 : 6, (double)NcBoard::kCardW / NcBoard::kCardH);
            if (L.cards != 1) g_cfg.print.paper = Paper::A4;      // 6 and 10 cards go on A4
            else if (g_cfg.print.paper == Paper::SheetSized) {}   // keep a card-sized paper choice
            g_cfg.save(); updateMenu(); break; }
        case ID_PAPER0: case ID_PAPER1: case ID_PAPER2: case ID_PAPER3: case ID_PAPER4: case ID_PAPER5:
            g_cfg.print.paper = (Paper)(id - ID_PAPER0); g_cfg.save(); updateMenu(); break;
        case ID_ROT_AUTO: g_cfg.print.rotation = -1; g_cfg.save(); updateMenu(); break;
        case ID_ROT0: case ID_ROT90: case ID_ROT180: case ID_ROT270:
            g_cfg.print.rotation = (id - ID_ROT0) * 90; g_cfg.save(); updateMenu(); break;
        case ID_PRINTER_DEFAULT: g_cfg.print.printer.clear(); g_cfg.save(); updateMenu(); break;
        case ID_PRINT_MARGINS: {
            bool p = g_paused; g_paused = true;
            if (showMarginDialog(h, g_cfg.print.layout)) { g_cfg.save(); g_status = L"余白と印刷位置を保存しました"; }
            g_paused = p; break; }
        case ID_PRINT_SCREEN:
            if (g_m) {
                const Stv& st = *g_m->stv;
                std::vector<uint32_t> px = st.displayFrame();
                int vw = st.displayWidth(), vh = st.displayHeight();
                if (vw > 0 && vh > 0 && px.size() >= (size_t)vw * vh) { for (auto& v : px) v &= 0xFFFFFF; submitPrint(px.data(), vw, vh); }
            }
            break;
        case ID_CAM_FLIP:
            g_cfg.cam.flipV = !g_cfg.cam.flipV; g_cfg.save();
            if (g_cam) g_cam->setTune(g_cfg.cam);
            updateMenu(); break;
        case ID_CAM_TUNE: cameraTune(); break;
        case ID_PRINT_FOLDER: {
            std::wstring d = exeDir() + L"\\prints"; CreateDirectoryW(d.c_str(), nullptr);
            ShellExecuteW(h, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break; }
        case ID_KEYS:
            MessageBoxW(h,
                L"5 / テンキー5\tコイン投入\n"
                L"1 / テンキー1\tスタート\n"
                L"← ↑ → ↓\t選択\n"
                L"Enter\t\t決定 (OK)\n"
                L"BackSpace\tキャンセル\n"
                L"F1\t\tサービス\n"
                L"F2\t\tテスト\n"
                L"F3\t\tリセット\n"
                L"Pause\t\t一時停止\n"
                L"Tab（押している間）\tノーウェイト（早送り、音なし）"
#ifdef NAMECLUB
                L"\n\nマウス\t\tタッチペン（画面の上で動かす）\n"
                L"左クリック\tペンで押す"
#endif
                , L"キー操作", MB_OK);
            break;
        case ID_ABOUT:
            MessageBoxW(h, APP_W L" v" APP_VERSION_W 
#ifdef NAMECLUB
                L"\nセガ ST-V版「ネーム倶楽部」エミュレータ（試作版）\n\nCopyright"
#else
                L"\nセガ ST-V版「プリント倶楽部2」エミュレータ\n\nCopyright"
#endif
                L" (c) 2026 Imaha486\nMIT License", APP_W L"について", MB_OK);
            break;
        }
        return 0; }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); present(dc); EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_DESTROY:
        saveMachineState();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_cfg.load();
    int pcores = preferPerformanceCores();      // fast core, no power throttling
    (void)pcores;

    WNDCLASSW wc{}; wc.lpfnWndProc = wndProc; wc.hInstance = inst; wc.lpszClassName = APP_W;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(1));
    if (!wc.hIcon) wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassW(&wc);
    g_wnd = CreateWindowW(APP_W, APP_W, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 640, 480,
                          nullptr, buildMenu(), inst, nullptr);
    setClientSize();
    updateMenu();
    ShowWindow(g_wnd, show);

    if (g_cfg.sound) g_audio.open();
    g_cam = std::make_unique<WebCam>();
    g_cam->setTune(g_cfg.cam);
    g_printer = std::make_unique<SheetPrinter>();
#ifndef NAMECLUB
    openCamera();
#endif
    updateMenu();
    scanRoms();
    if (!g_cfg.romDir.empty()) { restart(); updateMenu(); }

    timeBeginPeriod(1);
    LARGE_INTEGER freq, t0, now; QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&t0);
    const double framePeriod = 1.0 / 59.94;
    double next = 0, fpsT = 0, emuSum = 0, dispSum = 0; int fpsN = 0; double fps = 0;
    unsigned fastN = 0;
    // a high resolution waitable timer paces frames more precisely than Sleep()
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /*CREATE_WAITABLE_TIMER_HIGH_RESOLUTION*/, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    MSG msg;
    for (;;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { g_cam.reset(); g_printer.reset(); g_audio.close(); timeEndPeriod(1); CoUninitialize(); return 0; }
            TranslateMessage(&msg); DispatchMessageW(&msg);
        }
        QueryPerformanceCounter(&now);
        double t = (double)(now.QuadPart - t0.QuadPart) / freq.QuadPart;
        bool running = g_m && !g_paused && !IsIconic(g_wnd);
        // TAB held (window in front, not Alt+TAB): run without waiting, sound off
        bool fast = running && GetForegroundWindow() == g_wnd && (GetAsyncKeyState(VK_TAB) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000);
        if (fast != g_fast) { g_fast = fast; fastN = 0; updateTitle(fps); }
        if (fast) {
            next = t;
        } else if (running && g_audio.h) {
            // paced by the sound card
            if (g_audio.queued() >= AudioOut::kAhead) {
                if (g_cfg.powerSave) {
                    HANDLE hs[1] = { g_audio.ev };
                    MsgWaitForMultipleObjects(1, hs, FALSE, 20, QS_ALLINPUT);
                } else {
                    for (int i = 0; i < 200; i++) YieldProcessor();   // stay busy: keeps the core at full clock
                }
                continue;
            }
            next = t;
        } else if (t < next) {
            double w = next - t;
            if (!g_cfg.powerSave) { if (g_m && !g_paused) { for (int i = 0; i < 200; i++) YieldProcessor(); continue; } }
            if (w > 0.0015) {
                LARGE_INTEGER due; due.QuadPart = -(LONGLONG)((w - 0.001) * 1e7);   // 100ns units, relative
                if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
                    MsgWaitForMultipleObjects(1, &timer, FALSE, INFINITE, QS_ALLINPUT);
                else Sleep(1);
            }
            continue;
        }
        next += framePeriod;
        if (next < t - 0.1) next = t;                 // too slow: do not try to catch up
        if (g_m && !g_paused && !IsIconic(g_wnd)) {
            LARGE_INTEGER e0, e1; QueryPerformanceCounter(&e0);
            updateInputs();
            feedCamera();
            g_m->stv->runFrame();
            std::vector<int16_t>& snd = g_m->stv->scsp.out;
            if (g_audio.h && !fast) g_audio.submit(snd.data(), snd.size());
            snd.clear();
            LARGE_INTEGER d0; QueryPerformanceCounter(&d0);
            if (!fast || (fastN++ & 7) == 0) { HDC dc = GetDC(g_wnd); present(dc); ReleaseDC(g_wnd, dc); }   // no-wait: show every 8th frame
            QueryPerformanceCounter(&e1);
            dispSum += (double)(e1.QuadPart - d0.QuadPart) * 1000.0 / freq.QuadPart;
            emuSum += (double)(e1.QuadPart - e0.QuadPart) * 1000.0 / freq.QuadPart;
            fpsN++;
        }
        if (t - fpsT >= 1.0) {
            fps = fpsN / (t - fpsT);
            g_emuMs = fpsN ? emuSum / fpsN : 0;
            if (g_m && fpsN) {
                for (int i = 0; i < 4; i++) { g_partMs[i] = g_m->stv->prof[i] * 1000.0 / freq.QuadPart / fpsN; g_m->stv->prof[i] = 0; }
                g_partMs[4] = dispSum / fpsN;
            }
            emuSum = 0; dispSum = 0; fpsN = 0; fpsT = t; updateTitle(fps);
        }
        if (!g_m) WaitMessage();
    }
}
