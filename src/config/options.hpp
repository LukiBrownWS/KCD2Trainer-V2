// The menu's options that are not game toggles (ESP, crosshair, loot, menu), plus key binds and favourites
// for everything. One table describes them; LiveOptions holds the current values, thread-safe: the UI
// thread changes them, the game's main thread and the overlay read them.
#pragma once
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace kt {

enum class OptionKind { Switch, Number, Colour, Choice, Key };
struct OptionDef {
    const char* id;
    const char* label;  // Polish
    const char* note;   // "" = none
    OptionKind kind;
    double preset;              // Colour: 0xRRGGBB; Choice: index; Key: virtual-key code
    double lo = 0, hi = 0;      // Number
    const char* extra = "";     // Number: printf format; Choice: "a|b|c"
};
const std::vector<OptionDef>& option_defs();
const OptionDef* find_option(std::string_view id);

// The menu is opened by a WM_KEYDOWN carrying this very code: mouse buttons, SHIFT / CTRL / ALT, F10,
// PRINT SCREEN and the Windows keys never arrive that way, and ESC only closes.
bool can_open_menu(int vk);

struct OptionProfile {
    std::map<std::string, double> values;  // options, and game toggles ("player.god_mode" = 1, "...#" = its value)
    std::map<std::string, int> keys;       // id -> virtual-key code
    std::set<std::string> favourites;
    bool operator==(const OptionProfile&) const = default;
};
OptionProfile default_profile();

class LiveOptions {
public:
    LiveOptions() : profile_(default_profile()), saved_(profile_) {}

    double get(const std::string& id) const;  // the stored value, else the option's preset, else 0
    bool on(const std::string& id) const { return get(id) != 0; }
    void set(const std::string& id, double value);  // clamped for known options
    void reset(const std::vector<std::string>& ids);

    int key(const std::string& id) const;            // 0 = none
    void set_key(const std::string& id, int vk);     // one key does one thing: taken from any other id
    void clear_keys();
    std::vector<std::string> bound_to(int vk) const;

    bool favourite(const std::string& id) const;
    void set_favourite(const std::string& id, bool on);

    OptionProfile profile() const;
    void load(OptionProfile p);  // replaces everything; counts as saved
    void mark_saved();
    bool changed() const;        // since the last load / save

private:
    mutable std::mutex mutex_;
    OptionProfile profile_, saved_;
};

}  // namespace kt
