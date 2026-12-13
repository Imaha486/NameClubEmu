// PrintClubEmu2 - Windows: keep the emulation thread on performance cores
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// On hybrid CPUs (P-cores + E-cores) Windows may run a thread that sleeps
// between frames on an efficiency core or at a low clock. The emulator needs
// one fast core, so the calling thread is restricted to the CPU sets with the
// highest efficiency class, its power throttling is turned off and its
// priority is raised. Every API is looked up at run time (Windows 10+);
// on older systems nothing happens.
#pragma once
#ifdef _WIN32
#include <windows.h>
#include <vector>

namespace pc2 {

// returns the number of CPU sets the thread was restricted to (0 = unchanged)
inline int preferPerformanceCores()
{
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    int chosen = 0;

    typedef BOOL (WINAPI *GetCpuSetInfo)(PVOID, ULONG, PULONG, HANDLE, ULONG);
    typedef BOOL (WINAPI *SetCpuSets)(HANDLE, const ULONG*, ULONG);
    auto setProcSets = (SetCpuSets)(void*)GetProcAddress(k, "SetProcessDefaultCpuSets");
    auto getInfo = (GetCpuSetInfo)(void*)GetProcAddress(k, "GetSystemCpuSetInformation");
    auto setSets = (SetCpuSets)(void*)GetProcAddress(k, "SetThreadSelectedCpuSets");
    if (getInfo && setSets) {
        ULONG len = 0;
        getInfo(nullptr, 0, &len, GetCurrentProcess(), 0);
        std::vector<unsigned char> buf(len);
        if (len && getInfo(buf.data(), len, &len, GetCurrentProcess(), 0)) {
            // SYSTEM_CPU_SET_INFORMATION: Size(4) Type(4) Id(4) Group(2) LogicalProcessorIndex(1)
            // CoreIndex(1) LastLevelCacheIndex(1) NumaNodeIndex(1) EfficiencyClass(1) ...
            int best = -1, classes = 0, seen[256] = {};
            for (ULONG off = 0; off + 24 <= len; ) {
                ULONG size = *(ULONG*)&buf[off];
                if (size < 24) break;
                int cls = buf[off + 18];
                if (!seen[cls]) { seen[cls] = 1; classes++; }
                if (cls > best) best = cls;
                off += size;
            }
            if (classes > 1) {                      // hybrid CPU only
                std::vector<ULONG> ids;
                for (ULONG off = 0; off + 24 <= len; ) {
                    ULONG size = *(ULONG*)&buf[off];
                    if (size < 24) break;
                    if (buf[off + 18] == best) ids.push_back(*(ULONG*)&buf[off + 8]);
                    off += size;
                }
                if (!ids.empty() && setSets(GetCurrentThread(), ids.data(), (ULONG)ids.size())) chosen = (int)ids.size();
                // threads created later (VDP2 renderer) follow the process default
                if (!ids.empty() && setProcSets) setProcSets(GetCurrentProcess(), ids.data(), (ULONG)ids.size());
            }
        }
    }

    // no EcoQoS / power throttling for this thread and process
    typedef BOOL (WINAPI *SetThreadInfo)(HANDLE, int, LPVOID, DWORD);
    typedef BOOL (WINAPI *SetProcInfo)(HANDLE, int, LPVOID, DWORD);
    struct { ULONG Version, ControlMask, StateMask; } pt = { 1, 0x1 /*EXECUTION_SPEED*/, 0 };
    if (auto f = (SetThreadInfo)(void*)GetProcAddress(k, "SetThreadInformation")) f(GetCurrentThread(), 3 /*ThreadPowerThrottling*/, &pt, sizeof pt);
    if (auto f = (SetProcInfo)(void*)GetProcAddress(k, "SetProcessInformation")) f(GetCurrentProcess(), 4 /*ProcessPowerThrottling*/, &pt, sizeof pt);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    return chosen;
}

} // namespace pc2
#endif
