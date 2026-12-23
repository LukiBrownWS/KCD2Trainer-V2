// What the ESP overlay (Native UI) asks of whichever provider can see the world: the camera and a list of
// entities near the player. Today's provider is the optional Lua one (engine/esp_scan, Single Player
// only); a native one (camera and entity list from the engine) can replace it behind this interface.
// Pure data, no game access.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "contracts/geometry.hpp"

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

class IEspSource {
public:
    virtual ~IEspSource() = default;
    virtual std::string unavailable_reason() const = 0;  // "" = ready
    virtual void set_request(const EspRequest& r) = 0;    // any thread; nothing runs while it asks for nothing
    virtual EspFrame frame() const = 0;                   // any thread
};

}  // namespace kt
