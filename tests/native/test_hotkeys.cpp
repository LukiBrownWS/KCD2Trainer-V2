#include "test.hpp"

#include <set>

#include "render/hotkeys.hpp"
#include "render/input_toggle.hpp"

using namespace kt;
using namespace kt::render;
namespace {
struct FakeActions final : IGameActions {
    GameActionsView v;
    std::vector<ActionKind> sent;
    FakeActions() { v.available = true; }
    GameActionsView view() override { return v; }
    GameActionsView peek() const override { return v; }
    std::string submit(const GameAction& a) override { return sent.push_back(a.kind), ""; }
    void set_toggle(PlayerToggle t, bool on) override { v.on[static_cast<std::size_t>(t)] = on; }
    void set_toggle_value(PlayerToggle t, double x) override { v.value[static_cast<std::size_t>(t)] = x; }
};
struct Keys {
    KeyPoller p;
    std::set<int> down;
    void frame(bool active = true) {
        p.update(active, [this](int vk) { return down.count(vk) != 0; });
    }
    void press(int vk) {
        down.insert(vk);
        frame();
    }
};
constexpr int kGod = static_cast<int>(PlayerToggle::GodMode);
}  // namespace

TEST(hotkeys_count_a_press_once_and_ignore_keys_held_from_before) {
    Keys k;
    k.press('J');
    CHECK(!k.p.pressed('J') && k.p.held('J'));  // the first look only primes
    k.down.clear();
    k.frame();
    k.press('J');
    CHECK(k.p.pressed('J') && k.p.first_pressed() == 'J');
    k.frame();
    CHECK(!k.p.pressed('J'));
    k.frame(false);  // another window is in front
    k.frame();
    CHECK(!k.p.pressed('J'));
}

TEST(hotkeys_flip_bound_switches_only_with_the_menu_closed) {
    Keys k;
    LiveOptions o;
    FakeActions a;
    k.frame();
    k.press('J');
    CHECK(handle_hotkeys(k.p, true, o, &a).messages.empty() && !o.on("cross.enabled"));
    CHECK_EQ(handle_hotkeys(k.p, false, o, &a).messages.size(), 1u);
    CHECK(o.on("cross.enabled"));
    o.set_key("player.god_mode", 0x70);
    k.press(0x70);
    handle_hotkeys(k.p, false, o, &a);
    CHECK(a.v.on[kGod] && o.on("player.god_mode"));  // both the game and the profile
    o.set_key("heal", 0x71);
    k.press(0x71);
    handle_hotkeys(k.p, false, o, &a);
    CHECK(a.sent == std::vector<ActionKind>{ActionKind::Heal});
    a.v.available = false;
    a.v.reason = "powód";
    // the notice says only "niedostępne" (UI-1); the reason is on the Status page and in the log. STATE-1:
    // it is a refusal, so it must not read as a green success.
    const HotkeyNotice unavailable = flip("player.god_mode", o, &a);
    CHECK(unavailable.text.find("niedostępne") != std::string::npos && unavailable.text.find("powód") == std::string::npos && a.v.on[kGod]);
    CHECK(unavailable.result == HistoryResult::Failed);
    CHECK(flip("heal", o, &a).text.find("powód") == std::string::npos);
}

// STATE-1: switching a game toggle ON over a hotkey must not claim "włączone" (which reads as confirmed) -
// it only asks, so the notice is "włączam…" and reads as Unsure, never a green success.
TEST(hotkeys_game_toggle_on_is_pending_not_a_green_success) {
    LiveOptions o;
    FakeActions a;
    const HotkeyNotice on = flip("player.god_mode", o, &a);
    CHECK(on.result == HistoryResult::Unsure);
    CHECK(on.text.find("włączone") == std::string::npos && on.text.find("włączam") != std::string::npos);
    const HotkeyNotice off = flip("player.god_mode", o, &a);  // now turning it off is a definite local action
    CHECK(off.result == HistoryResult::Ok && off.text.find("wyłączone") != std::string::npos);
    // a local UI option (not a game effect) still reads as done at once
    const HotkeyNotice opt = flip("cross.enabled", o, &a);
    CHECK(opt.result == HistoryResult::Ok);
}

