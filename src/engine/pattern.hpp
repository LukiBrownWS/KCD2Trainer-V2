// Byte signatures: hex bytes, `??` wildcards, `|` marks the result position, `[a-b]` is a gap of
// a to b arbitrary bytes. "48 8B C8 FF D2 | 48 8B 0D ?? ?? ?? ?? 48 85 C9 [2-6] 48 8B 01".
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "engine/pe_image.hpp"

namespace kt {

struct PatternToken {
    enum class Kind { Byte, Any, Gap, Marker } kind = Kind::Byte;
    std::uint8_t value = 0;
    int gap_min = 0;
    int gap_max = 0;
};

struct Pattern {
    std::vector<PatternToken> tokens;
    std::size_t min_length = 0;
};

std::optional<Pattern> parse_pattern(std::string_view text);

// Offsets (of the marker, or of the match start without one) of matches in data[0, size).
std::vector<std::size_t> find_pattern(const std::uint8_t* data, std::size_t size, const Pattern& pattern,
                                      std::size_t max_results = 8);

// Absolute addresses of matches inside the image's executable sections.
std::vector<std::uintptr_t> find_in_code(const ImageView& image, const Pattern& pattern, std::size_t max_results = 8);

// A RIP-relative operand: target = site + instruction_length + int32 at site + displacement_offset.
std::optional<std::uintptr_t> rip_target(const ImageView& image, std::uintptr_t site, int displacement_offset,
                                         int instruction_length);

}  // namespace kt
