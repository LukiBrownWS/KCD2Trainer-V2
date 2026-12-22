// The player's live health/stamina, read through the game's own Lua runtime rather than a raw
// memory offset - see docs/DECISIONS.md for why. Everything here is pure (no engine/process
// access), so it is fully unit-testable without a real game.
#pragma once
#include <string>

namespace kt {

struct PlayerState {
    bool available = false;
    double health = 0.0;
    double stamina = 0.0;
    std::string error;  // non-empty whenever available == false; empty whenever available == true
};

// The Lua chunk sent via GameEngine::exec_lua() to read the player's current health and stamina
// through "player.soul:GetState(name)" - the same generic accessor KCD2Trainer-SP (V1)'s runtime
// already uses for both values (KCD2Trainer-SP/lua/runtime/10_player.lua's local `state()`
// helper), guarded with the same existence checks V1's own 01_core.lua `G('player')` validator
// uses (a table with non-nil .soul/.inventory/.id) before trusting it is really the player.
// NEVER confirmed against a real game by V1 either (KCD2Trainer-SP/CLAUDE.md: "No feature has been
// verified in the real game") - this is why the reply is always parsed defensively, never trusted
// blindly, and why FeatureStatus::RealGameVerified is never set without an actual real-game test.
std::string build_player_state_query();

// Parses this chunk's reply from the "kt_out" channel.
// - "" (nothing arrived - exec_lua failed, the channel is not ready, or the chunk never ran):
//   !available, error explains it is an empty reply.
// - "no_player" (the chunk's own guard: `player` is not a valid table): !available, says so.
// - "read_failed" (the chunk's own guard: GetState itself errored or returned a non-number):
//   !available, says so.
// - "<number>,<number>": available, health/stamina set from the two numbers.
// - anything else (unexpected shape - a stale reply from a different request, a corrupted
//   channel): !available, quotes the unexpected text rather than guessing a split.
PlayerState parse_player_state_reply(const std::string& reply);

}  // namespace kt
