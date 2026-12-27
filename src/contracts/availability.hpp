// What decides whether a feature can be used right now (UNIFY-1: one program, no game modes). A feature
// names what it depends on (its provider); whether that provider works is worked out at run time from the
// current inputs. Pure: no I/O, no dependency on the feature registry (contracts sit below features).
#pragma once
#include <string>

namespace kt {

// What a feature depends on to work. A source, never a mode the game is in.
enum class FeatureProvider {
    ClientLocal,   // the trainer's own interface: overlay, crosshair, hotkeys
    GameRuntime,   // the running game, through its own script channel
    LocalData,     // local files and folders (item tables, localisation, server mods on disk)
    ServerService  // an optional API a server offers (KCD:MP status, the operator's companion)
};

// "ClientLocal", "GameRuntime", "LocalData", "ServerService" - the text docs/FEATURE_MATRIX.md uses.
const char* provider_name(FeatureProvider provider);

// What works at this moment. Every field is an input measured by the caller; none of them is a mode.
struct RuntimeInputs {
    bool script_channel_ready = false;   // the game's own script channel exists and answers
    bool client_blocks_scripts = false;  // the KCD:MP client's guard limits client scripts: respected, never worked around
    bool server_data_ready = false;      // a server answers with data (status, companion)
    bool local_data_ready = true;        // the local game files were read
};

struct FeatureAvailability {
    bool available = false;
    std::string reason;  // non-empty whenever !available
};

FeatureAvailability feature_availability(FeatureProvider provider, const RuntimeInputs& inputs);

// The reason a GameRuntime feature gives while the KCD:MP client's guard blocks client scripts. One text,
// used wherever that input is reported (menu, Status page, log).
const char* client_scripts_blocked_reason();

}  // namespace kt
