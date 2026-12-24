#include "data/mp_session.hpp"

#include <cstdint>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace kt {

const char* to_string(GameMode mode) {
    return mode == GameMode::Multiplayer ? "multiplayer (KCD:MP)" : "single-player";
}

namespace {

// Windows command-line splitting (CommandLineToArgvW rules, simplified: 2n backslashes + quote ->
// n backslashes and a quote toggle; 2n+1 -> n backslashes and a literal quote).
std::vector<std::wstring> split_args(std::wstring_view s) {
    std::vector<std::wstring> out;
    std::size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (s[i] == L' ' || s[i] == L'\t')) ++i;
        if (i >= s.size()) break;
        std::wstring arg;
        bool quoted = false;
        while (i < s.size() && (quoted || (s[i] != L' ' && s[i] != L'\t'))) {
            if (s[i] == L'\\') {
                std::size_t n = 0;
                while (i < s.size() && s[i] == L'\\') ++n, ++i;
                if (i < s.size() && s[i] == L'"') {
                    arg.append(n / 2, L'\\');
                    if (n % 2) {
                        arg += L'"';
                        ++i;
                    }
                } else {
                    arg.append(n, L'\\');
                }
                continue;
            }
            if (s[i] == L'"') {
                quoted = !quoted;
                ++i;
                continue;
            }
            arg += s[i++];
        }
        out.push_back(arg);
    }
    return out;
}

std::string to_utf8(const std::wstring& w) {
    std::string out;
    for (std::size_t i = 0; i < w.size(); ++i) {
        unsigned cp = static_cast<unsigned>(w[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < w.size()) {
            const unsigned lo = static_cast<unsigned>(w[i + 1]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                ++i;
            }
        }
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
    return out;
}

std::optional<std::wstring> value_after(std::wstring_view command_line, std::wstring_view flag) {
    const auto args = split_args(command_line);
    for (std::size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == flag) return args[i + 1];
    return std::nullopt;
}

bool host_char_ok(wchar_t c) {
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'.' ||
           c == L'-';
}
bool ipv6_char_ok(wchar_t c) {
    return (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F') || (c >= L'0' && c <= L'9') || c == L':' ||
           c == L'.';
}

}  // namespace

std::optional<ServerEndpoint> parse_kcdmp_connect(std::wstring_view command_line) {
    const auto value = value_after(command_line, L"-KcdMp_connect");
    if (!value || value->empty() || value->size() > 300) return std::nullopt;
    const std::wstring& v = *value;
    std::wstring host, port;
    if (v.front() == L'[') {
        const auto close = v.find(L']');
        if (close == std::wstring::npos || close + 1 >= v.size() || v[close + 1] != L':') return std::nullopt;
        host = v.substr(1, close - 1);
        port = v.substr(close + 2);
        if (host.empty()) return std::nullopt;
        for (wchar_t c : host)
            if (!ipv6_char_ok(c)) return std::nullopt;
    } else {
        const auto colon = v.rfind(L':');
        if (colon == std::wstring::npos || colon == 0) return std::nullopt;
        host = v.substr(0, colon);
        port = v.substr(colon + 1);
        for (wchar_t c : host)
            if (!host_char_ok(c)) return std::nullopt;
    }
    if (port.empty() || port.size() > 5) return std::nullopt;
    unsigned p = 0;
    for (wchar_t c : port) {
        if (c < L'0' || c > L'9') return std::nullopt;
        p = p * 10 + static_cast<unsigned>(c - L'0');
    }
    if (p == 0 || p > 65535) return std::nullopt;
    return ServerEndpoint{to_utf8(host), static_cast<std::uint16_t>(p)};
}

std::optional<std::string> parse_kcdmp_name(std::wstring_view command_line) {
    const auto value = value_after(command_line, L"-KcdMp_name");
    if (!value || value->empty()) return std::nullopt;
    return to_utf8(*value);
}

std::string file_version_from_resource(const void* data, std::size_t size) {
    constexpr std::size_t kFixedInfoSize = 52;  // sizeof(VS_FIXEDFILEINFO)
    constexpr std::uint32_t kSignature = 0xFEEF04BDu;
    if (!data || size < kFixedInfoSize) return std::string();
    const auto* bytes = static_cast<const unsigned char*>(data);
    const auto read32 = [bytes](std::size_t at) {
        return static_cast<std::uint32_t>(bytes[at]) | (static_cast<std::uint32_t>(bytes[at + 1]) << 8) |
               (static_cast<std::uint32_t>(bytes[at + 2]) << 16) | (static_cast<std::uint32_t>(bytes[at + 3]) << 24);
    };
    // VS_VERSIONINFO lays the fixed block out 4-byte aligned behind its header and the key string.
    for (std::size_t at = 0; at + kFixedInfoSize <= size; at += 4) {
        if (read32(at) != kSignature) continue;
        const std::uint32_t ms = read32(at + 8), ls = read32(at + 12);
        std::string v = std::to_string(ms >> 16) + "." + std::to_string(ms & 0xFFFF) + "." +
                        std::to_string(ls >> 16);
        if ((ls & 0xFFFF) != 0) v += "." + std::to_string(ls & 0xFFFF);
        return v;
    }
    return std::string();
}

std::optional<int> kcdmp_protocol_for_version(std::string_view version) {
    struct Release {
        const char* version;
        int protocol;
    };
    static const Release kReleases[] = {{"0.51.0", 126}, {"0.51.1", 126}, {"0.52.0", 128},
                                        {"0.52.1", 128}, {"0.53.0", 138}, {"0.54.0", 138}};
    for (const Release& r : kReleases)
        if (version == r.version) return r.protocol;
    return std::nullopt;
}

SessionInfo classify_session(bool kcdmp_module_loaded, std::wstring_view command_line, std::string client_version) {
    SessionInfo s;
    s.kcdmp_module_loaded = kcdmp_module_loaded;
    s.client_version = std::move(client_version);
    s.endpoint = parse_kcdmp_connect(command_line);
    s.player_name = parse_kcdmp_name(command_line);
    s.mode = (kcdmp_module_loaded || s.endpoint) ? GameMode::Multiplayer : GameMode::SinglePlayer;
    return s;
}

#ifdef _WIN32
namespace {
// The module's RT_VERSION resource, read from the image already mapped into the process: no file access and no
// import beyond kernel32 (version.dll's GetFileVersionInfo is not needed for the fixed file version).
std::string module_file_version(HMODULE module) {
    if (!module) return std::string();
    const HRSRC res = FindResourceW(module, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16) /* RT_VERSION */);
    if (!res) return std::string();
    const DWORD size = SizeofResource(module, res);
    const HGLOBAL loaded = LoadResource(module, res);
    if (!loaded || size == 0) return std::string();
    const void* data = LockResource(loaded);
    return file_version_from_resource(data, size);
}
}  // namespace

SessionInfo detect_session() {
    const HMODULE client = GetModuleHandleW(L"KcdMp_client.dll");
    const wchar_t* cmd = GetCommandLineW();
    return classify_session(client != nullptr, cmd ? std::wstring_view(cmd) : std::wstring_view(),
                            module_file_version(client));
}
#endif

}  // namespace kt
