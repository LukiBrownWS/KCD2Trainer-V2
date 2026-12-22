#include "data/link_code.hpp"

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#endif

namespace kt {
namespace {
constexpr char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";  // Crockford: no I, L, O, U
}

std::string make_link_code(const unsigned char* bytes, std::size_t count) {
    if (!bytes || count < kLinkCodeLength) return {};
    std::string code;
    for (std::size_t i = 0; i < kLinkCodeLength; ++i) code += kAlphabet[bytes[i] % 32];
    return code;
}

bool is_valid_link_code(std::string_view code) {
    if (code.size() != kLinkCodeLength) return false;
    for (char c : code) {
        bool found = false;
        for (std::size_t i = 0; i < 32; ++i) found = found || kAlphabet[i] == c;
        if (!found) return false;
    }
    return true;
}

#ifdef _WIN32
std::string random_link_code() {
    unsigned char bytes[kLinkCodeLength] = {};
    if (BCryptGenRandom(nullptr, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return {};
    return make_link_code(bytes, sizeof(bytes));
}

std::string random_request_id() {
    unsigned char bytes[16] = {};
    if (BCryptGenRandom(nullptr, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return {};
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    for (unsigned char b : bytes) {
        out += kHex[b >> 4];
        out += kHex[b & 15];
    }
    return out;
}
#endif

}  // namespace kt
