// Single Player side of the Player and World tabs (IGameActions): each action is one script run through
// the script channel on the game's main thread, using the game's own Lua API, and reads the changed
// value back wherever the game offers it. A script is never run twice for one click.
//
// view()/submit()/set_toggle() are for the UI thread and only touch a mutex; on_main_tick() (tick-hook
// callback) is the only place Lua runs. Toggles are PlayerFeatures' (engine/player_features).
#pragma once
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "contracts/game_actions.hpp"
#include "engine/player_features.hpp"
#include "engine/script_channel.hpp"

namespace kt {

constexpr double kSpActionExpireSeconds = 10.0;  // a click the game never got to run is dropped
constexpr double kSpStateIntervalSeconds = 0.5;  // live values, only while the menu asks for them
constexpr double kSpStateIdleSeconds = 2.0;

struct RepairableItem {
    std::string id;  // class GUID
    int max_quality = 1;
};
std::string build_sp_repair_table_chunk(const RepairableItem* first, std::size_t count, bool start);

std::string build_sp_action_chunk(const GameAction& a);
std::string build_sp_state_chunk();
bool parse_sp_state(const std::string& reply, GameStateSnapshot& out);

class ScriptGameActions final : public IGameActions {
public:
    using ResultFn = std::function<void(const GameAction&, const ActionNote&)>;
    ScriptGameActions(IScriptChannel& channel, PlayerFeatures& toggles, std::function<bool()> scripts_allowed,
                            std::function<double()> clock, std::function<void(const std::string&)> log = nullptr,
                            ResultFn on_result = nullptr);

    void set_unavailable(std::string reason);  // this feature's own failure ("" = no own failure)
    // INDEP-1: whether the game's script channel is ready (engine attached, a tick running). Read at use;
    // the trainer start does not wait for it. Set once before the feature is used.
    void set_runtime_ready(std::function<bool()> ready);
    // INDEP-2: the engine attach gave up for good this session (permanent, not "not ready yet").
    void set_runtime_failed(std::function<bool()> failed);
    GameActionsView view() override;
    GameActionsView peek() const override;
    std::string submit(const GameAction& a) override;
    void set_toggle(PlayerToggle t, bool on) override;
    void set_toggle_value(PlayerToggle t, double value) override;
    // What RepairAll may touch; empty = the catalogue is not loaded yet. Called on the main thread.
    void set_repairable_items(std::function<std::vector<RepairableItem>()> source);
    void on_main_tick(double now);

private:
    struct Pending {
        GameAction action;
        double at;
    };
    std::string run(const std::string& chunk);
    void finish(const GameAction& a, ActionOutcome outcome, std::string text);

    IScriptChannel& channel_;
    PlayerFeatures& toggles_;
    std::function<bool()> scripts_allowed_;
    std::function<bool()> runtime_ready_;
    std::function<bool()> runtime_failed_;
    std::function<double()> clock_;
    std::function<void(const std::string&)> log_;
    ResultFn on_result_;
    std::function<std::vector<RepairableItem>()> repairable_;  // set before the first tick

    bool in_call_ = false;  // main thread only
    double next_state_ = 0;
    mutable std::mutex mutex_;
    GameActionsView state_;
    std::deque<Pending> queue_;
    double last_view_ = -1e9;
};

}  // namespace kt
