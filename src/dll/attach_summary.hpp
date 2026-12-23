// What InitializeTrainer found when it attached, as one human-readable block for trainer.log. Pure
// formatting over values the caller already gathered, so it can be unit tested without a game
// process, a real engine or a real data source.
#pragma once
#include <cstddef>
#include <string>

#include "contracts/data_source.hpp"
#include "render/renderer.hpp"

namespace kt {

struct AttachSummary {
    bool engine_found = false;
    // Stage 2B MP: what kind of session this is (kt::to_string(GameMode)) and, when non-empty, what
    // role the engine attach plays in it (in multiplayer it is a read-only diagnostic).
    std::string game_mode = "single-player";
    std::string engine_note;
    std::size_t feature_count = 0;
    std::size_t implemented_count = 0;
    std::size_t tested_count = 0;
    // Stage 2B: FeatureStatus::RealGameVerified count - distinct from tested_count (Tested means
    // only a unit test passed; this means an actual real-game session also confirmed it).
    std::size_t real_game_verified_count = 0;
    std::size_t unavailable_count = 0;
    std::size_t not_implemented_count = 0;
    DataSourceStatus data_source_status = DataSourceStatus::NotImplemented;
    RendererStatus renderer_status = RendererStatus::NotImplemented;
};

std::string build_attach_summary(const AttachSummary& summary);

}  // namespace kt
