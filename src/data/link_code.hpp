// This trainer run's random identifier, sent in the X-KT-Link header. The kt_vitals companion
// (2.3.0+) binds it, on first contact, to the one connected player whose GetPlayerIP is the
// request's address (contracts/companion_link.hpp) - no chat command. A server operator's older
// companion still accepts `/kt_link <code>`, but the trainer never asks for it. 10 Crockford base32 characters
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
