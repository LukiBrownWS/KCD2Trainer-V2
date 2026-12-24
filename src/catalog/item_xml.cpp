#include "catalog/item_xml.hpp"

namespace kt::items {
namespace {

bool is_name_start(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; }
bool is_name_char(char c) {
    return is_name_start(c) || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == ':';
}
bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

void append_utf8(std::string& out, unsigned long cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

bool decode_reference(std::string_view body, std::string& out) {
    if (body == "amp") return out += '&', true;
    if (body == "lt") return out += '<', true;
    if (body == "gt") return out += '>', true;
    if (body == "quot") return out += '"', true;
    if (body == "apos") return out += '\'', true;
    if (body.size() < 2 || body[0] != '#') return false;
    const bool hex = body[1] == 'x' || body[1] == 'X';
    const std::string_view digits = body.substr(hex ? 2 : 1);
    if (digits.empty() || digits.size() > 8) return false;
    unsigned long cp = 0;
    for (char c : digits) {
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return false;
        cp = cp * (hex ? 16 : 10) + static_cast<unsigned long>(d);
    }
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
    append_utf8(out, cp);
    return true;
}

}  // namespace

const std::string* XmlElement::attr(std::string_view name) const {
    for (const auto& a : attributes)
        if (a.name == name) return &a.value;
    return nullptr;
}

std::string xml_unescape(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size()) {
        if (s[i] == '&') {
            // bounded look-ahead: a reference is at most 12 characters (keeps untrusted text linear)
            const std::size_t rel = s.substr(i + 1, 12).find(';');
            const std::size_t semi = rel == std::string_view::npos ? rel : i + 1 + rel;
            if (semi != std::string_view::npos && decode_reference(s.substr(i + 1, semi - i - 1), out)) {
                i = semi + 1;
                continue;
            }
        }
        out += s[i++];
    }
    return out;
}

std::string xml_escape_attribute(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\n': out += "&#10;"; break;
            case '\r': out += "&#13;"; break;
            case '\t': out += "&#9;"; break;
            default: out += c;
        }
    }
    return out;
}

void xml_for_each_element(std::string_view text, const std::function<void(const XmlElement&)>& fn) {
    std::size_t i = 0;
    const std::size_t n = text.size();
    while (i < n) {
        const std::size_t lt = text.find('<', i);
        if (lt == std::string_view::npos) return;
        if (text.substr(lt, 4) == "<!--") {
            const std::size_t end = text.find("-->", lt + 4);
            if (end == std::string_view::npos) return;
            i = end + 3;
            continue;
        }
        if (text.substr(lt, 9) == "<![CDATA[") {
            const std::size_t end = text.find("]]>", lt + 9);
            if (end == std::string_view::npos) return;
            i = end + 3;
            continue;
        }
        std::size_t j = lt + 1;
        if (j >= n || !is_name_start(text[j])) {  // </end>, <?pi?>, <!DOCTYPE>, stray '<'
            i = lt + 1;
            continue;
        }
        XmlElement el;
        const std::size_t name_start = j;
        while (j < n && is_name_char(text[j])) ++j;
        el.tag.assign(text.substr(name_start, j - name_start));
        // attributes until '>' outside quotes
        bool closed = false;
        while (j < n) {
            while (j < n && is_space(text[j])) ++j;
            if (j >= n) break;
            if (text[j] == '>') {
                closed = true;
                ++j;
                break;
            }
            if (text[j] == '/') {
                ++j;
                continue;
            }
            if (text[j] == '<') break;  // a new tag starts: this one was never closed
            if (!is_name_start(text[j])) {
                ++j;
                continue;
            }
            const std::size_t an = j;
            while (j < n && is_name_char(text[j])) ++j;
            const std::string_view name = text.substr(an, j - an);
            std::size_t p = j;
            while (p < n && is_space(text[p])) ++p;
            if (p >= n || text[p] != '=') continue;
            ++p;
            while (p < n && is_space(text[p])) ++p;
            if (p >= n || (text[p] != '"' && text[p] != '\'')) {  // unquoted value: not an attribute
                j = p;
                continue;
            }
            const char quote = text[p];
            const std::size_t vs = p + 1;
            // The closing quote must come before the next '<' (values never contain raw '<'), so the
            // search is bounded by it - linear on malformed input.
            const std::size_t next_lt = text.find('<', vs);
            const std::size_t limit = next_lt == std::string_view::npos ? n : next_lt;
            const std::size_t ve = text.substr(0, limit).find(quote, vs);
            if (ve == std::string_view::npos) {  // unterminated quote: this tag is malformed
                j = limit;
                break;
            }
            const std::string_view raw = text.substr(vs, ve - vs);
            el.attributes.push_back({std::string(name), xml_unescape(raw)});
            j = ve + 1;
        }
        if (closed && !el.attributes.empty()) fn(el);
        i = j > lt ? j : lt + 1;
    }
}

LocalizationTable parse_localization_table(std::string_view text) {
    LocalizationTable map;
    std::size_t i = 0;
    for (;;) {
        const std::size_t row_start = text.find("<Row>", i);
        if (row_start == std::string_view::npos) break;
        const std::size_t row_end = text.find("</Row>", row_start + 5);
        if (row_end == std::string_view::npos) break;
        const std::string_view row = text.substr(row_start + 5, row_end - row_start - 5);
        std::vector<std::string> cells;
        std::size_t k = 0;
        for (;;) {
            const std::size_t cs = row.find("<Cell>", k);
            if (cs == std::string_view::npos) break;
            const std::size_t ce = row.find("</Cell>", cs + 6);
            if (ce == std::string_view::npos) break;
            cells.push_back(xml_unescape(row.substr(cs + 6, ce - cs - 6)));
            k = ce + 7;
        }
        if (!cells.empty() && !cells[0].empty()) {
            std::string v = cells.size() >= 3 ? cells[2] : std::string();
            if (v.empty() && cells.size() >= 2) v = cells[1];
            map[cells[0]] = std::move(v);
        }
        i = row_end + 6;
    }
    return map;
}

}  // namespace kt::items
