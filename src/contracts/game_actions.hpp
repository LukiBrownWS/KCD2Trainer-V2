// What the Player and World tabs talk to. Single Player: ScriptGameActions
// (engine/sp_game_actions) - the game's own Lua API on the main thread. In a KCD:MP session that
// service stays unavailable and says why: the server owns the character and the world.
// The UI only reads view() and queues work; every result is what the game reported back.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace kt {

enum class PlayerToggle {
    GodMode, InfiniteStamina, NoHunger, NoExhaustion, NoAlcoholism, FastTravel,
    IgnoreHits, DamageTaken, NoFallDamage, DamageDealt, OneHitKills,  // damage
    NeedsRate, SkillXp, ImmuneAilments, AbilitiesUnlocked,            // survival, progress
    EasySmithing, SafeSharpening, SharpeningSpeed,                    // crafting
    CombatStamina, ExhaustEnemies,                                    // sword combat (SP-1)
    SteadyAim, InfiniteAmmo,                                           // ranged combat (SP-2)
    HideHud, HideCompass, HideStats, HideCursorDot, AlwaysClean, Fov,  // visuals (SP-3)
    NoBleeding, HealthRegen, MoveSpeed, Noclip, StealthInvisible, StealthBoost,  // player & stealth (SP-4)
    Count
};
constexpr int kPlayerToggles = static_cast<int>(PlayerToggle::Count);
const char* player_toggle_id(PlayerToggle t);  // Feature Registry id, also the companion's name for it

struct ToggleInfo {
    const char* id;
    const char* label;   // Polish
    const char* note;    // what it does, one line
    double lo = 1, hi = 0, preset = 0;  // the value that goes with the switch; lo > hi = none
    const char* format = "";            // printf format of the value
    bool has_value() const { return lo <= hi; }
};
const ToggleInfo& toggle_info(PlayerToggle t);
double clamp_toggle_value(PlayerToggle t, double v);  // into the allowed range; not a number = the preset

enum class ActionKind {
    SetHealth, SetStamina, SetEnergy, SetNourishment,  // a = value
    Heal, RestoreNeeds,
    SetStat, SetSkill,  // text = name, a = level
    RaiseAll,           // a = level: every stat and skill below it is raised to it
    TeleportTo,         // a, b, c = x, y, z; has_z false = on the ground
    TeleportForward,    // a = metres
    TeleportMarker,     // the marker the player set on the world map
    SetHour,            // a = 0..24
    SkipHours,          // a = hours
    SetTimeRatio,       // a = game seconds per real second, 0 = frozen, 15 = normal
    SetWeather,         // text = profile, a = blend seconds
    SetRain,            // a = 0..1, -1 = the weather's own
    RevealMap, SaveGame,
    Fly,                // a = 1 / 0
    Wash, RepairAll,
    StopBleeding, HealInjuries, CurePoison, SoberUp, CureAlcoholism, RemoveOvereating, CurePlague, CureAll,
    MaxWeaponSkills,    // every melee-weapon skill raised to the game's skill cap (SP-1)
    MaxMarksmanship,    // marksmanship raised to the game's skill cap (SP-2)
    KillTarget, HealTarget,  // the actor in the crosshair is killed / fully healed (SP-2)
    ClearWanted,             // the player's wanted level is set to zero (SP-4)
    SuperJump,               // a = force (0 = the default): an upward physics impulse (SP-4)
    UnlockAllPerks,          // every perk in the game's own perk table is added to the player (SP-4)
    MaxActivitySkills,       // thievery, alchemy, craftsmanship and survival raised to the game's skill cap (SP-5)
    QuickSave,               // the game's own Game.QuickSave(), distinct from SaveGame's save-via-resting (SP-6)
    // Horse (SP-7, ported from KCD2Trainer-SP lua/runtime/13_horse_dog.lua). All act on the player's own
    // mount (player:GetHorseId -> System.GetEntity); no target ambiguity.
    HorseHeal,               // the mount's health and stamina refilled
    HorseSummon,             // the mount teleported to the ground in front of the player
    HorseMount,              // the player mounts the horse (human:Mount)
    HorseDismount,           // the player dismounts (human:ForceDismount)
    HorseInventory,          // open the mount's inventory (player:HorseInspect)
    HorseMaxStats,           // the mount's str/agi/vit/cou raised to the game's stat cap
    // Dog (SP-8, ported from KCD2Trainer-SP lua/runtime/13_horse_dog.lua). Both act through the player's own
    // dog API (player:FeedDog / player:CancelDogObjective); no world scan, so no target ambiguity.
    DogFeed,                 // feed the player's dog (player:FeedDog)
    DogCancel,               // cancel the dog's current objective (player:CancelDogObjective)
    // Stolen goods (SP-9, ported from KCD2Trainer-SP lua/runtime/11_items.lua). Both walk only the player's
    // own inventory (inventory:GetInventoryTable), so there is no world scan and no ambiguous target: an item
    // is touched only when ItemManager.GetItemOwner proves its owner is not the player.
    ItemsOwnStolen,          // claim every stolen item as the player's own (ItemManager.SetItemOwner)
    ItemsRemoveStolen,       // delete every stolen item from the player's inventory (inventory:DeleteItem)
    Count
};
constexpr int kActionKinds = static_cast<int>(ActionKind::Count);
const char* action_id(ActionKind k);     // protocol name ("set_health"), stable
const char* action_label(ActionKind k);  // Polish UI / history text

