// What the ESP shows, read through the game's own Lua API on the main thread. Single Player only: in a
// KCD:MP session no client script runs (DECISIONS.md D7) and other players are never shown.
//
// The game's Lua state keeps the scanner (KT2ESP): it looks around once a second, remembers what it found
// and reports the camera plus one part of the list every frame, so no single reply gets long.
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "engine/script_channel.hpp"
#include "render/projection.hpp"

namespace kt {

struct EspEntity {
    char kind = 0;  // p people, w predators, a animals, h horses | c chests, b bodies, i items, g herbs, l locked, d doors
    Vec3 pos;
    std::string flags;  // f fights the player, n behind a wall, x hidden | s stealing, e empty, o searched, u cannot be used
    std::string name;   // the game's name of the entity, or an item class GUID
    bool has(char f) const { return flags.find(f) != std::string::npos; }
};

struct EspRequest {
    double actor_range = 0, loot_range = 0;
    std::string kinds;  // letters of EspEntity::kind
    bool walls = false;
    double herb_range = 0;  // herbs have a range of their own
    bool any() const { return !kinds.empty(); }
    bool operator==(const EspRequest&) const = default;
};

struct EspFrame {
    bool valid = false;  // a camera was read recently
    Camera camera;
    std::shared_ptr<const std::vector<EspEntity>> entities;
};

std::string build_esp_setup_chunk();
std::string build_esp_frame_chunk(const EspRequest& r, double now, int part_bytes);

struct EspPart {
    Camera camera;
    bool first = false, last = false;
    std::vector<EspEntity> entities;
};
// False when `reply` is not a complete part (a reply cut short lacks its end mark).
bool parse_esp_part(const std::string& reply, EspPart& out);

class EspScanner {
public:
    EspScanner(IScriptChannel& channel, std::function<bool()> is_single_player,
               std::function<void(const std::string&)> log = nullptr);
    void set_unavailable(std::string reason);  // "" = ready
    std::string unavailable_reason() const;
    void set_request(const EspRequest& r);  // any thread; nothing runs while it asks for nothing
    EspFrame frame() const;                 // any thread
    void on_main_tick(double now);

private:
    IScriptChannel& channel_;
    std::function<bool()> is_single_player_;
    std::function<void(const std::string&)> log_;

    // main thread only
    std::vector<EspEntity> building_;
    bool collecting_ = false;
    int part_bytes_ = 2400;
    int errors_ = 0;
    double paused_until_ = 0;

    mutable std::mutex mutex_;
    std::string reason_ = "czekam na silnik gry";
    EspRequest request_;
    EspFrame frame_;
};

}  // namespace kt
