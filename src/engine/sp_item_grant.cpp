#include "engine/sp_item_grant.hpp"

#include <algorithm>
#include <charconv>

namespace kt {
namespace {

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

// Shared prologue: the player guard and a counter of one class in the player's inventory.
std::string prologue(const std::string& class_guid) {
    return "local function out(s) System.SetCVar('kt_out', s) end\n"
           "local p, im = player, ItemManager\n"
           "if type(p) ~= 'table' or p.id == nil or p.inventory == nil or im == nil then out('no_player') return end\n"
           "local id = '" + class_guid + "'\n"
           "local function count()\n"
           "  local n = 0\n"
           "  for _, h in pairs(p.inventory:GetInventoryTable() or {}) do\n"
           "    local ok, it = pcall(im.GetItem, h)\n"
           "    if ok and type(it) == 'table' and string.lower(tostring(it.class)) == '" + lower(class_guid) + "' then\n"
           "      n = n + (tonumber(it.amount) or 1)\n"
           "    end\n"
           "  end\n"
           "  return n\n"
           "end\n";
}

bool parse_count(const std::string& s, long long& out) {
    double v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc() || r.ptr != s.data() + s.size() || !(v >= 0 && v < 1e12)) return false;
    out = static_cast<long long>(v);
    return true;
}

}  // namespace

double sp_item_health(int max_quality, std::optional<int> quality, std::optional<int> condition) {
    static const double kBands[4][5] = {
        {0, 1, 1, 1, 1}, {0, 1.0 / 3, 1, 1, 1}, {0, 1.0 / 6, 3.0 / 6, 1, 1}, {0, 0.1, 0.3, 0.6, 1}};
    const int maxq = std::clamp(max_quality, 1, 4);
    const int q = std::clamp(quality.value_or(maxq), 1, maxq);
    const double c = std::clamp(condition.value_or(100), 1, 100) / 100.0;
    const double lo = kBands[maxq - 1][q - 1], hi = kBands[maxq - 1][q];
    return lo + (hi - lo) * c;
}

std::string build_sp_grant_chunk(const std::string& class_guid, double health, int amount) {
    char num[32];
    const auto r = std::to_chars(num, num + sizeof(num), health, std::chars_format::fixed, 6);
    return prologue(class_guid) +
           "local ok, before = pcall(count)\n"
           "if not ok then out('count_failed') return end\n"
           "out('started,' .. before)\n"
           "local made, result = pcall(function() return p.inventory:CreateItem(id, " +
           std::string(num, r.ptr) + ", " + std::to_string(amount) +
           ") end)\n"
           "local flag = 'ok'\n"
           "if not made then flag = 'error' elseif result == false then flag = 'false' end\n"
           "out('created,' .. before .. ',' .. flag)\n";
}

std::string build_sp_count_chunk(const std::string& class_guid) {
    return prologue(class_guid) +
           "local ok, n = pcall(count)\n"
           "if ok then out('count,' .. n) else out('count_failed') end\n";
}

SinglePlayerItemGrantService::SinglePlayerItemGrantService(IScriptChannel& channel,
                                                           std::function<bool()> is_single_player,
                                                           std::function<double()> clock,
                                                           std::function<void(const std::string&)> log)
    : channel_(channel), is_single_player_(std::move(is_single_player)), clock_(std::move(clock)), log_(std::move(log)) {}

void SinglePlayerItemGrantService::set_unavailable(std::string reason) {
    std::lock_guard<std::mutex> lock(mutex_);
    unavailable_ = std::move(reason);
}

GrantServiceView SinglePlayerItemGrantService::view() const {
    std::lock_guard<std::mutex> lock(mutex_);
    GrantServiceView v;
    v.local = true;
    v.available = unavailable_.empty();
    v.unavailable_reason = unavailable_;
    v.busy = phase_ != Phase::Idle;
    v.current = current_;
    v.history = history_;
    v.batch = batch_;
    v.last_request = last_request_;
    return v;
}

std::string SinglePlayerItemGrantService::validate(const ItemGrantRequest& r) const {
    if (std::string why = validate_grant_request(r, GrantCapabilities{}); !why.empty()) return why;
    if (r.quest) return "quest items are not added: a second copy can break the quest that tracks it";
    if (r.quality && *r.quality > r.max_quality)
        return "this item's highest quality is " + std::to_string(r.max_quality);
    return {};
}

