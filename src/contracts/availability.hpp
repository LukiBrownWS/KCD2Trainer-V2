// What decides whether a feature can be used right now (UNIFY-1: one program, no game modes). A feature
// names what it depends on (its provider); whether that provider works is worked out at run time from the
// current inputs. Pure: no I/O, no dependency on the feature registry (contracts sit below features).
#pragma once
#include <functional>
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

// INDEP-1: a GameRuntime feature works out its own availability, at use, from the two things it can
// observe through callbacks it holds - whether the game's script channel is ready (engine attached and
// a tick running) and whether client scripts are allowed (the KCD:MP client's guard). Either callback
// may be empty: an empty one counts as "yes". This replaces the old bulk switch that pushed one reason
// onto every feature at once; each feature now calls this itself, so one feature's own failure never
// touches another, and nothing a server or companion does changes a game feature's answer.
FeatureAvailability game_runtime_availability(const std::function<bool()>& script_channel_ready,
                                              const std::function<bool()>& scripts_allowed);

}  // namespace kt
