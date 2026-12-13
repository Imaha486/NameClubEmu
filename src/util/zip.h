// PrintClubEmu2 - minimal ZIP archive reader (stored and deflate entries)
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace pc2 {

struct ZipEntry {
    std::string name;         // file name without any folder part inside the archive
    uint32_t crc = 0;
    uint32_t packedSize = 0;
    uint32_t size = 0;
    uint16_t method = 0;      // 0 = stored, 8 = deflate
    uint16_t flags = 0;
    uint32_t headerOffset = 0;
};

class ZipReader {
public:
    ZipReader() = default;
    ~ZipReader();
    ZipReader(const ZipReader&) = delete;
    ZipReader& operator=(const ZipReader&) = delete;

    bool open(const std::string& path);
    void close();
    bool isOpen() const { return f_ != nullptr; }
    const std::string& path() const { return path_; }
    const std::vector<ZipEntry>& entries() const { return entries_; }

    // Extract one entry; the CRC-32 of the result is checked.
    bool read(const ZipEntry& e, std::vector<uint8_t>& out, std::string* err = nullptr);

private:
    FILE* f_ = nullptr;
    std::string path_;
    std::vector<ZipEntry> entries_;
};

// Raw DEFLATE (RFC 1951) decoder. Succeeds only if the stream ends exactly
// after outLen bytes of output.
bool inflateRaw(const uint8_t* in, size_t inLen, uint8_t* out, size_t outLen);

} // namespace pc2
