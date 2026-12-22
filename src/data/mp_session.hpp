// Which kind of session the trainer was injected into. Multiplayer means the KCD:MP client
// (KcdMp_client.dll) is in this process, or the game was started with KCD:MP's
// `-KcdMp_connect host:port` argument (both observed in KCD:MP 0.53.0's own client.log and the
// game's command line, 2026-12-22). Pure parsing here; the Windows probe is detect_session().
#pragma once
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
};

std::optional<ServerEndpoint> parse_kcdmp_connect(std::wstring_view command_line);
std::optional<std::string> parse_kcdmp_name(std::wstring_view command_line);
SessionInfo classify_session(bool kcdmp_module_loaded, std::wstring_view command_line);

#ifdef _WIN32
// GetModuleHandleW(L"KcdMp_client.dll") + GetCommandLineW(). Read-only.
SessionInfo detect_session();
#endif

}  // namespace kt
