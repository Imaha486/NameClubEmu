// PrintClubEmu2 - file helpers that take UTF-8 paths on every platform
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace pc2 {

// fopen() with a UTF-8 path (on Windows the narrow fopen() would use the
// ANSI code page and fail on Japanese folder names).
FILE* openUtf8(const std::string& path, const char* mode);
bool readFile(const std::string& path, std::vector<uint8_t>& out, size_t maxSize = 0x10000000);
bool isFile(const std::string& path);
bool isDirectory(const std::string& path);
// names (not paths) of the plain files in a folder
std::vector<std::string> listFiles(const std::string& dir);
std::string joinPath(const std::string& dir, const std::string& name);
std::string parentPath(const std::string& path);
std::string fileName(const std::string& path);
std::string lowerAscii(std::string s);

// CRC-32 (ISO-HDLC polynomial, as used by ZIP and PNG)
uint32_t crc32(const uint8_t* p, size_t n, uint32_t crc = 0);

} // namespace pc2
