// A feature as the V2 Feature Registry tracks it: not what the UI will look like (that is a later
// stage), but whether a native implementation backs it yet, what it depends on (its provider), and why
// not when it doesn't. There are no per-mode variants: whether the provider works right now is worked
// out at run time (contracts/availability.hpp).
#pragma once
#include <string>
#include <string_view>

#include "contracts/availability.hpp"

namespace kt {

enum class Category {
    Sword,
    Ranged,
    Damage,
    Visuals,
    Player,
    Items,
    World,
    Horse,
    Dog,
    Activities,
    Trade,
    System,
    Combat,  // new in V2: features that need the native entity/data layer, not the Lua bridge
    Count
};

enum class FeatureStatus {
    Implemented,         // a native V2 implementation exists and compiles against real data sources
    Tested,              // Implemented, and covered by its own passing test
    RealGameVerified,    // Tested, AND a real-game session confirmed the displayed/affected value is
                          // correct - never set from a compile or a unit test result alone (Stage 2B
                          // rule: "nigdy nie oznaczaj funkcji jako zweryfikowanej tylko dlatego, że kod
                          // się kompiluje")
    Unavailable,         // no implementation is planned; `reason` says why (e.g. a policy boundary)
    NotImplemented,      // planned but not yet built; `reason` says what is missing
};

struct FeatureDescriptor {
    std::string id;
    Category category = Category::System;
    FeatureProvider provider = FeatureProvider::GameRuntime;
    FeatureStatus status = FeatureStatus::NotImplemented;
    std::string reason;  // required and non-empty whenever status != Implemented/Tested
};

}  // namespace kt
