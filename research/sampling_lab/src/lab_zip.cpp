#include "lab_zip.hpp"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>

namespace fs = std::filesystem;

namespace lab {

namespace {

void writeLe16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void writeLe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

void currentDosTimeDate(uint16_t& dosTime, uint16_t& dosDate) {
    std::time_t tt = std::time(nullptr);
    std::tm lt{};
    localtime_s(&lt, &tt);
    const int yr = std::max(1980, lt.tm_year + 1900);
    dosTime = static_cast<uint16_t>(((lt.tm_hour & 0x1F) << 11) |
                                    ((lt.tm_min & 0x3F) << 5) |
                                    ((lt.tm_sec / 2) & 0x1F));
    dosDate = static_cast<uint16_t>((((yr - 1980) & 0x7F) << 9) |
                                    (((lt.tm_mon + 1) & 0x0F) << 5) |
                                    (lt.tm_mday & 0x1F));
}

std::string normalizeZipPath(std::string p) {
    for (char& ch : p) {
        if (ch == '\\') ch = '/';
    }
    if (p.empty() || p.size() >= UINT16_MAX || p.front() == '/' || p.back() == '/' ||
        p.find(':') != p.npos || p.find('\0') != p.npos || p.find("//") != p.npos)
        throw std::invalid_argument("Invalid ZIP entry name");
    if (std::any_of(p.begin(), p.end(), [](unsigned char c) { return c < 32 || c == 127; }))
        throw std::invalid_argument("Unsafe ZIP entry name");
    for (const auto& part : fs::u8path(p)) {
        const auto name = part.native();
        if (name.empty() || name.back() == '.' || name.back() == ' ' || part == ".." || part == ".")
            throw std::invalid_argument("Unsafe ZIP entry name");
    }
    return p;
}

} // namespace

uint32_t ZipWriter::computeCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = (crc & 1U) ? 0xEDB88320U : 0U;
            crc = (crc >> 1) ^ mask;
        }
    }
    return ~crc;
}

void ZipWriter::addBytes(const std::string& archivePath, const void* data, size_t len) {
    if (len >= UINT32_MAX || (len && !data)) throw std::invalid_argument("Invalid ZIP entry data");
    ZipEntry e;
    e.archivePath = normalizeZipPath(archivePath);
    if (len > 0 && data != nullptr) {
        e.data.resize(len);
        std::memcpy(e.data.data(), data, len);
        e.crc32 = computeCrc32(e.data.data(), e.data.size());
    } else {
        e.crc32 = 0;
    }
    m_entries.push_back(std::move(e));
}

void ZipWriter::addText(const std::string& archivePath, const std::string& text) {
    addBytes(archivePath, text.data(), text.size());
}

bool ZipWriter::addFileFromDisk(const std::string& archivePath, const std::wstring& diskPath) {
    std::ifstream in(fs::path(diskPath), std::ios::binary | std::ios::ate);
    if (!in.is_open()) return false;
    const auto sz = in.tellg();
    if (sz < 0 || sz >= UINT32_MAX) return false;
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    if (sz > 0) {
        in.seekg(0, std::ios::beg);
        if (!in.read(reinterpret_cast<char*>(buf.data()), sz)) return false;
    }
    addBytes(archivePath, buf.data(), buf.size());
    return true;
}

bool ZipWriter::writeArchive(const std::wstring& zipPath, std::string& outError) const {
    outError.clear();
    uint64_t size = 22;
    std::set<std::string> names;
    for (const auto& e : m_entries) {
        if (!names.insert(e.archivePath).second) {
            outError = "Duplicate ZIP entry name.";
            return false;
        }
        size += 76 + 2 * e.archivePath.size() + e.data.size();
    }
    if (m_entries.size() >= UINT16_MAX || size >= UINT32_MAX) {
        outError = "Archive exceeds ZIP32 limits.";
        return false;
    }
    const auto parent = fs::path(zipPath).parent_path();
    std::error_code ec;
    if (!parent.empty()) fs::create_directories(parent, ec);

    std::ofstream out(fs::path(zipPath), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        outError = "Unable to open output ZIP path for writing.";
        return false;
    }

    uint16_t dosTime = 0, dosDate = 0;
    currentDosTimeDate(dosTime, dosDate);

    std::vector<uint32_t> offsets(m_entries.size(), 0);
    std::vector<uint8_t> hdr;
    size_t cursor = 0;

    for (size_t i = 0; i < m_entries.size(); ++i) {
        const ZipEntry& e = m_entries[i];
        offsets[i] = static_cast<uint32_t>(cursor);

        hdr.clear();
        writeLe32(hdr, 0x04034B50U); // Local file header signature
        writeLe16(hdr, 20);          // Version needed
        writeLe16(hdr, 0x0800U);     // UTF-8 path encoding flag
        writeLe16(hdr, 0);           // Store (method 0)
        writeLe16(hdr, dosTime);
        writeLe16(hdr, dosDate);
        writeLe32(hdr, e.crc32);
        writeLe32(hdr, static_cast<uint32_t>(e.data.size()));
        writeLe32(hdr, static_cast<uint32_t>(e.data.size()));
        writeLe16(hdr, static_cast<uint16_t>(e.archivePath.size()));
        writeLe16(hdr, 0);           // Extra field length
        hdr.insert(hdr.end(), e.archivePath.begin(), e.archivePath.end());

        out.write(reinterpret_cast<const char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
        if (!e.data.empty()) {
            out.write(reinterpret_cast<const char*>(e.data.data()), static_cast<std::streamsize>(e.data.size()));
        }
        cursor += hdr.size() + e.data.size();
    }

    const uint32_t cdOffset = static_cast<uint32_t>(cursor);
    uint32_t cdSize = 0;

    for (size_t i = 0; i < m_entries.size(); ++i) {
        const ZipEntry& e = m_entries[i];
        hdr.clear();
        writeLe32(hdr, 0x02014B50U); // Central directory header signature
        writeLe16(hdr, 0x0014U);     // Version made by
        writeLe16(hdr, 20);          // Version needed
        writeLe16(hdr, 0x0800U);     // UTF-8 path flag
        writeLe16(hdr, 0);           // Store
        writeLe16(hdr, dosTime);
        writeLe16(hdr, dosDate);
        writeLe32(hdr, e.crc32);
        writeLe32(hdr, static_cast<uint32_t>(e.data.size()));
        writeLe32(hdr, static_cast<uint32_t>(e.data.size()));
        writeLe16(hdr, static_cast<uint16_t>(e.archivePath.size()));
        writeLe16(hdr, 0);
        writeLe16(hdr, 0);
        writeLe16(hdr, 0);
        writeLe16(hdr, 0);
        writeLe32(hdr, 0x00000020U); // File attribute
        writeLe32(hdr, offsets[i]);
        hdr.insert(hdr.end(), e.archivePath.begin(), e.archivePath.end());

        out.write(reinterpret_cast<const char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
        cdSize += static_cast<uint32_t>(hdr.size());
    }

    hdr.clear();
    writeLe32(hdr, 0x06054B50U); // End of central directory signature
    writeLe16(hdr, 0);
    writeLe16(hdr, 0);
    writeLe16(hdr, static_cast<uint16_t>(m_entries.size()));
    writeLe16(hdr, static_cast<uint16_t>(m_entries.size()));
    writeLe32(hdr, cdSize);
    writeLe32(hdr, cdOffset);
    writeLe16(hdr, 0);
    out.write(reinterpret_cast<const char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));

    out.close();
    if (!out.good()) {
        outError = "I/O error while flushing ZIP archive.";
        return false;
    }
    return true;
}

} // namespace lab
