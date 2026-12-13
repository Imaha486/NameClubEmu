// PrintClubEmu2 - file helpers that take UTF-8 paths on every platform
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#include "fileio.h"
#include <cctype>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace pc2 {

#ifdef _WIN32
static std::wstring widen(const std::string& s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n : 1, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    w.resize(wcslen(w.c_str()));
    return w;
}
static std::string narrow(const std::wstring& w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n : 1, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr);
    s.resize(strlen(s.c_str()));
    return s;
}
#endif

FILE* openUtf8(const std::string& path, const char* mode)
{
#ifdef _WIN32
    std::wstring m(mode, mode + strlen(mode));
    return _wfopen(widen(path).c_str(), m.c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

bool readFile(const std::string& path, std::vector<uint8_t>& out, size_t maxSize)
{
    FILE* f = openUtf8(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long len = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (len < 0 || (size_t)len > maxSize) { std::fclose(f); return false; }
    out.resize((size_t)len);
    size_t n = len ? std::fread(out.data(), 1, (size_t)len, f) : 0;
    std::fclose(f);
    return n == (size_t)len;
}

bool isFile(const std::string& path)
{
#ifdef _WIN32
    DWORD a = GetFileAttributesW(widen(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
#endif
}

bool isDirectory(const std::string& path)
{
#ifdef _WIN32
    DWORD a = GetFileAttributesW(widen(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

std::vector<std::string> listFiles(const std::string& dir)
{
    std::vector<std::string> r;
#ifdef _WIN32
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(widen(joinPath(dir, "*")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return r;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) r.push_back(narrow(fd.cFileName));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR* d = opendir(dir.c_str());
    if (!d) return r;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        if (isFile(joinPath(dir, n))) r.push_back(n);
    }
    closedir(d);
#endif
    return r;
}

static bool isSep(char c)
{
#ifdef _WIN32
    return c == '\\' || c == '/';
#else
    return c == '/';
#endif
}

std::string joinPath(const std::string& dir, const std::string& name)
{
    if (dir.empty()) return name;
    if (isSep(dir.back())) return dir + name;
#ifdef _WIN32
    return dir + "\\" + name;
#else
    return dir + "/" + name;
#endif
}

std::string parentPath(const std::string& path)
{
    size_t e = path.size();
    while (e > 1 && isSep(path[e - 1])) e--;
    size_t i = e;
    while (i > 0 && !isSep(path[i - 1])) i--;
    if (i == 0) return std::string();
    while (i > 1 && isSep(path[i - 1])) i--;
    if (i == 2 && path[1] == ':') i = 3;     // keep "C:\"
    return path.substr(0, i);
}

std::string fileName(const std::string& path)
{
    size_t i = path.size();
    while (i > 0 && !isSep(path[i - 1]) && path[i - 1] != '/') i--;
    return path.substr(i);
}

std::string lowerAscii(std::string s)
{
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

uint32_t crc32(const uint8_t* p, size_t n, uint32_t crc)
{
    static uint32_t tab[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) v = (v & 1) ? (v >> 1) ^ 0xEDB88320u : v >> 1;
            tab[i] = v;
        }
        ready = true;
    }
    crc = ~crc;
    for (size_t i = 0; i < n; i++) crc = tab[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

} // namespace pc2
