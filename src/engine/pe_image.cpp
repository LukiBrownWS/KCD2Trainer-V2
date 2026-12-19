#include "engine/pe_image.hpp"

#include <cstring>

namespace kt {
namespace {

template <class T>
bool get(const std::uint8_t* data, std::size_t size, std::size_t offset, T& out) {
    if (offset > size || size - offset < sizeof(T)) return false;
    std::memcpy(&out, data + offset, sizeof(T));
    return true;
}

constexpr std::uint32_t kScnExecute = 0x20000000;
constexpr std::uint32_t kScnRead = 0x40000000;
constexpr std::uint32_t kScnWrite = 0x80000000;

}  // namespace

const Section* ImageView::section_of(std::uintptr_t address) const {
    for (const Section& s : sections)
        if (address >= s.start && address - s.start < s.size) return &s;
    return nullptr;
}

const Section* ImageView::find(std::string_view name) const {
    for (const Section& s : sections)
        if (s.name == name) return &s;
    return nullptr;
}

std::optional<ImageView> parse_pe_image(const std::uint8_t* local, std::uintptr_t base, std::size_t available) {
    if (!local || available < 0x40) return std::nullopt;
    std::uint16_t mz = 0;
    std::int32_t nt_offset = 0;
    if (!get(local, available, 0, mz) || mz != 0x5A4D) return std::nullopt;
    if (!get(local, available, 0x3C, nt_offset) || nt_offset <= 0) return std::nullopt;
    const std::size_t nt = static_cast<std::size_t>(nt_offset);
    std::uint32_t signature = 0;
    std::uint16_t section_count = 0, optional_size = 0, magic = 0;
    std::uint32_t image_size = 0;
    if (!get(local, available, nt, signature) || signature != 0x00004550) return std::nullopt;
    if (!get(local, available, nt + 6, section_count)) return std::nullopt;
    if (!get(local, available, nt + 20, optional_size)) return std::nullopt;
    const std::size_t optional = nt + 24;
    if (!get(local, available, optional, magic) || magic != 0x20B) return std::nullopt;  // PE32+
    if (!get(local, available, optional + 56, image_size)) return std::nullopt;

    ImageView view;
    view.base = base;
    view.local = local;
    view.size = image_size < available ? image_size : available;

    std::size_t header = optional + optional_size;
    for (std::uint16_t i = 0; i < section_count; ++i, header += 40) {
        char name[9] = {};
        std::uint32_t virtual_size = 0, virtual_address = 0, characteristics = 0;
        if (header + 40 > available) return std::nullopt;
        std::memcpy(name, local + header, 8);
        get(local, available, header + 8, virtual_size);
        get(local, available, header + 12, virtual_address);
        get(local, available, header + 36, characteristics);
        if (virtual_address >= view.size) continue;
        Section s;
        s.name = name;
        s.start = base + virtual_address;
        s.size = virtual_size;
        if (virtual_address + static_cast<std::size_t>(s.size) > view.size) s.size = view.size - virtual_address;
        s.exec = (characteristics & kScnExecute) != 0;
        s.read = (characteristics & kScnRead) != 0;
        s.write = (characteristics & kScnWrite) != 0;
        view.sections.push_back(std::move(s));
    }
    if (view.sections.empty()) return std::nullopt;
    return view;
}

}  // namespace kt