TEST(hotkeys_quick_bar_uses_digits_only_while_its_key_is_held) {
    Keys k;
    LiveOptions o;
    FakeActions a;
    o.set("ui.quickbar", 1);
    o.set_favourite("player.god_mode", true);
    o.set_favourite("esp.enabled", true);
    o.set_favourite("heal", true);  // not a switch
    CHECK(quick_bar(o) == (std::vector<std::string>{"esp.enabled", "player.god_mode"}));
    k.frame();
    k.press('2');
    CHECK(!handle_hotkeys(k.p, false, o, &a).show_quick_bar && !a.v.on[kGod]);
    k.down = {0x02};
    k.frame();
    k.press('2');
    CHECK(handle_hotkeys(k.p, false, o, &a).show_quick_bar && a.v.on[kGod] && !o.on("esp.enabled"));
}

// STATE-1 (UI-2 A): the quick bar colours an entry by its measured state, exactly like the menu - green only
// for Active, not merely because the switch is on. A game toggle reads toggle_state; a local UI switch is
// Active when on, Inactive when off.
TEST(quick_bar_colour_follows_the_measured_state_not_the_switch) {
    LiveOptions o;
    FakeActions a;
    const std::size_t i = static_cast<std::size_t>(PlayerToggle::GodMode);
    for (const FeatureState s : {FeatureState::Pending, FeatureState::Sent, FeatureState::Active, FeatureState::Error}) {
        a.v.toggle_state[i] = s;
        CHECK(quick_bar_state("player.god_mode", o, a.v) == s);  // the game toggle follows the measurement
    }
    a.v.on[i] = true;  // even switched on, an unmeasured (Inactive) toggle is not green
    a.v.toggle_state[i] = FeatureState::Inactive;
    CHECK(quick_bar_state("player.god_mode", o, a.v) == FeatureState::Inactive);
    // a local UI switch takes effect at once: on -> Active, off -> Inactive
    CHECK(quick_bar_state("cross.enabled", o, a.v) == FeatureState::Inactive);
    o.set("cross.enabled", 1);
    CHECK(quick_bar_state("cross.enabled", o, a.v) == FeatureState::Active);
}

TEST(hotkeys_panic_key_wins) {
    Keys k;
    LiveOptions o;
    k.frame();
    k.press(0x2E);
    CHECK(handle_hotkeys(k.p, false, o, nullptr).panic);
    CHECK(!handle_hotkeys(k.p, true, o, nullptr).panic);  // DELETE also edits text in the menu
}

TEST(hotkeys_profile_is_applied_to_the_game) {
    LiveOptions o;
    FakeActions a;
    a.v.on[static_cast<int>(PlayerToggle::NoHunger)] = true;
    set_game_toggle(PlayerToggle::DamageDealt, true, o, a);
    set_game_value(PlayerToggle::DamageDealt, 99, o, a);
    FakeActions fresh;
    fresh.v.on[static_cast<int>(PlayerToggle::NoHunger)] = true;
    apply_game_toggles(o, fresh);
    CHECK(fresh.v.on[static_cast<int>(PlayerToggle::DamageDealt)] && !fresh.v.on[static_cast<int>(PlayerToggle::NoHunger)]);
    CHECK_EQ(fresh.v.value[static_cast<int>(PlayerToggle::DamageDealt)], 20.0);
}

TEST(menu_key_can_be_changed) {
    MenuToggle t;
    t.set_open_key(0x24);
    t.on_key(0x2D, true, false);
    CHECK(!t.is_open());
    t.on_key(0x24, true, false);
    CHECK(t.is_open());
}
