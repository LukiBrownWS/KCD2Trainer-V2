// The trainer and the standalone Item Giver remember this machine's X-KT-Link code per server, under
// %LOCALAPPDATA%\KCD2Trainer-V2\links, so a restart within the companion's link TTL reuses the code the
// companion has already bound to the player - no linked_elsewhere, the same grant flow (ITEM-1; A-01
// already handled an expired link, contracts/companion_link.hpp, kt_vitals). The code is a capability
// for the player's own character: it lives in the user's own profile and is NEVER written to a log.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace kt {

// Server identity for the per-server file: lower-case "host:port". Empty when the host is empty.
std::string link_store_key(std::string_view host, std::uint16_t port);

// File name holding a server's code (…/links/<name>.code). A stable hash of the key as hex, so any host
// text (IPv6, names, awkward characters) maps to a name the file system accepts and that cannot escape
// the directory.
std::string link_store_filename(std::string_view server_key);

// The file's contents binding `code` to `server_key` (a header line, the key, the code).
std::string format_link_record(std::string_view server_key, std::string_view code);

// The valid code stored for `server_key`, or "" when `contents` are empty, corrupt, written for another
// server, or not a valid link code. The caller then makes a fresh code (corrupt file = new code).
std::string parse_link_record(std::string_view contents, std::string_view server_key);

#ifdef _WIN32
// Remembered code for the server at host:port, reused across trainer/Item Giver restarts. Reads
// …/KCD2Trainer-V2/links/<server>.code; a missing or corrupt file makes and saves a fresh random code.
// Returns "" only when the system RNG failed (then nothing is stored). Never logs the code. When the
// host is empty (no server known) it returns a fresh, unstored code so the session still works.
std::string remembered_link_code(std::string_view host, std::uint16_t port);

// Stores `code` as the remembered code for host:port, so a later restart without an explicit code reuses
// it. No-op on an empty host or an invalid code.
void remember_link_code(std::string_view host, std::uint16_t port, std::string_view code);
#endif

}  // namespace kt
