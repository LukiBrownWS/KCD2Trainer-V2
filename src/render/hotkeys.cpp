#include "render/hotkeys.hpp"

#include "render/status_label.hpp"

namespace kt::render {

void KeyPoller::update(bool active, const std::function<bool(int)>& is_down) {
    pressed_.fill(false);
    if (!active) {
        down_.fill(false);
        primed_ = false;
        return;
    }
    for (int vk = 1; vk < 255; ++vk) {
        const auto i = static_cast<std::size_t>(vk);
        const bool d = is_down(vk);
        pressed_[i] = primed_ && d && !down_[i];
        down_[i] = d;
    }
    primed_ = true;
}

int KeyPoller::first_pressed() const {
    for (int vk = 2; vk < 255; ++vk) {
        if (vk == 0x10 || vk == 0x11 || vk == 0x12) continue;  // SHIFT / CTRL / ALT also report their left or right key
        if (pressed(vk)) return vk;
    }
    return 0;
}

std::string key_name(int vk) {
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return std::string(1, static_cast<char>(vk));
    if (vk >= 0x70 && vk <= 0x87) return "F" + std::to_string(vk - 0x6F);
    if (vk >= 0x60 && vk <= 0x69) return "NUM " + std::to_string(vk - 0x60);
    switch (vk) {
        case 0: return "–";
        case 0x01: return "MOUSE1";
        case 0x02: return "MOUSE2";
        case 0x04: return "MOUSE3";
        case 0x05: return "MOUSE4";
        case 0x06: return "MOUSE5";
        case 0x08: return "BACKSPACE";
        case 0x09: return "TAB";
        case 0x0D: return "ENTER";
        case 0x13: return "PAUSE";
        case 0x14: return "CAPS LOCK";
        case 0x1B: return "ESC";
        case 0x20: return "SPACJA";
        case 0x21: return "PAGE UP";
        case 0x22: return "PAGE DOWN";
        case 0x23: return "END";
        case 0x24: return "HOME";
        case 0x25: return "LEWO";
        case 0x26: return "GÓRA";
        case 0x27: return "PRAWO";
        case 0x28: return "DÓŁ";
        case 0x2D: return "INSERT";
        case 0x2E: return "DELETE";
        case 0xA0: return "LSHIFT";
        case 0xA1: return "RSHIFT";
        case 0xA2: return "LCTRL";
        case 0xA3: return "RCTRL";
        case 0xA4: return "LALT";
        case 0xA5: return "RALT";
        default: return "KLAWISZ " + std::to_string(vk);
    }
}

bool find_toggle(const std::string& id, PlayerToggle& out) {
    for (int i = 0; i < kPlayerToggles; ++i)
        if (id == player_toggle_id(static_cast<PlayerToggle>(i))) return out = static_cast<PlayerToggle>(i), true;
    return false;
}

bool find_action(const std::string& id, ActionKind& out) {
    for (const ActionKind k : {ActionKind::Heal, ActionKind::RestoreNeeds, ActionKind::TeleportMarker, ActionKind::RevealMap,
                               ActionKind::SaveGame, ActionKind::Wash, ActionKind::RepairAll, ActionKind::StopBleeding,
                               ActionKind::HealInjuries, ActionKind::CurePoison, ActionKind::SoberUp, ActionKind::CureAlcoholism,
                               ActionKind::RemoveOvereating, ActionKind::CurePlague, ActionKind::CureAll, ActionKind::MaxWeaponSkills,
                               ActionKind::MaxMarksmanship, ActionKind::KillTarget, ActionKind::HealTarget})
        if (id == action_id(k)) return out = k, true;
    return false;
}

std::string label_of(const std::string& id) {
    PlayerToggle t;
    ActionKind k;
    if (find_toggle(id, t)) return toggle_info(t).label;
    if (find_action(id, k)) return action_label(k);
    if (id == "esp.enabled") return "ESP postaci";
    if (id == "loot.enabled") return "ESP łupów i obiektów";
    if (id == "cross.enabled") return "Celownik";
    const OptionDef* d = find_option(id);
    return d ? d->label : id;
}

bool is_on(const std::string& id, const LiveOptions& options, const GameActionsView& v) {
    PlayerToggle t;
    return find_toggle(id, t) ? v.on[static_cast<std::size_t>(t)] : options.on(id);
}

void set_game_toggle(PlayerToggle t, bool on, LiveOptions& options, IGameActions& actions) {
    options.set(player_toggle_id(t), on ? 1 : 0);
    actions.set_toggle(t, on);
}

void set_game_value(PlayerToggle t, double value, LiveOptions& options, IGameActions& actions) {
    value = clamp_toggle_value(t, value);
    options.set(std::string(player_toggle_id(t)) + "#", value);
    actions.set_toggle_value(t, value);
}

void apply_game_toggles(const LiveOptions& options, IGameActions& actions) {
    const OptionProfile p = options.profile();
    for (int i = 0; i < kPlayerToggles; ++i) {
        const auto t = static_cast<PlayerToggle>(i);
        const auto value = p.values.find(std::string(player_toggle_id(t)) + "#");
        actions.set_toggle_value(t, value != p.values.end() ? value->second : toggle_info(t).preset);
        actions.set_toggle(t, options.on(player_toggle_id(t)));
    }
}

std::string flip(const std::string& id, LiveOptions& options, IGameActions* actions) {
    PlayerToggle t;
    ActionKind k;
    const bool game = find_toggle(id, t);
    if (game || find_action(id, k)) {
        if (!actions) return {};
        const GameActionsView v = actions->peek();
        if (!v.available) return label_of(id) + ": " + kUnavailableLabel;  // why: the Status page and the log
        if (!game) {
            const std::string why = actions->submit({k, 0, 0, 0, false, {}});
            return why.empty() ? std::string() : label_of(id) + ": " + why;  // the result arrives as a notice of its own
        }
        const bool on = !v.on[static_cast<std::size_t>(t)];
        set_game_toggle(t, on, options, *actions);
        return label_of(id) + (on ? ": włączone" : ": wyłączone");
    }
    const OptionDef* d = find_option(id);
    if (!d || d->kind != OptionKind::Switch) return {};
    const bool on = !options.on(id);
    options.set(id, on ? 1 : 0);
    return label_of(id) + (on ? ": włączone" : ": wyłączone");
}

std::vector<std::string> quick_bar(const LiveOptions& options) {
    std::vector<std::string> out;
    for (const std::string& id : options.profile().favourites) {
        PlayerToggle t;
        const OptionDef* d = find_option(id);
        if (out.size() < 10 && (find_toggle(id, t) || (d && d->kind == OptionKind::Switch))) out.push_back(id);
    }
    return out;
}

HotkeyResult handle_hotkeys(const KeyPoller& keys, bool menu_open, LiveOptions& options, IGameActions* actions) {
    HotkeyResult r;
    if (menu_open) return r;
    if (keys.pressed(static_cast<int>(options.get("ui.panic_key")))) {
        r.panic = true;
        return r;
    }
    const auto say = [&r](std::string m) {
        if (!m.empty()) r.messages.push_back(std::move(m));
    };
    if (options.on("ui.quickbar") && keys.held(static_cast<int>(options.get("ui.quickbar_key")))) {
        r.show_quick_bar = true;
        const auto bar = quick_bar(options);
        for (std::size_t i = 0; i < bar.size(); ++i)
            if (keys.pressed(i == 9 ? '0' : '1' + static_cast<int>(i))) say(flip(bar[i], options, actions));
        return r;
    }
    for (const auto& [id, vk] : options.profile().keys)
        if (keys.pressed(vk)) say(flip(id, options, actions));
    return r;
}

}  // namespace kt::render
