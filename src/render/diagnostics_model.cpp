#include "render/diagnostics_model.hpp"

#include <algorithm>

#include "render/mp_panel_model.hpp"

namespace kt::render {
namespace {

// What data/mp_poller.cpp (companion_silent_text) starts a silent companion's reason with. The same companion
// is found silent by the vitals, the inventory and the grant probes, each time with its own technical detail.
constexpr const char* kSilentCompanion = "companion nie odpowiada na porcie TCP ";

constexpr const char* kGrantArea = "Dodawanie przedmiotów";

struct Entry {
    std::vector<std::string> areas;
    std::string reason, key;
};

void add(std::vector<Entry>& entries, const std::string& area, const std::string& reason) {
    if (reason.empty()) return;
    const std::string key = reason_key(reason);
    for (Entry& e : entries)
        if (e.key == key) {
            if (std::find(e.areas.begin(), e.areas.end(), area) == e.areas.end()) e.areas.push_back(area);
            return;
        }
    entries.push_back({{area}, reason, key});
}

// The grant service ends a silent-companion reason with grant_needs_operator_text(), so that its result is
// complete on its own. Here the cause and the hint are separate reasons: the cause is shared with the
// other functions that found the companion silent, the hint is about the grant alone.
std::string without_operator_hint(const std::string& reason, bool& had_hint) {
    const std::string hint = grant_needs_operator_text();
    const std::string tail = ". " + hint;
    if (reason == hint) {
        had_hint = true;
        return {};
    }
    if (reason.size() > tail.size() && reason.compare(reason.size() - tail.size(), tail.size(), tail) == 0) {
        had_hint = true;
        return reason.substr(0, reason.size() - tail.size());
    }
    return reason;
}

}  // namespace

std::string reason_key(const std::string& reason) {
    if (reason.compare(0, std::char_traits<char>::length(kSilentCompanion), kSilentCompanion) != 0) return reason;
    if (reason.empty() || reason.back() != ')') return reason;
    int depth = 0;
    for (std::size_t i = reason.size(); i-- > 0;) {
        if (reason[i] == ')') ++depth;
        else if (reason[i] == '(' && --depth == 0) {
            std::string key = reason.substr(0, i);
            while (!key.empty() && key.back() == ' ') key.pop_back();
            return key.empty() ? reason : key;
        }
    }
    return reason;
}

std::vector<DiagnosticLine> build_diagnostics(const MenuInputs& menu, const MultiplayerState& mp, const GrantServiceView& grant) {
    std::vector<Entry> entries;
    for (const Page& p : pages()) {
        const PageAvailability a = page_availability(p.id, menu);
        if (!a.available) add(entries, p.label, a.reason);
    }

    bool hint = false;
    if (mp.is_multiplayer) {
        for (const MpFunction& f : build_mp_functions(mp, grant, menu.catalog)) {
            if (f.state != Availability::Unavailable) continue;
            const bool is_grant = f.name == kGrantArea;
            add(entries, f.name, is_grant ? without_operator_hint(f.reason, hint) : f.reason);
        }
    } else if (const GrantAvailability a = grant_availability(grant); a.state == Availability::Unavailable) {
        add(entries, kGrantArea, without_operator_hint(a.reason, hint));
    }
    // A companion that answers but has no kt_grant refuses the request itself; the hint is the same.
    if (grant.current.state == GrantState::Refused && grant.current.code == "no_grant_module") hint = true;
    if (hint) add(entries, kGrantArea, grant_needs_operator_text());

    std::vector<DiagnosticLine> out;
    for (const Entry& e : entries) {
        std::string area;
        for (const std::string& a : e.areas) area += (area.empty() ? "" : ", ") + a;
        out.push_back({std::move(area), e.reason});
    }
    return out;
}

}  // namespace kt::render
