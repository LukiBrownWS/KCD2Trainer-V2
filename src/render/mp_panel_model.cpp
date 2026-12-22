#include "render/mp_panel_model.hpp"

#include <charconv>
#include <cstdio>

namespace kt::render {
namespace {

// std::to_chars, not snprintf: independent of the CRT locale (review M8).
std::string fmt1(double v) {
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed, 1);
    return res.ec == std::errc() ? std::string(buf, res.ptr) : std::string("?");
}

std::string or_unknown(const std::string& s) { return s.empty() ? "unknown" : s; }

std::string uptime(long seconds) {
    if (seconds < 0) return "unknown";
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%ldh %02ldm", seconds / 3600, (seconds / 60) % 60);
    return buf;
}

}  // namespace

std::vector<PanelLine> build_mp_panel(const MultiplayerState& s) {
    using K = PanelLine::Kind;
    std::vector<PanelLine> out;
    if (!s.is_multiplayer) {
        out.push_back({K::Unavailable, "Unavailable: this is not a KCD:MP session"});
        return out;
    }

    out.push_back({K::Heading, "Session (KCD:MP server status)"});
    if (s.session_state == ProbeState::Ok) {
        const ServerStatus& v = s.server;
        out.push_back({K::Text, "Server: " + or_unknown(v.name)});
        out.push_back({K::Text, "Level: " + or_unknown(v.level) + "   Game mode: " + or_unknown(v.gamemode)});
        out.push_back({K::Text, "Server version: " + or_unknown(v.version)});
        out.push_back({K::Text, v.players >= 0 && v.max_players >= 0
                                    ? "Players: " + std::to_string(v.players) + " / " + std::to_string(v.max_players)
                                    : std::string("Players: unknown")});
        out.push_back({K::Text, "Uptime: " + uptime(v.uptime_seconds) + "   World time: " + or_unknown(v.world_time)});
        out.push_back({K::Text, std::string("Your name on the server's player list: ") +
                                    (s.self_listed == 1 ? "listed: yes"
                                     : s.self_listed == 0 ? "listed: no"
                                                          : "listed: cannot tell")});
    } else {
        out.push_back({K::Unavailable, "Unavailable"});
        out.push_back({K::Reason, s.session_reason.empty() ? "(no reason given)" : s.session_reason});
    }

    out.push_back({K::Heading, "Your character (server-authoritative)"});
    if (s.vitals_state == ProbeState::Ok) {
        const VitalsReply& v = s.vitals;
        out.push_back({K::Text, "Health:  " + fmt1(v.health) + " / " + fmt1(v.max_health)});
        out.push_back({K::Text, "Stamina: " + fmt1(v.stamina) + " / " + fmt1(v.max_stamina)});
        if (v.dead) out.push_back({K::Text, "State: dead"});
    } else {
        out.push_back({K::Unavailable, "Unavailable"});
        out.push_back({K::Reason, s.vitals_reason.empty() ? "(no reason given)" : s.vitals_reason});
        if (!s.link_code.empty() &&
            (s.vitals_state == ProbeState::NotConfigured || s.vitals.outcome == VitalsOutcome::NotLinked)) {
            out.push_back({K::LinkCode, "/kt_link " + s.link_code});
        }
    }
    out.push_back({K::Note, "Values come from the server only (KCD:MP http_status and the operator's kt_vitals "
                            "companion). Nothing here is read from the game's memory or client scripts."});
    return out;
}

}  // namespace kt::render
