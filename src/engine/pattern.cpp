#include "engine/pattern.hpp"

#include <cctype>
#include <string>

namespace kt {
namespace {

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// Matches tokens[t..] at data[pos..]; records the marker offset. Gaps backtrack over their range.
bool match_at(const std::uint8_t* data, std::size_t size, const std::vector<PatternToken>& tokens, std::size_t t,
              std::size_t pos, std::size_t& marker) {
    for (; t < tokens.size(); ++t) {
        const PatternToken& token = tokens[t];
        switch (token.kind) {
            case PatternToken::Kind::Marker:
                marker = pos;
                break;
            case PatternToken::Kind::Any:
                if (pos >= size) return false;
                ++pos;
                break;
            case PatternToken::Kind::Byte:
                if (pos >= size || data[pos] != token.value) return false;
                ++pos;
                break;
            case PatternToken::Kind::Gap:
                for (int skip = token.gap_min; skip <= token.gap_max; ++skip) {
                    std::size_t saved = marker;
                    if (pos + static_cast<std::size_t>(skip) <= size &&
                        match_at(data, size, tokens, t + 1, pos + static_cast<std::size_t>(skip), marker))
                        return true;
                    marker = saved;
                }
                return false;
        }
    }
    return true;
}

}  // namespace

std::optional<Pattern> parse_pattern(std::string_view text) {
    Pattern pattern;
    std::size_t i = 0;
    bool has_marker = false;
    while (i < text.size()) {
        char c = text[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }
        if (c == '|') {
            if (has_marker) return std::nullopt;
            has_marker = true;
            pattern.tokens.push_back({PatternToken::Kind::Marker});
            ++i;
            continue;
        }
        if (c == '?') {
            pattern.tokens.push_back({PatternToken::Kind::Any});
            ++pattern.min_length;
            i += (i + 1 < text.size() && text[i + 1] == '?') ? 2 : 1;
            continue;
        }
        if (c == '[') {
            std::size_t close = text.find(']', i);
            if (close == std::string_view::npos) return std::nullopt;
            std::string body(text.substr(i + 1, close - i - 1));
            std::size_t dash = body.find('-');
            if (dash == std::string::npos) return std::nullopt;
            int lo = std::atoi(body.substr(0, dash).c_str());
            int hi = std::atoi(body.substr(dash + 1).c_str());
            if (lo < 0 || hi < lo || hi > 64) return std::nullopt;
            PatternToken gap{PatternToken::Kind::Gap};
            gap.gap_min = lo;
            gap.gap_max = hi;
            pattern.tokens.push_back(gap);
            pattern.min_length += static_cast<std::size_t>(lo);
            i = close + 1;
            continue;
        }
        if (i + 1 >= text.size()) return std::nullopt;
        int hi = hex_value(text[i]), lo = hex_value(text[i + 1]);
        if (hi < 0 || lo < 0) return std::nullopt;
        PatternToken byte{PatternToken::Kind::Byte};
        byte.value = static_cast<std::uint8_t>(hi * 16 + lo);
        pattern.tokens.push_back(byte);
        ++pattern.min_length;
        i += 2;
    }
    if (pattern.min_length == 0) return std::nullopt;
    return pattern;
}

std::vector<std::size_t> find_pattern(const std::uint8_t* data, std::size_t size, const Pattern& pattern,
                                      std::size_t max_results) {
    std::vector<std::size_t> hits;
    if (!data || size < pattern.min_length || pattern.tokens.empty()) return hits;
    // First concrete byte speeds the scan up.
    int first_byte = -1;
    std::size_t first_index = 0;
    for (const PatternToken& t : pattern.tokens) {
        if (t.kind == PatternToken::Kind::Byte) {
            first_byte = t.value;
            break;
        }
        if (t.kind == PatternToken::Kind::Gap) break;
        if (t.kind == PatternToken::Kind::Any) ++first_index;
    }
    for (std::size_t pos = 0; pos + pattern.min_length <= size; ++pos) {
        if (first_byte >= 0 && data[pos + first_index] != static_cast<std::uint8_t>(first_byte)) continue;
        std::size_t marker = pos;
        if (match_at(data, size, pattern.tokens, 0, pos, marker)) {
            hits.push_back(marker);
            if (hits.size() >= max_results) break;
        }
    }
    return hits;
}

std::vector<std::uintptr_t> find_in_code(const ImageView& image, const Pattern& pattern, std::size_t max_results) {
    std::vector<std::uintptr_t> result;
    for (const Section& s : image.sections) {
        if (!s.exec || !image.contains(s.start, s.size)) continue;
        for (std::size_t off : find_pattern(image.ptr(s.start), s.size, pattern, max_results - result.size())) {
            result.push_back(s.start + off);
            if (result.size() >= max_results) return result;
        }
    }
    return result;
}

std::optional<std::uintptr_t> rip_target(const ImageView& image, std::uintptr_t site, int displacement_offset,
                                         int instruction_length) {
    std::int32_t displacement = 0;
    if (!image.read(site + static_cast<std::uintptr_t>(displacement_offset), displacement)) return std::nullopt;
    return site + static_cast<std::uintptr_t>(instruction_length) + static_cast<std::intptr_t>(displacement);
}

}  // namespace kt
