#include "contracts/companion_config.hpp"

#include "core/kv_config.hpp"

namespace kt {

bool valid_companion_host(std::string_view host) {
    if (host.empty() || host.size() > 253) return false;
    for (char ch : host)
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' ||
              ch == '-' || ch == ':'))
            return false;
    return true;
}

MpConfig parse_mp_config(std::string_view text) {
    MpConfig c;
    const auto kv = parse_kv_config(text);
    if (auto it = kv.find("companion_port"); it != kv.end()) c.companion_port = parse_port(it->second);
    if (auto it = kv.find("companion_host"); it != kv.end() && valid_companion_host(it->second))
        c.companion_host = it->second;
    return c;
}

}  // namespace kt
