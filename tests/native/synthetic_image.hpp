// Builds a PE32+ image in memory with .text (code), .rdata and .data sections, plus a fake heap,
// so the engine primitives can be tested without the game.
#pragma once

#include <cstring>
#include <map>
#include <vector>

#include "engine/memory.hpp"
#include "engine/pe_image.hpp"

namespace kt_test {

struct SyntheticImage {
    static constexpr std::uintptr_t kBase = 0x180000000ull;
    static constexpr std::uint32_t kText = 0x1000, kRdata = 0x20000, kData = 0x40000, kSize = 0x60000;
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(kSize, 0xCC);

    SyntheticImage() {
        std::memset(bytes.data(), 0, 0x400);
        put16(0, 0x5A4D);
        put32(0x3C, 0x80);
        put32(0x80, 0x00004550);
        put16(0x86, 3);          // sections
        put16(0x94, 0xF0);       // SizeOfOptionalHeader
        put16(0x98, 0x20B);      // PE32+
        put32(0x98 + 56, kSize); // SizeOfImage
        section(0, ".text", kText, kRdata - kText, 0x60000020);
        section(1, ".rdata", kRdata, kData - kRdata, 0x40000040);
        section(2, ".data", kData, kSize - kData, 0xC0000040);
        std::memset(bytes.data() + kRdata, 0, kSize - kRdata);
    }
    void section(int i, const char* name, std::uint32_t rva, std::uint32_t vsize, std::uint32_t flags) {
        const std::size_t h = 0x98 + 0xF0 + static_cast<std::size_t>(i) * 40;
        std::memcpy(bytes.data() + h, name, std::strlen(name));
        put32(h + 8, vsize);
        put32(h + 12, rva);
        put32(h + 36, flags);
    }
    void put(std::uint32_t rva, const void* data, std::size_t n) { std::memcpy(bytes.data() + rva, data, n); }
    void put16(std::uint32_t rva, std::uint16_t v) { put(rva, &v, 2); }
    void put32(std::uint32_t rva, std::uint32_t v) { put(rva, &v, 4); }
    void put64(std::uint32_t rva, std::uint64_t v) { put(rva, &v, 8); }
    void put_bytes(std::uint32_t rva, std::initializer_list<int> list) {
        for (int b : list) bytes[rva++] = static_cast<std::uint8_t>(b);
    }
    kt::ImageView view() const { return *kt::parse_pe_image(bytes.data(), kBase, bytes.size()); }

    // Emits TypeDescriptor (in .data), CompleteObjectLocator and vtable (in .rdata); returns the vtable.
    std::uintptr_t add_class(const char* mangled, std::uint32_t td_rva, std::uint32_t col_rva, std::uint32_t vt_rva,
                             std::uint32_t first_fn_rva) {
        put(td_rva + 0x10, mangled, std::strlen(mangled) + 1);
        put32(col_rva, 1);
        put32(col_rva + 4, 0);
        put32(col_rva + 12, td_rva);
        put32(col_rva + 20, col_rva);
        put64(vt_rva - 8, kBase + col_rva);
        put64(vt_rva, kBase + first_fn_rva);
        return kBase + vt_rva;
    }
};

// Image bytes plus heap regions at arbitrary addresses.
struct FakeMemory final : kt::MemoryReader {
    std::map<std::uintptr_t, std::vector<std::uint8_t>> regions;
    bool read(std::uintptr_t address, void* out, std::size_t size) const override {
        for (const auto& [start, data] : regions) {
            if (address >= start && address + size <= start + data.size()) {
                std::memcpy(out, data.data() + (address - start), size);
                return true;
            }
        }
        return false;
    }
    void put64(std::uintptr_t address, std::uint64_t value) {
        for (auto& [start, data] : regions) {
            if (address >= start && address + 8 <= start + data.size()) {
                std::memcpy(data.data() + (address - start), &value, 8);
                return;
            }
        }
    }
};

}  // namespace kt_test
