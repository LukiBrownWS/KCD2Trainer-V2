// A view of a loaded PE32+ image: sections with their protection, and translation from the
// image's address space to local bytes (the same pointer for a real module, a buffer in tests).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kt {

struct Section {
    std::string name;
    std::uintptr_t start = 0;  // absolute address in the image's address space
    std::size_t size = 0;
    bool exec = false;
    bool read = false;
    bool write = false;
};

struct ImageView {
    std::uintptr_t base = 0;
    std::size_t size = 0;
    const std::uint8_t* local = nullptr;  // bytes of the image, local[0] is at `base`
    std::vector<Section> sections;

    bool contains(std::uintptr_t address, std::size_t length = 1) const {
        return address >= base && length <= size && address - base <= size - length;
    }
    const std::uint8_t* ptr(std::uintptr_t address) const { return local + (address - base); }
    const Section* section_of(std::uintptr_t address) const;
    const Section* find(std::string_view name) const;
    bool in_exec(std::uintptr_t address) const {
        const Section* s = section_of(address);
        return s && s->exec;
    }

    template <class T>
    bool read(std::uintptr_t address, T& out) const {
        if (!contains(address, sizeof(T))) return false;
        __builtin_memcpy(&out, ptr(address), sizeof(T));
        return true;
    }
};

// Parses the headers at `local`. `available` bounds every header read; the result's size is
// SizeOfImage clamped to `available`.
std::optional<ImageView> parse_pe_image(const std::uint8_t* local, std::uintptr_t base, std::size_t available);

}  // namespace kt