std::string SinglePlayerItemGrantService::submit(ItemGrantRequest r) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!unavailable_.empty()) return unavailable_;
        if (phase_ != Phase::Idle) return "the previous item is still being added - wait for its result";
    }
    if (std::string why = validate(r); !why.empty()) return why;
    return submit_batch({std::move(r)});
}

std::string SinglePlayerItemGrantService::submit_batch(std::vector<ItemGrantRequest> requests) {
    if (requests.empty()) return "nothing selected - tick the items to add first";
    if (static_cast<int>(requests.size()) > kGrantMaxBatch)
        return "at most " + std::to_string(kGrantMaxBatch) + " items per batch";
    std::lock_guard<std::mutex> lock(mutex_);
    if (!unavailable_.empty()) return unavailable_;
    if (phase_ != Phase::Idle) return "the previous item is still being added - wait for its result";
    batch_ = GrantBatchReport{};
    batch_.total = static_cast<int>(requests.size());
    for (auto& r : requests) {
        if (const std::string why = validate(r); !why.empty()) {
            GrantResult g;
            g.local = true;
            g.state = GrantState::Refused;
            g.code = "invalid_request";
            g.message = why;
            g.item_id = r.item_id;
            g.item_name = r.item_name;
            g.amount = r.amount;
            ++batch_.refused;
            ++batch_.done;
            remember_locked(g);
            current_ = g;
            if (log_) log_("grant(sp): refused [invalid_request] " + g.item_id + " - " + why);
            continue;
        }
        queue_.push_back(std::move(r));
    }
    if (!queue_.empty()) start_next_locked(clock_());
    return {};
}

void SinglePlayerItemGrantService::start_next_locked(double now) {
    pending_ = queue_.front();
    queue_.pop_front();
    last_request_ = pending_;
    current_ = GrantResult{};
    current_.local = true;
    current_.state = GrantState::Sending;
    current_.item_id = pending_.item_id;
    current_.item_name = pending_.item_name;
    current_.amount = pending_.amount;
    current_.quality = pending_.quality;
    current_.health = pending_.health;
    current_.local_unit_weight = pending_.unit_weight;
    current_.matches_definition = true;  // the class is the one we pass and the one we count
    started_ = now;
    phase_ = Phase::Waiting;
}

void SinglePlayerItemGrantService::cancel_remaining() {
    if (log_) log_("grant(sp): cancel requested");
    std::lock_guard<std::mutex> lock(mutex_);
    batch_.not_sent += static_cast<int>(queue_.size());
    queue_.clear();
    if (phase_ == Phase::Waiting) {  // not run yet: nothing was created
        current_.state = GrantState::NotDelivered;
        current_.code = "cancelled";
        current_.message = "cancelled before the game ran it";
        ++batch_.not_sent;
        remember_locked(current_);
        phase_ = Phase::Idle;
    }
}

void SinglePlayerItemGrantService::remember_locked(const GrantResult& g) {
    history_.insert(history_.begin(), g);
    if (history_.size() > static_cast<std::size_t>(kGrantMaxBatch)) history_.resize(kGrantMaxBatch);
}

void SinglePlayerItemGrantService::finish(GrantState state, const std::string& code, const std::string& message,
                                          double now) {
    std::string line;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        current_.state = state;
        current_.code = code;
        current_.message = message;
        current_.confirmed = state == GrantState::Granted;
        ++batch_.done;
        switch (state) {
            case GrantState::Granted: ++batch_.granted; break;
            case GrantState::GrantedUnconfirmed: ++batch_.unconfirmed; break;
            case GrantState::Refused: ++batch_.refused; break;
            case GrantState::NotDelivered: ++batch_.not_delivered; break;
            default: ++batch_.unknown; break;
        }
        remember_locked(current_);
        line = "grant(sp): " + std::string(to_string(state)) + " [" + code + "] " + std::to_string(current_.amount) +
               "x " + current_.item_id + " before=" + std::to_string(current_.before) +
               " after=" + std::to_string(current_.after) + (message.empty() ? "" : " - " + message);
        phase_ = Phase::Idle;
        if (state == GrantState::NotDelivered || state == GrantState::Unknown) {
            batch_.not_sent += static_cast<int>(queue_.size());
            queue_.clear();
        }
        if (!queue_.empty()) start_next_locked(now);
    }
    if (log_) log_(line);
}

std::string SinglePlayerItemGrantService::run(const std::string& chunk) {
    channel_.write_out("");
    channel_.exec_lua(chunk, "@KCD2Trainer-V2/item_grant");
    return channel_.read_out();
}

