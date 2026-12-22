// Test helper: builds a ZIP archive in memory (stored or pre-deflated entries), so the PAK reader
// is exercised on real ZIP structures without any game file.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace kt_test {

struct ZipBuildEntry {
    std::string name;
    std::vector<std::uint8_t> data;  // stored bytes, or raw deflate bytes when method == 8
    std::uint16_t method = 0;
    std::uint32_t uncompressed_size = 0;  // only for method 8
    std::uint16_t flags = 0;
};

inline void put16(std::vector<std::uint8_t>& b, std::uint16_t v) {
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
}
inline void put32(std::vector<std::uint8_t>& b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

inline std::vector<std::uint8_t> build_zip(const std::vector<ZipBuildEntry>& entries) {
    std::vector<std::uint8_t> out, cd;
    for (const auto& e : entries) {
        const std::uint32_t offset = static_cast<std::uint32_t>(out.size());
        const std::uint32_t usize = e.method == 8 ? e.uncompressed_size : static_cast<std::uint32_t>(e.data.size());
        put32(out, 0x04034b50);
        put16(out, 20);
        put16(out, e.flags);
        put16(out, e.method);
        put32(out, 0);  // time/date
        put32(out, 0);  // crc (not checked by the reader)
        put32(out, static_cast<std::uint32_t>(e.data.size()));
        put32(out, usize);
        put16(out, static_cast<std::uint16_t>(e.name.size()));
        put16(out, 0);
        out.insert(out.end(), e.name.begin(), e.name.end());
        out.insert(out.end(), e.data.begin(), e.data.end());

        put32(cd, 0x02014b50);
        put16(cd, 20);
        put16(cd, 20);
        put16(cd, e.flags);
        put16(cd, e.method);
        put32(cd, 0);
        put32(cd, 0);
        put32(cd, static_cast<std::uint32_t>(e.data.size()));
        put32(cd, usize);
        put16(cd, static_cast<std::uint16_t>(e.name.size()));
        put16(cd, 0);
        put16(cd, 0);
        put16(cd, 0);
        put16(cd, 0);
        put32(cd, 0);
        put32(cd, offset);
        cd.insert(cd.end(), e.name.begin(), e.name.end());
    }
    const std::uint32_t cd_offset = static_cast<std::uint32_t>(out.size());
    out.insert(out.end(), cd.begin(), cd.end());
    put32(out, 0x06054b50);
    put16(out, 0);
    put16(out, 0);
    put16(out, static_cast<std::uint16_t>(entries.size()));
    put16(out, static_cast<std::uint16_t>(entries.size()));
    put32(out, static_cast<std::uint32_t>(cd.size()));
    put32(out, cd_offset);
    put16(out, 0);
    return out;
}

inline std::vector<std::uint8_t> bytes_of(const std::string& s) { return {s.begin(), s.end()}; }

}  // namespace kt_test
