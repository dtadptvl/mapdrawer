#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace lab {

struct ZipEntry {
    std::string archivePath; // forward-slash relative path inside ZIP
    std::vector<uint8_t> data;
    uint32_t crc32 = 0;
    uint32_t localHeaderOffset = 0;
};

// Pure C++17 zero-dependency standard PKZIP (Store + IEEE CRC-32 + UTF-8 flag) builder.
class ZipWriter {
public:
    void addBytes(const std::string& archivePath, const void* data, size_t len);
    void addText(const std::string& archivePath, const std::string& text);
    bool addFileFromDisk(const std::string& archivePath, const std::wstring& diskPath);

    bool writeArchive(const std::wstring& zipPath, std::string& outError) const;
    size_t entryCount() const { return m_entries.size(); }

    static uint32_t computeCrc32(const uint8_t* data, size_t len);

private:
    std::vector<ZipEntry> m_entries;
};

} // namespace lab