void SinglePlayerItemGrantService::create(const ItemGrantRequest& r, double now) {
    if (!is_single_player_())
        return finish(GrantState::Refused, "not_single_player", "this is a KCD:MP session - only its server adds items", now);
    // Prove the reply channel works BEFORE anything is created, so a silent create cannot happen.
    if (!channel_.ensure_out_cvar() || run("System.SetCVar('kt_out', 'ready')") != "ready")
        return finish(GrantState::Refused, "no_channel", "the game's script channel is not ready - nothing was added", now);

    if (log_) log_("grant(sp): creating " + std::to_string(r.amount) + "x " + r.item_id);
    const std::string reply =
        run(build_sp_grant_chunk(r.item_id, sp_item_health(r.max_quality, r.quality, r.health), r.amount));
    if (reply == "no_player")
        return finish(GrantState::Refused, "no_player", "no player character is loaded - load a save first", now);
    if (reply == "count_failed")
        return finish(GrantState::Refused, "count_failed", "the inventory could not be read - nothing was added", now);
    if (reply.empty())
        return finish(GrantState::Refused, "script_error", "the game did not run the script - nothing was added", now);

    const std::size_t a = reply.find(','), b = a == std::string::npos ? a : reply.find(',', a + 1);
    long long before = -1;
    if (reply.compare(0, 8, "created,") != 0 || b == std::string::npos ||
        !parse_count(reply.substr(a + 1, b - a - 1), before))
        return finish(GrantState::Unknown, "interrupted", "the script stopped while adding the item", now);
    std::lock_guard<std::mutex> lock(mutex_);
    current_.before = before;
    current_.code = reply.substr(b + 1);  // ok / false / error - the count decides what really happened
    started_ = now;
    next_count_ = now;
    phase_ = Phase::Confirming;
}

void SinglePlayerItemGrantService::on_main_tick(double now) {
    if (in_call_) return;  // the engine re-entered the tick from inside our own script call
    struct Guard {
        bool& flag;
        explicit Guard(bool& f) : flag(f) { flag = true; }
        ~Guard() { flag = false; }
    } guard(in_call_);
    bool interrupted;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        interrupted = phase_ == Phase::Creating;
    }
    // An exception left an earlier create half-way: it may have happened, so it is never repeated.
    if (interrupted) return finish(GrantState::Unknown, "interrupted", "adding the item was interrupted", now);
    ItemGrantRequest r;
    Phase phase;
    double started;
    long long before;
    std::string flag;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (phase_ == Phase::Idle || (phase_ == Phase::Confirming && now < next_count_)) return;
        r = pending_;
        started = started_;
        if (phase_ == Phase::Waiting && now - started <= kSpGrantExpireSeconds) phase_ = Phase::Creating;
        phase = phase_;
        before = current_.before;
        flag = current_.code;
        next_count_ = now + 0.2;
    }
    if (phase == Phase::Waiting)
        return finish(GrantState::NotDelivered, "expired", "the game was paused or loading for too long", now);
    if (phase == Phase::Creating) {
        create(r, now);
        std::lock_guard<std::mutex> lock(mutex_);
        if (phase_ != Phase::Confirming) return;
        before = current_.before;
        flag = current_.code;
        started = started_;
    }
    // Confirming: only counts, never creates again.
    if (!is_single_player_())
        return finish(GrantState::Unknown, "not_single_player", "the session changed to KCD:MP before the check", now);
    const std::string reply = run(build_sp_count_chunk(r.item_id));
    long long after = -1;
    const bool counted = reply.compare(0, 6, "count,") == 0 && parse_count(reply.substr(6), after);
    if (counted) {
        std::lock_guard<std::mutex> lock(mutex_);
        current_.after = after;
    }
    if (counted && after - before == r.amount) return finish(GrantState::Granted, "granted", "", now);
    if (now - started < kSpGrantConfirmSeconds) return;
    if (!counted) return finish(GrantState::Unknown, "count_failed", "the inventory could not be read afterwards", now);
    if (after == before && flag != "ok")
        return finish(GrantState::Refused, "create_failed",
                      "the game did not create this item (unknown class in this game?) - the inventory count did not change", now);
    finish(GrantState::GrantedUnconfirmed, "granted_unconfirmed",
           "the inventory changed by " + std::to_string(after - before) + ", not " + std::to_string(r.amount), now);
}

}  // namespace kt
