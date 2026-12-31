#pragma once

#include "StateSerializer.hpp"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace gridlet::KitArchive {

namespace detail {

inline uint32_t crc32(const uint8_t* data, size_t size) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = -(static_cast<int32_t>(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

inline void writeU16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

inline void writeU32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

inline uint16_t readU16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readU32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

inline bool readFileBytes(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f.is_open()) return false;
    const auto sz = f.tellg();
    if (sz < 0) return false;
    out.resize(static_cast<size_t>(sz));
    f.seekg(0, std::ios::beg);
    if (sz > 0) {
        f.read(reinterpret_cast<char*>(out.data()), sz);
    }
    return f.good() || f.eof();
}

struct ZipEntry {
    std::string name;
    std::vector<uint8_t> data;
};

inline bool writeZipStore(const std::string& zipPath, const std::vector<ZipEntry>& entries) {
    std::vector<uint8_t> fileBuf;
    std::vector<uint8_t> centralDir;

    for (const auto& e : entries) {
        const uint32_t offset = static_cast<uint32_t>(fileBuf.size());
        const uint32_t crc = crc32(e.data.data(), e.data.size());
        const uint32_t size = static_cast<uint32_t>(e.data.size());
        const uint16_t nameLen = static_cast<uint16_t>(e.name.size());

        // Local file header (30 bytes + name)
        writeU32(fileBuf, 0x04034B50u);
        writeU16(fileBuf, 20);      // version needed
        writeU16(fileBuf, 0);       // flags
        writeU16(fileBuf, 0);       // method = STORE (0)
        writeU16(fileBuf, 0);       // mod time
        writeU16(fileBuf, 0);       // mod date
        writeU32(fileBuf, crc);
        writeU32(fileBuf, size);
        writeU32(fileBuf, size);
        writeU16(fileBuf, nameLen);
        writeU16(fileBuf, 0);       // extra len
        fileBuf.insert(fileBuf.end(), e.name.begin(), e.name.end());
        fileBuf.insert(fileBuf.end(), e.data.begin(), e.data.end());

        // Central directory header (46 bytes + name)
        writeU32(centralDir, 0x02014B50u);
        writeU16(centralDir, 20);   // version made by
        writeU16(centralDir, 20);   // version needed
        writeU16(centralDir, 0);    // flags
        writeU16(centralDir, 0);    // method = STORE
        writeU16(centralDir, 0);    // mod time
        writeU16(centralDir, 0);    // mod date
        writeU32(centralDir, crc);
        writeU32(centralDir, size);
        writeU32(centralDir, size);
        writeU16(centralDir, nameLen);
        writeU16(centralDir, 0);    // extra len
        writeU16(centralDir, 0);    // comment len
        writeU16(centralDir, 0);    // disk start
        writeU16(centralDir, 0);    // int attrs
        writeU32(centralDir, 0);    // ext attrs
        writeU32(centralDir, offset);
        centralDir.insert(centralDir.end(), e.name.begin(), e.name.end());
    }

    const uint32_t cdOffset = static_cast<uint32_t>(fileBuf.size());
    const uint32_t cdSize = static_cast<uint32_t>(centralDir.size());
    const uint16_t count = static_cast<uint16_t>(entries.size());

    fileBuf.insert(fileBuf.end(), centralDir.begin(), centralDir.end());

    // End of central directory (22 bytes)
    writeU32(fileBuf, 0x06054B50u);
    writeU16(fileBuf, 0);
    writeU16(fileBuf, 0);
    writeU16(fileBuf, count);
    writeU16(fileBuf, count);
    writeU32(fileBuf, cdSize);
    writeU32(fileBuf, cdOffset);
    writeU16(fileBuf, 0);

    std::ofstream out(zipPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(reinterpret_cast<const char*>(fileBuf.data()), static_cast<std::streamsize>(fileBuf.size()));
    return out.good();
}

inline bool readZipStore(const std::string& zipPath, std::vector<ZipEntry>& outEntries) {
    std::vector<uint8_t> buf;
    if (!readFileBytes(zipPath, buf) || buf.size() < 22) return false;

    // Locate EOCD
    size_t eocd = std::string::npos;
    for (size_t i = buf.size() - 22; ; --i) {
        if (readU32(buf.data() + i) == 0x06054B50u) {
            eocd = i;
            break;
        }
        if (i == 0) break;
    }
    if (eocd == std::string::npos) return false;

    const uint16_t count = readU16(buf.data() + eocd + 10);
    const uint32_t cdOffset = readU32(buf.data() + eocd + 16);
    if (cdOffset >= buf.size()) return false;

    outEntries.clear();
    size_t pos = cdOffset;
    for (uint16_t i = 0; i < count; ++i) {
        if (pos + 46 > buf.size() || readU32(buf.data() + pos) != 0x02014B50u) return false;
        const uint16_t method = readU16(buf.data() + pos + 10);
        const uint32_t size = readU32(buf.data() + pos + 24);
        const uint16_t nameLen = readU16(buf.data() + pos + 28);
        const uint16_t extraLen = readU16(buf.data() + pos + 30);
        const uint16_t commentLen = readU16(buf.data() + pos + 32);
        const uint32_t localOff = readU32(buf.data() + pos + 42);

        if (pos + 46 + nameLen > buf.size()) return false;
        std::string name(reinterpret_cast<const char*>(buf.data() + pos + 46), nameLen);
        pos += 46 + nameLen + extraLen + commentLen;

        if (method != 0) continue; // Only STORE supported (matches saveKitZip)
        if (localOff + 30 > buf.size() || readU32(buf.data() + localOff) != 0x04034B50u) return false;
        const uint16_t lNameLen = readU16(buf.data() + localOff + 26);
        const uint16_t lExtraLen = readU16(buf.data() + localOff + 28);
        const size_t dataStart = static_cast<size_t>(localOff) + 30 + lNameLen + lExtraLen;
        if (dataStart + size > buf.size()) return false;

        ZipEntry entry;
        entry.name = std::move(name);
        entry.data.assign(buf.begin() + static_cast<ptrdiff_t>(dataStart),
                          buf.begin() + static_cast<ptrdiff_t>(dataStart + size));
        outEntries.push_back(std::move(entry));
    }
    return true;
}

inline std::string sanitizeFilename(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-') {
            out += c;
        } else {
            out += '_';
        }
    }
    return out.empty() ? "sample.wav" : out;
}

} // namespace detail

