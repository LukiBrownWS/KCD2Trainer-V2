#include "engine/rtti.hpp"

#include <cstring>
#include <string>

namespace kt {
namespace {

std::uintptr_t find_bytes(const ImageView& image, const Section& s, const void* needle, std::size_t length,
                          std::size_t from = 0) {
    if (!image.contains(s.start, s.size) || length == 0 || s.size < length) return 0;
    const std::uint8_t* hay = image.ptr(s.start);
    const std::uint8_t first = *static_cast<const std::uint8_t*>(needle);
    for (std::size_t i = from; i + length <= s.size; ++i) {
        if (hay[i] == first && std::memcmp(hay + i, needle, length) == 0) return s.start + i;
    }
    return 0;
}

}  // namespace

std::uintptr_t find_type_descriptor(const ImageView& image, std::string_view mangled_name) {
    std::string needle(mangled_name);
    needle.push_back('\0');
    for (const Section& s : image.sections) {
        if (s.exec) continue;
        std::uintptr_t hit = find_bytes(image, s, needle.data(), needle.size());
        if (hit >= image.base + 0x10) return hit - 0x10;
    }
    return 0;
}

std::uintptr_t find_vtable_by_rtti(const ImageView& image, std::string_view mangled_name) {
    const std::uintptr_t descriptor = find_type_descriptor(image, mangled_name);
    if (!descriptor) return 0;
    const auto descriptor_rva = static_cast<std::int32_t>(descriptor - image.base);

    for (const Section& s : image.sections) {
        if (s.exec || !image.contains(s.start, s.size)) continue;
        const std::uint8_t* data = image.ptr(s.start);
        for (std::size_t i = 0; i + 0x18 <= s.size; i += 4) {
            std::uint32_t signature, offset;
            std::int32_t type_rva, self_rva;
            std::memcpy(&signature, data + i, 4);
            if (signature != 1) continue;
            std::memcpy(&offset, data + i + 4, 4);
            std::memcpy(&type_rva, data + i + 12, 4);
            std::memcpy(&self_rva, data + i + 20, 4);
            const std::uintptr_t locator = s.start + i;
            if (offset != 0 || type_rva != descriptor_rva ||
                self_rva != static_cast<std::int32_t>(locator - image.base))
                continue;
            // The vtable's slot -1 holds the locator's address.
            for (const Section& r : image.sections) {
                if (r.exec || !image.contains(r.start, r.size)) continue;
                const std::uint8_t* rdata = image.ptr(r.start);
                for (std::size_t j = 0; j + 16 <= r.size; j += 8) {
                    std::uint64_t value;
                    std::memcpy(&value, rdata + j, 8);
                    if (value != locator) continue;
                    const std::uintptr_t vtable = r.start + j + 8;
                    std::uint64_t first = 0;
                    if (image.read(vtable, first) && image.in_exec(first)) return vtable;
                }
            }
        }
    }
    return 0;
}

std::uintptr_t follow_jumps(const ImageView& image, std::uintptr_t function) {
    for (int hop = 0; hop < 2; ++hop) {
        std::uint8_t opcode = 0;
        std::int32_t rel = 0;
        if (!image.read(function, opcode) || opcode != 0xE9 || !image.read(function + 1, rel)) break;
        const std::uintptr_t target = function + 5 + static_cast<std::intptr_t>(rel);
        if (!image.in_exec(target)) break;
        function = target;
    }
    return function;
}

}  // namespace kt