struct GameAction {
    ActionKind kind = ActionKind::Heal;
    double a = 0, b = 0, c = 0;
    bool has_z = false;
    std::string text;
};

struct NamedAttribute {
    const char* id;
    const char* label;  // Polish
};
inline constexpr int kStatCount = 5;
inline constexpr int kSkillCount = 30;
inline constexpr int kMaxLevel = 30;
extern const std::array<NamedAttribute, kStatCount> kStats;
extern const std::array<NamedAttribute, kSkillCount> kSkills;

inline constexpr int kWeatherCount = 18;
extern const std::array<NamedAttribute, kWeatherCount> kWeather;  // the level's own time-of-day profiles

// "" when the action is well-formed (known names, finite numbers in range), else the reason. Checked
// before anything is sent: names end up inside a script / a request body.
std::string validate_action(const GameAction& a);
std::string describe_action(const GameAction& a);  // "Ustaw godzinę: 12.5" - for the history

enum class ActionOutcome {
    None,
    Queued,
    Done,    // the game / server confirmed the new value
    Sent,    // the call ran, but the game offers nothing to confirm it with
    Failed,  // refused or not changed - with the reason
};
struct ActionNote {
    ActionOutcome outcome = ActionOutcome::None;
    std::string text;
};

// STATE-1: one measured state model for toggles, actions and grants. A function is Active only after a read
// that confirmed its real effect in the game - never because it was clicked. Inactive: off. Pending: switched
// on (or queued), no confirming read has run yet. Active: the last pass confirmed the effect. Sent: the pass
// ran but the game offers nothing to confirm it with (so it is never promoted to Active). Error: the game
// refused, or the confirming probe failed - carrying the game's own reason, never an invented one.
// Unavailable: the service / gate is closed (KCD:MP, engine not ready, this feature's own failure).
enum class FeatureState { Inactive, Pending, Active, Sent, Unavailable, Error };
const char* feature_state_label(FeatureState s);  // the Polish word the UI shows ("" for Inactive)
// ActionOutcome maps onto the same model so actions and toggles read one way in the UI.
FeatureState state_of(ActionOutcome o);

struct GameStateSnapshot {
    bool known = false;  // read at least once, and the character is in the world
    std::optional<double> health, max_health, stamina, max_stamina, energy, max_energy, nourishment, max_nourishment;
    std::array<int, kStatCount> stats{};    // -1 = not known
    std::array<int, kSkillCount> skills{};  // -1 = not known
    std::optional<double> x, y, z, hour, ratio, rain, marker_x, marker_y;
    std::string weather;
    bool flying = false;
    GameStateSnapshot() {
        stats.fill(-1);
        skills.fill(-1);
    }
};

struct GameActionsView {
    bool multiplayer = false;
    bool available = false;
    std::string reason;  // why not available
    bool waiting = false;  // available, but no character is in the world yet
    std::uint64_t supported = 0;          // bit per ActionKind (64-bit: there are now more than 32 kinds)
    std::uint64_t toggles_supported = 0;  // bit per PlayerToggle
    bool can_lower_levels = false;
    GameStateSnapshot state;
    std::array<bool, kPlayerToggles> on{};
    std::array<double, kPlayerToggles> value{};  // of the toggles that have one
    std::array<std::string, kPlayerToggles> toggle_note;
    std::array<FeatureState, kPlayerToggles> toggle_state{};  // STATE-1: measured, from a read - not from the click
    std::array<ActionNote, kActionKinds> notes;  // the last result of each action

    bool supports(ActionKind k) const { return (supported >> static_cast<int>(k)) & 1ull; }
    bool supports(PlayerToggle t) const { return (toggles_supported >> static_cast<int>(t)) & 1ull; }
    const ActionNote& note(ActionKind k) const { return notes[static_cast<std::size_t>(k)]; }
};

class IGameActions {
public:
    virtual ~IGameActions() = default;
    // Also tells the service that someone is looking: the live state is only read while the menu is open.
    virtual GameActionsView view() = 0;
    virtual GameActionsView peek() const = 0;  // the same, but nobody is looking: no live state is read for it
    // "" = queued; otherwise why nothing was queued.
    virtual std::string submit(const GameAction& a) = 0;
    virtual void set_toggle(PlayerToggle t, bool on) = 0;
    virtual void set_toggle_value(PlayerToggle t, double value) = 0;
};

}  // namespace kt
