// The Feature Registry: an honest inventory of every feature the Stage 1 spec requires, native or
// not yet. Unlike KCD2Trainer-SP's registry (a fixed compiled-in list), this one is a mutable
// container so later stages can register native implementations as they land, without rewriting a
// single source() function. Nothing is removed from it - a feature with no implementation plan stays
// listed as Unavailable, with a reason, rather than disappearing.
#pragma once
#include <cstddef>
#include <string_view>
#include <vector>

#include "features/feature.hpp"

namespace kt {

class FeatureRegistry {
public:
    // False, and the registry unchanged, when `descriptor.id` is already present.
    bool add(FeatureDescriptor descriptor);

    const std::vector<FeatureDescriptor>& all() const { return entries_; }
    const FeatureDescriptor* find(std::string_view id) const;
    std::size_t count(FeatureStatus status) const;

private:
    std::vector<FeatureDescriptor> entries_;
};

// The 88 features ported from KCD2Trainer-SP (each NotImplemented: the native V2 implementation
// that would replace the Lua bridge has not been built yet) plus the 17 new entries Stage 1's spec
// added (MP diagnostics/info/catalog and the Visuals ESP set, including visuals.player_esp, which
// is NotImplemented with a concrete technical reason: KCD:MP exposes other players' positions only
// server-side (GetPlayerPos), reachable through the authorized companion, so it is feasible and
// planned, not an arbitrary "Unavailable" - see its reason).
FeatureRegistry build_default_registry();

}  // namespace kt
