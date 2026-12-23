#include "data/mp_inventory.hpp"

#include <algorithm>

#include "core/json.hpp"

namespace kt {
namespace {

bool read_int(const net::JsonValue& v, int lo, int hi, int& out) {
    if (!v.is_number() || !(v.number >= lo && v.number <= hi)) return false;
    out = static_cast<int>(v.number);
    return true;
}

bool read_entry(const net::JsonValue& row, InventoryEntry& e) {
    if (!row.is_array() || row.items.size() < 5 || !row.items[0].is_string() || row.items[0].text.empty()) return false;
    e.item = row.items[0].text;
    int worn = 0;
    if (!read_int(row.items[1], 1, 2147483647, e.amount) || !read_int(row.items[2], -1, 100, e.condition) ||
        !read_int(row.items[3], 0, 4, e.quality) || !read_int(row.items[4], 0, 1, worn))
        return false;
    e.worn = worn == 1;
    if (row.items.size() > 5) e.name = row.items[5].as_string();
    return true;
}

}  // namespace

InventoryReply parse_inventory_reply(int http_status, const std::string& body) {
    InventoryReply r;
    const auto bad = [&r](std::string why) {
        r.inventory = {};
        r.detail = std::move(why);
        return r;
    };
    switch (http_status) {
        case 200: break;
        case 403: r.outcome = InventoryOutcome::NotLinked; return r;
        case 404:
        case 503: r.outcome = InventoryOutcome::NotSupported; return r;
        case 429: r.outcome = InventoryOutcome::RateLimited; return r;
        default: return bad("the companion answered HTTP " + std::to_string(http_status));
    }
    net::JsonValue v;
    std::string err;
    if (!net::parse_json(body, v, err) || !v.is_object()) return bad("the companion's reply is not a JSON object");
    const net::JsonValue* ver = v.get("v");
    if (!ver || !ver->is_number() || ver->number != 1) return bad("unsupported companion protocol version (expected v=1)");
    const net::JsonValue* in_world = v.get("inWorld");
    if (!in_world || !in_world->is_bool()) return bad("the companion's reply lacks inWorld");
    if (!in_world->boolean) {
        r.outcome = InventoryOutcome::NotInWorld;
        return r;
    }
    const net::JsonValue* items = v.get("items");
    // Lua has one table type: an empty list may be encoded as {}
    if (!items || !(items->is_array() || (items->is_object() && items->members.empty())))
        return bad("the companion's reply has no item list");
    for (const auto& row : items->items) {
        InventoryEntry e;
        if (!read_entry(row, e)) return bad("the companion's reply has a malformed item");
        r.inventory.entries.push_back(std::move(e));
    }
    int total = 0;
    if (const net::JsonValue* t = v.get("total")) read_int(*t, 0, 2147483647, total);
    r.inventory.total = std::max(static_cast<std::size_t>(total), r.inventory.entries.size());
    r.outcome = InventoryOutcome::Ok;
    return r;
}

}  // namespace kt