// Saves a KitState and all referenced sample files into a portable .zip archive.
inline bool saveKitZip(const std::string& zipPath, const KitState& state) {
    if (zipPath.empty()) return false;

    KitState relativeState = state;
    std::vector<detail::ZipEntry> entries;
    std::map<std::string, std::string> dedup; // absPath -> zipRelPath

    for (int i = 0; i < kNumPads; ++i) {
        const std::string& absPath = state.samplePaths[static_cast<size_t>(i)];
        if (absPath.empty()) continue;

        auto it = dedup.find(absPath);
        if (it != dedup.end()) {
            relativeState.samplePaths[static_cast<size_t>(i)] = it->second;
            continue;
        }

        std::vector<uint8_t> bytes;
        if (!detail::readFileBytes(absPath, bytes)) {
            relativeState.samplePaths[static_cast<size_t>(i)].clear();
            continue;
        }

        const size_t slash = absPath.find_last_of("/\\");
        const std::string base = (slash == std::string::npos) ? absPath : absPath.substr(slash + 1);
        char prefix[16];
        std::snprintf(prefix, sizeof(prefix), "samples/p%02d_", i + 1);
        const std::string relPath = std::string(prefix) + detail::sanitizeFilename(base);

        detail::ZipEntry e;
        e.name = relPath;
        e.data = std::move(bytes);
        entries.push_back(std::move(e));

        dedup[absPath] = relPath;
        relativeState.samplePaths[static_cast<size_t>(i)] = relPath;
    }

    const std::string json = StateSerializer::serialize(relativeState);
    detail::ZipEntry jsonEntry;
    jsonEntry.name = "kit.json";
    jsonEntry.data.assign(json.begin(), json.end());
    entries.insert(entries.begin(), std::move(jsonEntry));

    return detail::writeZipStore(zipPath, entries);
}

// Loads a .zip kit archive, extracts samples to extractDir (defaults to <zip>_samples),
// and populates outState with resolved absolute paths.
inline bool loadKitZip(const std::string& zipPath, KitState& outState, std::string extractDir = "") {
    if (zipPath.empty()) return false;

    std::vector<detail::ZipEntry> entries;
    if (!detail::readZipStore(zipPath, entries)) return false;

    std::string json;
    for (const auto& e : entries) {
        if (e.name == "kit.json") {
            json.assign(e.data.begin(), e.data.end());
            break;
        }
    }
    if (json.empty() || !StateSerializer::deserialize(json, outState)) return false;

    if (extractDir.empty()) {
        namespace fs = std::filesystem;
        fs::path p(zipPath);
        extractDir = (p.parent_path() / (p.stem().string() + "_samples")).string();
    }

    std::error_code ec;
    std::filesystem::create_directories(extractDir, ec);
    if (ec) return false;

    std::map<std::string, std::string> extractedMap;
    for (const auto& e : entries) {
        if (e.name == "kit.json") continue;
        // Guard against zip-slip path traversal
        if (e.name.find("..") != std::string::npos) continue;
        std::filesystem::path target = std::filesystem::path(extractDir) / e.name;
        std::filesystem::create_directories(target.parent_path(), ec);
        std::ofstream f(target, std::ios::binary | std::ios::trunc);
        if (f.is_open()) {
            f.write(reinterpret_cast<const char*>(e.data.data()), static_cast<std::streamsize>(e.data.size()));
            extractedMap[e.name] = target.string();
        }
    }

    for (int i = 0; i < kNumPads; ++i) {
        const std::string& rel = outState.samplePaths[static_cast<size_t>(i)];
        auto it = extractedMap.find(rel);
        if (it != extractedMap.end()) {
            outState.samplePaths[static_cast<size_t>(i)] = it->second;
        }
    }
    return true;
}

} // namespace gridlet::KitArchive
