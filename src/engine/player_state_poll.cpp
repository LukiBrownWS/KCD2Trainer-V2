#include "engine/player_state_poll.hpp"

namespace kt {

void PlayerStatePoller::poll_if_due(double now_seconds) {
    if (polled_once_ && now_seconds - last_poll_seconds_ < interval_) return;
    polled_once_ = true;
    last_poll_seconds_ = now_seconds;

    PlayerState result;
    if (is_single_player_ && !is_single_player_()) {
        result.error = "sesja KCD:MP – stan postaci podaje serwer";
    } else if (!channel_.ensure_out_cvar()) {
        result.error = "reply channel not ready yet";
    } else {
        channel_.write_out("");
        if (!channel_.exec_lua(build_player_state_query(), "@KCD2Trainer-V2/player_state")) {
            result.error = "the script system refused the player-state query";
        } else {
            result = parse_player_state_reply(channel_.read_out());
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    latest_ = result;
}

PlayerState PlayerStatePoller::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return latest_;
}

}  // namespace kt
