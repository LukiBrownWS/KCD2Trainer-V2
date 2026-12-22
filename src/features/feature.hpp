// A feature as the V2 Feature Registry tracks it: not what the UI will look like (that is a later
// stage), but whether a native implementation backs it yet, for which profile, and why not when it
// doesn't.
#pragma once
#include <string>
#include <string_view>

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

// Which game mode a feature is meant for. KCD2Trainer-SP's distinction between a request handled by
// the Lua bridge (works in SP only; the KCD:MP script guard blocks System.SetCVar('kt_out', ...) in
// multiplayer) and the overlay (drawn locally, so it works in both) becomes explicit here.
enum class Profile { SinglePlayer, Multiplayer, Both };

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
    Profile profile = Profile::SinglePlayer;
    FeatureStatus status = FeatureStatus::NotImplemented;
    std::string reason;  // required and non-empty whenever status != Implemented/Tested
};

}  // namespace kt
