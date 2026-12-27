// Player toggles (god mode, stamina, needs, fast travel): the game's own soul:SetState / AddBuff through
// the script channel, ported from V1's lua/runtime/10_player.lua. The UI thread only flips flags
// under a mutex; on_main_tick() (tick-hook callback) is the only place Lua runs. Single Player only.
#pragma once
#include <array>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "contracts/availability.hpp"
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

// SP-2 ranged.infinite_ammo: the set of ammo item-class GUIDs the inventory is kept topped up with,
// pushed into the game's Lua state once as KT2AMMO (a set keyed by the lowercased GUID). The classes
// come from the Stage 3 item catalogue (ItemCategory::Ammo), never from a guess.
std::string build_ammo_table_chunk(const std::vector<std::string>& ammo_classes);

struct PlayerFeaturesView {
    bool available = false;
    std::string reason;  // why not available
    bool waiting = false;  // something is on, but no character is loaded
    std::array<bool, kPlayerToggles> on{};
    std::array<double, kPlayerToggles> value{};
    std::array<std::string, kPlayerToggles> toggle_note;  // e.g. why it was turned off
    // STATE-1: the measured state of each toggle. Active only after a pass read back the real effect; set_toggle
    // leaves Pending, never Active. Default Inactive.
    std::array<FeatureState, kPlayerToggles> state{};
};

// STATE-1: whether a successful pass of this toggle actually confirms its effect in the game (its Lua asserts
// the result it just wrote). True -> a clean pass is Active; false -> a clean pass is only Sent (the game
// offers nothing to confirm it with), never Active. A pass that errors is Error either way.
bool toggle_has_probe(PlayerToggle t);

class PlayerFeatures {
public:
    PlayerFeatures(IScriptChannel& channel, std::function<bool()> scripts_allowed,
                   std::function<void(const std::string&)> log = nullptr);

    void set_unavailable(std::string reason);  // this feature's own failure ("" = no own failure)
    // INDEP-1: whether the game's script channel is ready (engine attached, a tick running). Read at use
    // to work out availability; a trainer start does not wait for it. Set once before the feature is used.
    void set_runtime_ready(std::function<bool()> ready);
    // INDEP-2: the engine attach / tick-hook install gave up for good this session. Read at use so the menu
    // reports a permanent "engine not found" instead of the temporary "not ready yet". Optional (empty = no).
    void set_runtime_failed(std::function<bool()> failed);
    // SP-2: where ranged.infinite_ammo gets the ammo item-class GUIDs (the item catalogue). Read on the
    // main thread the first time the toggle runs; empty = catalogue not ready yet, retried next pass.
    void set_ammo_classes(std::function<std::vector<std::string>()> source);
    // C: whether the item catalogue failed to load (optional). Lets ranged.infinite_ammo report Error when the
    // catalogue failed, vs Pending ("czekam na katalog przedmiotów") while it is still loading. Empty = never.
    void set_ammo_failed(std::function<bool()> failed);
    PlayerFeaturesView view() const;
    void set_toggle(PlayerToggle t, bool on);
    void set_value(PlayerToggle t, double value);
    void all_off();
    bool at_rest() const;  // everything is off and put back (or cannot be)
    void on_main_tick(double now);

private:
    void switch_off(int i);  // under mutex_
    void flush_log();  // main thread: the UI thread only queues lines, it never writes a file
    // The shared gate (script channel + the client's script guard), worked out from the callbacks. Combined
    // with this feature's own failure state (state_.available/reason) by the public methods.
    FeatureAvailability gate() const;
    bool usable() const;  // gate is open and this feature has no own failure

    IScriptChannel& channel_;
    std::function<bool()> scripts_allowed_;
    std::function<bool()> runtime_ready_;
    std::function<bool()> runtime_failed_;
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
    std::function<std::vector<std::string>()> ammo_source_;  // SP-2: ammo item classes (main thread)
    std::function<bool()> ammo_failed_;  // C: the item catalogue failed to load (optional)
    bool ammo_loaded_ = false;      // main thread only: KT2AMMO pushed into the game's Lua state
    std::vector<std::string> lines_;  // waiting for flush_log()
    bool in_call_ = false;     // main thread only
};

}  // namespace kt
