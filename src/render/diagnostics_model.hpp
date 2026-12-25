// The Status page's diagnostics: why a function is unavailable, as plain data (unit tested without ImGui).
// This is the one place that spells a reason out. Everywhere else a function that cannot be used is
// greyed out and says kUnavailableLabel; the same reasons are in the log. Each reason is listed once,
// with every area it applies to - the same cause reported by three functions is still one line.
#pragma once
#include <string>
#include <vector>

#include "contracts/item_grant.hpp"
#include "contracts/multiplayer_state.hpp"
#include "render/menu_model.hpp"

namespace kt::render {

struct DiagnosticLine {
    std::string area;    // the page or function(s) it concerns, e.g. "Twoja postać, Mój ekwipunek"
    std::string reason;  // the full reason, in the words the provider gave
};

// Empty when nothing is unavailable. mp / grant may be default (Single Player, or the services not built yet).
std::vector<DiagnosticLine> build_diagnostics(const MenuInputs& menu, const MultiplayerState& mp, const GrantServiceView& grant);

// Two reasons that differ only in their trailing "(technical detail)" are one reason: the same silent
// companion is reported by several probes, each with its own error text.
std::string reason_key(const std::string& reason);

}  // namespace kt::render
