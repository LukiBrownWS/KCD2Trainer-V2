#include "engine/player_state.hpp"

#include <cmath>
#include <cstdlib>

namespace kt {

std::string build_player_state_query() {
    return
        "local p = player\n"
        "if type(p) ~= 'table' or type(p.soul) ~= 'table' or p.id == nil then\n"
        "  System.SetCVar('kt_out', 'no_player')\n"
        "  return\n"
        "end\n"
        "local ok1, h = pcall(p.soul.GetState, p.soul, 'health')\n"
        "local ok2, s = pcall(p.soul.GetState, p.soul, 'stamina')\n"
        "if ok1 and ok2 and tonumber(h) and tonumber(s) then\n"
        "  System.SetCVar('kt_out', tostring(tonumber(h)) .. ',' .. tostring(tonumber(s)))\n"
        "else\n"
        "  System.SetCVar('kt_out', 'read_failed')\n"
        "end\n";
}

namespace {

// The whole token must parse, not just a prefix of it - strtod silently stopping partway through
// a malformed token (e.g. "12abc") must count as a failure, not as the number "12". Independent
// review (Minor): strtod also accepts "nan"/"inf" as fully-consumed tokens - rejected here too, so
// a stray NaN/Infinity from the game is surfaced as "unexpected reply shape" (an honest failure),
// never displayed as a player stat.
bool parse_strict_double(const std::string& token, double& out) {
    if (token.empty()) return false;
    char* end = nullptr;
    const double v = std::strtod(token.c_str(), &end);
    if (end != token.c_str() + token.size()) return false;
    if (!std::isfinite(v)) return false;
    out = v;
    return true;
}

}  // namespace

PlayerState parse_player_state_reply(const std::string& reply) {
    PlayerState state;
    if (reply.empty()) {
        state.error = "no reply arrived on the kt_out channel";
        return state;
    }
    if (reply == "no_player") {
        state.error = "the Lua chunk's own guard found no valid player table (not in a game session yet?)";
        return state;
    }
    if (reply == "read_failed") {
        state.error = "player.soul:GetState('health'/'stamina') errored or returned a non-number";
        return state;
    }
    const std::size_t comma = reply.find(',');
    if (comma == std::string::npos || comma == 0 || comma == reply.size() - 1) {
        state.error = "unexpected reply shape (not \"<number>,<number>\"): \"" + reply + "\"";
        return state;
    }
    double health = 0.0;
    double stamina = 0.0;
    if (!parse_strict_double(reply.substr(0, comma), health) ||
        !parse_strict_double(reply.substr(comma + 1), stamina)) {
        state.error = "unexpected reply shape (not two numbers): \"" + reply + "\"";
        return state;
    }
    state.available = true;
    state.health = health;
    state.stamina = stamina;
    return state;
}

}  // namespace kt
