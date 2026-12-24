#include "data/mp_status.hpp"

#include "core/json.hpp"

namespace kt {

using net::JsonValue;

ServerStatus parse_server_status(int http_status, const std::string& body) {
    ServerStatus s;
    if (http_status == 503) {
        s.error = "the server answered HTTP 503: nobody can join it right now (KCD:MP's documented meaning)";
        return s;
    }
    if (http_status != 200) {
        s.error = "the status endpoint answered HTTP " + std::to_string(http_status);
        return s;
    }
    JsonValue v;
    std::string err;
    if (!parse_json(body, v, err)) {
        s.error = "the status endpoint did not return JSON (" + err + ")";
        return s;
    }
    if (!v.is_object()) {
        s.error = "the status endpoint returned JSON that is not an object";
        return s;
    }
    auto str = [&](const char* k) {
        const JsonValue* m = v.get(k);
        return m ? m->as_string() : std::string();
    };
    // Range-checked before the cast (an out-of-range double -> integer cast is UB; long is 32-bit
    // on Windows): negative or implausibly large counts stay "unknown" (-1), never wrapped.
    auto num = [&](const char* k, long fallback) {
        const JsonValue* m = v.get(k);
        if (!m || !m->is_number() || m->number < 0 || m->number > 2147483647.0) return fallback;
        return static_cast<long>(m->number);
    };
    s.name = str("name");
    s.level = str("level");
    s.gamemode = str("gamemode");
    s.version = str("version");
    s.world_time = str("worldTime");
    s.protocol = static_cast<int>(num("protocol", -1));
    s.players = static_cast<int>(num("players", -1));
    s.max_players = static_cast<int>(num("maxPlayers", -1));
    s.uptime_seconds = num("uptimeSeconds", -1);
    if (const JsonValue* list = v.get("playerList"); list && list->is_array()) {
        for (const JsonValue& e : list->items) {
            if (e.is_string()) {
                s.player_list.push_back(e.text);
            } else if (const JsonValue* n = e.get("name"); n && n->is_string()) {
                s.player_list.push_back(n->text);
            } else {
                s.player_list_shape_unrecognised = true;
            }
        }
    }
    s.ok = true;
    return s;
}

VitalsReply parse_vitals_reply(int http_status, const std::string& body) {
    VitalsReply r;
    if (http_status == 403) {
        r.outcome = VitalsOutcome::NotLinked;
        return r;
    }
    if (http_status == 429) {
        r.outcome = VitalsOutcome::RateLimited;
        return r;
    }
    if (http_status != 200) {
        r.detail = "the companion answered HTTP " + std::to_string(http_status);
        return r;
    }
    JsonValue v;
    std::string err;
    if (!parse_json(body, v, err) || !v.is_object()) {
        r.detail = "the companion's reply is not a JSON object";
        return r;
    }
    const JsonValue* ver = v.get("v");
    if (!ver || !ver->is_number() || ver->number != 1) {
        r.detail = "unsupported companion protocol version (expected v=1)";
        return r;
    }
    const JsonValue* linked = v.get("linked");
    const JsonValue* in_world = v.get("inWorld");
    if (!linked || !linked->as_bool() || !in_world || !in_world->is_bool()) {
        r.detail = "the companion's reply lacks linked/inWorld";
        return r;
    }
    r.in_world = in_world->boolean;
    if (const JsonValue* dead = v.get("dead"); dead && dead->is_bool()) r.dead = dead->boolean;
    if (!r.in_world) {
        r.outcome = VitalsOutcome::NotInWorld;
        return r;
    }
    const char* keys[] = {"health", "maxHealth", "stamina", "maxStamina"};
    double* dst[] = {&r.health, &r.max_health, &r.stamina, &r.max_stamina};
    for (int i = 0; i < 4; ++i) {
        const JsonValue* m = v.get(keys[i]);
        if (!m || !m->is_number()) {
            r = VitalsReply{};
            r.detail = std::string("the companion's reply has no numeric ") + keys[i];
            return r;
        }
        *dst[i] = m->number;
    }
    r.outcome = VitalsOutcome::Ok;
    return r;
}

}  // namespace kt
