// Key binds, the quick bar and the panic key while the menu is closed. The keyboard is only looked at
// (GetAsyncKeyState, passed in as a function): no message is taken from the game, so the input capture of
// win32_input is not involved. Pure logic, called once per frame on the Present thread.
#pragma once
#include <array>
#include <functional>
#include <string>
#include <vector>

#include "config/options.hpp"
#include "config/settings.hpp"  // HistoryResult: a notice carries how it should read (Ok / Unsure / Failed)
#include "contracts/game_actions.hpp"

namespace kt::render {

// STATE-1: what to tell the player, and how it should read. A game toggle switched on is Unsure ("włączam…"),
// because turning it on does not yet prove it works; "niedostępne" is Failed, not a green success. An empty
// text means there is nothing to say.
struct HotkeyNotice {
    HistoryResult result = HistoryResult::Ok;
    std::string text;
};

class KeyPoller {
public:
    // active = the game (or the menu) is in the foreground. Keys already down when it becomes active, or
    // on the very first call, do not count as pressed.
    void update(bool active, const std::function<bool(int)>& is_down);
    bool held(int vk) const { return vk > 0 && vk < 256 && down_[static_cast<std::size_t>(vk)]; }
    bool pressed(int vk) const { return vk > 0 && vk < 256 && pressed_[static_cast<std::size_t>(vk)]; }
    int first_pressed() const;  // 0 = none; for "press a key to bind it"

private:
    std::array<bool, 256> down_{}, pressed_{};
    bool primed_ = false;
};

std::string key_name(int vk);  // "INSERT", "MOUSE2", "F7", "J"

// The one way to switch something, for the menu, the keys and the quick bar: a game toggle, an option, or
// a one-shot action. Returns what to tell the player and how it should read (empty text = nothing).
HotkeyNotice flip(const std::string& id, LiveOptions& options, IGameActions* actions);
void set_game_toggle(PlayerToggle t, bool on, LiveOptions& options, IGameActions& actions);
void set_game_value(PlayerToggle t, double value, LiveOptions& options, IGameActions& actions);
void apply_game_toggles(const LiveOptions& options, IGameActions& actions);  // after loading a profile
// STATE-1: the quick bar colours an entry by its measured state, exactly like the menu - green only when the
// game confirmed the effect (Active), not merely because the switch is on. A game toggle takes its state from
// the view (toggle_state); a local UI switch is Active when on, Inactive when off (it takes effect at once).
FeatureState quick_bar_state(const std::string& id, const LiveOptions& options, const GameActionsView& v);
std::string label_of(const std::string& id);
bool find_toggle(const std::string& id, PlayerToggle& out);
bool find_action(const std::string& id, ActionKind& out);  // only actions that need no value

std::vector<std::string> quick_bar(const LiveOptions& options);  // the first ten favourite switches

struct HotkeyResult {
    bool panic = false;
    bool show_quick_bar = false;
    std::vector<HotkeyNotice> messages;
};
HotkeyResult handle_hotkeys(const KeyPoller& keys, bool menu_open, LiveOptions& options, IGameActions* actions);

}  // namespace kt::render
