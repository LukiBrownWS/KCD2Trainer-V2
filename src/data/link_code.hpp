// The one-time code that ties this trainer instance to the player's own server-side pid: the
// player types `/kt_link <code>` in chat (a plain, non-secret command the kt_vitals companion
// registers - the SDK forbids a secret command's handler to store its argument), and
// the trainer then presents the same code in the X-KT-Link header. 10 Crockford base32 characters
// (50 bits) from 10 random bytes - each byte mod 32, unbiased because 256 is a multiple of 32.
#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace kt {

constexpr std::size_t kLinkCodeLength = 10;

// Empty when fewer than kLinkCodeLength bytes are given.
std::string make_link_code(const unsigned char* bytes, std::size_t count);
bool is_valid_link_code(std::string_view code);

#ifdef _WIN32
// 10 bytes from BCryptGenRandom (system-preferred RNG). Empty if the RNG call fails.
std::string random_link_code();
// 16 bytes from BCryptGenRandom as 32 lower-case hex characters (item grant request ids). Empty on failure.
std::string random_request_id();
#endif

}  // namespace kt
