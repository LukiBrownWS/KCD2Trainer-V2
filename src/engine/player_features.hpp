// Player toggles (god mode, stamina, needs, fast travel): the game's own soul:SetState / AddBuff through
// the script channel, ported from V1's lua/runtime/10_player.lua. The UI thread only flips flags
// under a mutex; on_main_tick() (tick-hook callback) is the only place Lua runs. Single Player only.
#pragma once
#include <array>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "contracts/game_actions.hpp"
#include "engine/script_channel.hpp"

namespace kt {

constexpr int kPlayerFeatureMaxErrors = 20;         // consecutive failures before a toggle turns off
constexpr double kGodBuffRefreshSeconds = 3.0;       // re-added this often: a loaded save drops it

// One pass of Lua work. `code` pieces run in their own pcall, so one failure cannot stop the others.
struct PlayerPass {
    std::array<bool, kPlayerToggles> toggles{};
    std::array<bool, kPlayerToggles> restore{};  // switched off: put back what the toggle had changed
    std::array<double, kPlayerToggles> value{};
    double now = 0;
    bool add_god_buff = false, remove_god_buff = false;
    bool any() const;
};
std::string build_player_pass_chunk(const PlayerPass& pass);

struct PlayerFeaturesView {
    bool available = false;
    std::string reason;  // why not available
    bool waiting = false;  // something is on, but no character is loaded
    std::array<bool, kPlayerToggles> on{};
    std::array<double, kPlayerToggles> value{};
    std::array<std::string, kPlayerToggles> toggle_note;  // e.g. why it was turned off
};

class PlayerFeatures {
public:
    PlayerFeatures(IScriptChannel& channel, std::function<bool()> is_single_player,
                   std::function<void(const std::string&)> log = nullptr);

    void set_unavailable(std::string reason);  // "" = ready
    PlayerFeaturesView view() const;
    void set_toggle(PlayerToggle t, bool on);
    void set_value(PlayerToggle t, double value);
    void all_off();
    bool at_rest() const;  // everything is off and put back (or cannot be)
    void on_main_tick(double now);

private:
    void switch_off(int i);  // under mutex_
    void flush_log();  // main thread: the UI thread only queues lines, it never writes a file

    IScriptChannel& channel_;
    std::function<bool()> is_single_player_;
    std::function<void(const std::string&)> log_;

    mutable std::mutex mutex_;
    PlayerFeaturesView state_;
    std::array<double, kPlayerToggles> next_{};
    std::array<int, kPlayerToggles> errors_{};
    std::array<bool, kPlayerToggles> restore_{};       // still to be put back in the game
    std::array<double, kPlayerToggles> restore_next_{};
    std::array<int, kPlayerToggles> restore_errors_{};
    double buff_next_ = 0;          // next add or removal attempt of the immortality buff
    int buff_errors_ = 0;
    bool buff_remove_ = false;
    std::vector<std::string> lines_;  // waiting for flush_log()
    bool in_call_ = false;     // main thread only
};

}  // namespace kt
