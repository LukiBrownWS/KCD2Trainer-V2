// `key = value` text config (one per line, '#' or ';' comments) - used for the optional
// %LOCALAPPDATA%\KCD2Trainer-V2\mp.ini. Pure; keys are lower-cased, later keys win.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace kt {

std::map<std::string, std::string> parse_kv_config(std::string_view text);

// 1..65535 as a TCP port; anything else (empty, junk, out of range, 0) -> 0 meaning "not set".
std::uint16_t parse_port(std::string_view text);

}  // namespace kt
