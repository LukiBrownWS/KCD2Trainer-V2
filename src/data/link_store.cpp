#include "data/link_store.hpp"

#include "data/link_code.hpp"

#ifdef _WIN32
#include <windows.h>
#include "core/paths.hpp"
#endif

namespace kt {
namespace {

constexpr char kHeader[] = "KT-LINK v1";

std::string to_lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

// FNV-1a 64-bit over the key, so any host text maps to a short, safe, stable file name.
std::uint64_t fnv1a(std::string_view s) {
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

}  // namespace

std::string link_store_key(std::string_view host, std::uint16_t port) {
    if (host.empty()) return {};
    return to_lower(host) + ":" + std::to_string(port);
}

std::string link_store_filename(std::string_view server_key) {
    const std::uint64_t h = fnv1a(server_key);
    static const char kHex[] = "0123456789abcdef";
    std::string name;
    for (int shift = 60; shift >= 0; shift -= 4) name += kHex[(h >> shift) & 0xF];
    name += ".code";
    return name;
}

std::string format_link_record(std::string_view server_key, std::string_view code) {
    std::string out = kHeader;
    out += '\n';
    out.append(server_key);
    out += '\n';
    out.append(code);
    out += '\n';
    return out;
}

std::string parse_link_record(std::string_view contents, std::string_view server_key) {
    // Expect exactly three leading lines: the header, the server key, the code.
    auto next_line = [&contents](std::size_t& pos) -> std::string_view {
        if (pos > contents.size()) return {};
        const std::size_t nl = contents.find('\n', pos);
        std::size_t end = nl == std::string_view::npos ? contents.size() : nl;
        std::string_view line = contents.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);  // tolerate CRLF
        pos = nl == std::string_view::npos ? contents.size() + 1 : nl + 1;
        return line;
    };
    std::size_t pos = 0;
    if (next_line(pos) != kHeader) return {};
    if (next_line(pos) != server_key) return {};  // a different server's file (hash collision): ignore
    std::string code(next_line(pos));
    if (!is_valid_link_code(code)) return {};
    return code;
}

#ifdef _WIN32
namespace {

std::wstring link_file_path(std::string_view server_key) {
    const std::string name = link_store_filename(server_key);  // pure ASCII hex + ".code"
    return paths::links_dir() + L"\\" + std::wstring(name.begin(), name.end());
}

}  // namespace

std::string remembered_link_code(std::string_view host, std::uint16_t port) {
    const std::string key = link_store_key(host, port);
    if (key.empty()) return random_link_code();  // no server to key on: usable but not stored

    const std::wstring path = link_file_path(key);
    std::string contents;
    if (paths::read_file(path, contents)) {
        const std::string stored = parse_link_record(contents, key);
        if (!stored.empty()) return stored;  // reuse the remembered code
    }

    const std::string code = random_link_code();
    if (code.empty()) return {};  // RNG failed: nothing to use or store
    CreateDirectoryW(paths::app_dir().c_str(), nullptr);
    CreateDirectoryW(paths::links_dir().c_str(), nullptr);
    paths::write_file_atomic(path, format_link_record(key, code));  // still usable if the write fails
    return code;
}

void remember_link_code(std::string_view host, std::uint16_t port, std::string_view code) {
    const std::string key = link_store_key(host, port);
    if (key.empty() || !is_valid_link_code(code)) return;
    CreateDirectoryW(paths::app_dir().c_str(), nullptr);
    CreateDirectoryW(paths::links_dir().c_str(), nullptr);
    paths::write_file_atomic(link_file_path(key), format_link_record(key, code));
}
#endif

}  // namespace kt
