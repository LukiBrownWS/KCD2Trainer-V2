// KCD:MP can load its client module after the trainer was injected. This notices that switch, once; it
// never switches back (the multiplayer services, once started, stay).
#pragma once
#include <functional>
#include <optional>
#include <utility>

#include "data/mp_session.hpp"

namespace kt {

class SessionWatch {
public:
    SessionWatch(const SessionInfo& at_start, std::function<SessionInfo()> detect)
        : detect_(std::move(detect)), multiplayer_(at_start.mode == GameMode::Multiplayer) {}

    std::optional<SessionInfo> poll() {
        if (multiplayer_) return std::nullopt;
        SessionInfo now = detect_();
        if (now.mode != GameMode::Multiplayer) return std::nullopt;
        multiplayer_ = true;
        return now;
    }

private:
    std::function<SessionInfo()> detect_;
    bool multiplayer_;
};

}  // namespace kt
