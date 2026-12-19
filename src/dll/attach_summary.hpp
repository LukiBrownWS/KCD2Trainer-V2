// What InitializeTrainer found when it attached, as one human-readable block for trainer.log. Pure
// formatting over values the caller already gathered, so it can be unit tested without a game
// process, a real engine or a real data source.
#pragma once
#include <cstddef>
#include <string>

#include "data/data_source.hpp"
#include "render/renderer.hpp"

namespace kt {

struct AttachSummary {
    bool engine_found = false;
    std::size_t feature_count = 0;
    std::size_t implemented_count = 0;
    std::size_t tested_count = 0;
    std::size_t unavailable_count = 0;
    std::size_t not_implemented_count = 0;
    DataSourceStatus data_source_status = DataSourceStatus::NotImplemented;
    RendererStatus renderer_status = RendererStatus::NotImplemented;
};

std::string build_attach_summary(const AttachSummary& summary);

}  // namespace kt
