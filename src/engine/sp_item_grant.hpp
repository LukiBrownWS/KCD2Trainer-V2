// Single Player "Add to inventory": the game's own p.inventory:CreateItem(class, health, amount),
// called through the script channel on the game's main thread (port of V1's items.spawn), confirmed
// by counting the class in the player's inventory before and after.
//
// submit()/view() are for the UI thread and only touch a mutex; on_main_tick() is called from the
// tick-hook callback and is the only place Lua runs. Every request runs its create script AT MOST ONCE:
// it is never repeated, only the counting is. Requests made while one is running are queued. Single
// Player only: the injected check runs right before every script, and a KCD:MP session is refused.
#pragma once
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "contracts/item_grant.hpp"
#include "engine/script_channel.hpp"

namespace kt {

constexpr double kSpGrantConfirmSeconds = 3.0;  // how long to wait for the item to show up
constexpr double kSpGrantExpireSeconds = 30.0;  // a click the game never got to run is dropped
constexpr int kSpGrantMaxAmount = 100000;       // per request

// Quality 1..max and condition 1..100 -> the 0..1 health CreateItem takes (V1's KT.QUALITY_BANDS).
double sp_item_health(int max_quality, std::optional<int> quality, std::optional<int> condition);
std::string build_sp_grant_chunk(const std::string& class_guid, double health, int amount);
std::string build_sp_count_chunk(const std::string& class_guid);

class SinglePlayerItemGrantService final : public IItemGrantService {
public:
    SinglePlayerItemGrantService(IScriptChannel& channel, std::function<bool()> is_single_player,
                                 std::function<double()> clock, std::function<void(const std::string&)> log = nullptr);

    // "" = ready; otherwise why grants are unavailable (engine not attached yet, hook failed, ...).
    void set_unavailable(std::string reason);

    GrantServiceView view() const override;
    std::string submit(ItemGrantRequest r) override;
    std::string submit_batch(std::vector<ItemGrantRequest> requests) override;
    void refresh_capabilities() override {}
    void cancel_remaining() override;

    void on_main_tick(double now);
    void set_result_sink(GrantResultFn fn) { on_result_ = std::move(fn); }  // before the first submit

private:
    enum class Phase { Idle, Waiting, Creating, Confirming };
    std::string run(const std::string& chunk);  // main thread: clears kt_out, runs, reads the reply
    void create(const ItemGrantRequest& r, double now);
    void finish(GrantState state, const std::string& code, const std::string& message, double now);
    void start_next_locked(double now);
    void remember_locked(const GrantResult& g);

    IScriptChannel& channel_;
    std::function<bool()> is_single_player_;
    std::function<double()> clock_;
    std::function<void(const std::string&)> log_;
    GrantResultFn on_result_;

    bool in_call_ = false;  // main thread only
    mutable std::mutex mutex_;
    std::string unavailable_ = "czekam na silnik gry";
    Phase phase_ = Phase::Idle;
    std::deque<ItemGrantRequest> queue_;
    ItemGrantRequest pending_;
    GrantResult current_;
    double started_ = 0.0, next_count_ = 0.0;
    std::optional<ItemGrantRequest> last_request_;
    GrantBatchReport batch_;
    std::vector<GrantResult> history_;
};

}  // namespace kt
