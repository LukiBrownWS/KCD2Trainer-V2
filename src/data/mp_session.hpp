// Which kind of session the trainer was injected into. Multiplayer means the KCD:MP client
// (KcdMp_client.dll) is in this process, or the game was started with KCD:MP's
// `-KcdMp_connect host:port` argument (both observed in KCD:MP 0.53.0's own client.log and the
// game's command line, 2026-12-22). Pure parsing here; the Windows probe is detect_session().
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace kt {

enum class GameMode { SinglePlayer, Multiplayer };
const char* to_string(GameMode mode);

struct ServerEndpoint {
    std::string host;  // hostname, IPv4, or IPv6 without brackets
    std::uint16_t port = 0;
};

struct SessionInfo {
    GameMode mode = GameMode::SinglePlayer;
    bool kcdmp_module_loaded = false;
    std::optional<ServerEndpoint> endpoint;
    // The KCD:MP display name from -KcdMp_name. Personal data: used only in memory to look for
    // ourselves in the server's public player list - never logged.
    std::optional<std::string> player_name;
    // The file version of the loaded KcdMp_client.dll ("0.54.0"), empty when the module is not loaded or
    // carries no readable version resource. Diagnostic only: nothing in the trainer branches on it.
    std::string client_version;
};

std::optional<ServerEndpoint> parse_kcdmp_connect(std::wstring_view command_line);
std::optional<std::string> parse_kcdmp_name(std::wstring_view command_line);
SessionInfo classify_session(bool kcdmp_module_loaded, std::wstring_view command_line,
                             std::string client_version = std::string());

// The version in a VS_VERSIONINFO resource payload (its VS_FIXEDFILEINFO): "major.minor.patch", plus ".build"
// when that is non-zero. Empty when the buffer holds no complete, 4-byte-aligned fixed-info block.
std::string file_version_from_resource(const void* data, std::size_t size);

// The network protocol number a KCD:MP release speaks, from the release notes (kcd-mp.com/changelog, read
// 2026-12-24, DECISIONS.md D15): 0.51.x = 126, 0.52.x = 128, 0.53.0 and 0.54.0 = 138. A build this table does
// not list has no number - it is never guessed from a neighbouring release.
std::optional<int> kcdmp_protocol_for_version(std::string_view version);

#ifdef _WIN32
// GetModuleHandleW(L"KcdMp_client.dll") + GetCommandLineW() + the module's version resource. Read-only.
SessionInfo detect_session();
#endif

}  // namespace kt
