// The linked player's own inventory in KCD:MP (kt_vitals GET /kt/v1/inventory): reply parser, polling,
// the rows the UI shows, and the list of MP functions with their current availability.
#include "test.hpp"

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "data/mp_inventory.hpp"
#include "data/mp_poller.hpp"
#include "render/inventory_view.hpp"
#include "render/mp_panel_model.hpp"

using namespace kt;

namespace {

const char* kSword = "11111111-aaaa-4aaa-8aaa-000000000001";
const char* kApple = "22222222-bbbb-4bbb-8bbb-000000000002";

std::string reply(const std::string& items, int total) {
    return R"({"v":1,"linked":true,"inWorld":true,"total":)" + std::to_string(total) + R"(,"items":)" + items + "}";
}

const char* kVitalsOk =
    R"({"v":1,"linked":true,"inWorld":true,"dead":false,"health":80,"maxHealth":100,"stamina":50,"maxStamina":100})";

class FakeHttp final : public net::IHttpClient {
public:
    net::HttpResponse get(const std::string&, std::uint16_t, const std::string& path, const std::vector<net::HttpHeader>& headers,
                          int) override {
        ++calls[path];
        if (!headers.empty()) last_header = headers[0];
        if (on_get) on_get(path);
        const auto it = replies.find(path);
        return it == replies.end() ? net::HttpResponse{false, 0, "", "offline"} : it->second;
    }
    std::map<std::string, int> calls;
    std::map<std::string, net::HttpResponse> replies;
    net::HttpHeader last_header;
    std::function<void(const std::string&)> on_get;
};

const std::string kInv = "/kt/v1/inventory";
const std::string kVit = "/kt/v1/vitals";

SessionInfo mp_session() { return classify_session(true, L"x.exe -KcdMp_connect 203.0.113.7:7777 -KcdMp_name Henry"); }
// CLIENT-1: the companion is opt-in; an explicit host is what "configured" means (no server-address fallback).
MpConfig companion() {
    MpConfig c;
    c.companion_host = "203.0.113.7";
    c.companion_port = 27880;
    return c;
}

const render::MpFunction* find(const std::vector<render::MpFunction>& v, const std::string& name) {
    for (const auto& f : v)
        if (f.name == name) return &f;
    return nullptr;
}

}  // namespace

TEST(mp_inventory_reply_lists_the_entries) {
    const auto r = parse_inventory_reply(
        200, reply(std::string(R"([[")") + kSword + R"(",1,73,3,1],[")" + kApple + R"(",12,-1,0,0,"Złote jabłko"]])", 2));
    CHECK(r.outcome == InventoryOutcome::Ok);
    CHECK_EQ(r.inventory.entries.size(), std::size_t(2));
    CHECK_EQ(r.inventory.entries[0].item, std::string(kSword));
    CHECK_EQ(r.inventory.entries[0].amount, 1);
    CHECK_EQ(r.inventory.entries[0].condition, 73);
    CHECK_EQ(r.inventory.entries[0].quality, 3);
    CHECK(r.inventory.entries[0].worn);
    CHECK_EQ(r.inventory.entries[1].amount, 12);
    CHECK_EQ(r.inventory.entries[1].condition, -1);
    CHECK(!r.inventory.entries[1].worn);
    CHECK_EQ(r.inventory.entries[1].name, std::string("Złote jabłko"));
    CHECK_EQ(r.inventory.total, std::size_t(2));
}

TEST(mp_inventory_reply_empty_table_may_arrive_as_an_object) {
    // Lua has one table type: an encoder may write an empty list as {}.
    CHECK(parse_inventory_reply(200, reply("[]", 0)).outcome == InventoryOutcome::Ok);
    CHECK(parse_inventory_reply(200, reply("{}", 0)).outcome == InventoryOutcome::Ok);
    CHECK(parse_inventory_reply(200, reply(R"({"a":1})", 0)).outcome == InventoryOutcome::ProtocolError);
}

TEST(mp_inventory_reply_refusals_and_malformed_documents) {
    CHECK(parse_inventory_reply(403, R"({"v":1,"error":"not_linked"})").outcome == InventoryOutcome::NotLinked);
    CHECK(parse_inventory_reply(429, "{}").outcome == InventoryOutcome::RateLimited);
    CHECK(parse_inventory_reply(404, "{}").outcome == InventoryOutcome::NotSupported);  // companion older than 2.2
    CHECK(parse_inventory_reply(503, "{}").outcome == InventoryOutcome::NotSupported);  // the server lacks the API
    CHECK(parse_inventory_reply(200, R"({"v":1,"linked":true,"inWorld":false})").outcome == InventoryOutcome::NotInWorld);
    for (const char* bad : {"", "[]", R"({"v":2,"linked":true,"inWorld":true,"total":0,"items":[]})",
                            R"({"v":1,"linked":true,"inWorld":true,"total":0})",
                            R"({"v":1,"linked":true,"inWorld":true,"total":1,"items":[["x"]]})",
                            R"({"v":1,"linked":true,"inWorld":true,"total":1,"items":[[5,1,1,1,1]]})",
                            R"({"v":1,"linked":true,"inWorld":true,"total":1,"items":[["x",1e99,1,1,1]]})"}) {
        const auto r = parse_inventory_reply(200, bad);
        CHECK(r.outcome == InventoryOutcome::ProtocolError);
        CHECK(!r.detail.empty());
        CHECK(r.inventory.entries.empty());
    }
}

TEST(mp_poller_reads_the_inventory_only_while_it_is_looked_at_and_linked) {
    FakeHttp http;
    http.replies[kVit] = {true, 200, kVitalsOk, ""};
    http.replies[kInv] = {true, 200, reply(std::string(R"([[")") + kApple + R"(",3,100,0,0]])", 1), ""};
    MultiplayerPoller p(http, mp_session(), companion(), "01Z0ZABJPX");
    p.tick(0);
    CHECK_EQ(http.calls[kInv], 0);  // nobody looks
    p.want_inventory();
    p.tick(0.1);
    CHECK_EQ(http.calls[kInv], 1);
    CHECK_EQ(http.last_header.name, std::string("X-KT-Link"));
    auto s = p.snapshot();
    CHECK(s.inventory_state == ProbeState::Ok);
    CHECK_EQ(s.inventory->entries.size(), std::size_t(1));
    p.want_inventory();
    p.tick(1.1);  // looked at, but not due yet
    CHECK_EQ(http.calls[kInv], 1);
    p.want_inventory();
    p.tick(6);
    CHECK_EQ(http.calls[kInv], 2);
    p.tick(20);  // the tab was closed
    CHECK_EQ(http.calls[kInv], 2);
    http.replies[kVit] = {true, 403, R"({"v":1,"error":"not_linked"})", ""};
    p.want_inventory();
    p.tick(30);
    CHECK_EQ(http.calls[kInv], 2);  // no link: only the vitals probe asks
    s = p.snapshot();
    CHECK(s.inventory_state == ProbeState::Failed);
    CHECK(s.inventory_reason.find("/kt_link") == std::string::npos);  // no chat step
    CHECK(s.inventory_reason.find("nie powiązał") != std::string::npos);
    CHECK(!s.inventory);  // never a stale list
}

TEST(mp_poller_says_when_the_companion_is_too_old_for_the_inventory) {
    FakeHttp http;
    http.replies[kVit] = {true, 200, kVitalsOk, ""};
    http.replies[kInv] = {true, 404, R"({"v":1,"error":"not_found"})", ""};
    MultiplayerPoller p(http, mp_session(), companion(), "01Z0ZABJPX");
    p.want_inventory();
    p.tick(0);
    const auto s = p.snapshot();
    CHECK(s.inventory_state == ProbeState::Failed);
    CHECK(s.inventory_reason.find("2.2.0") != std::string::npos);
    p.want_inventory();
    p.tick(6);
    CHECK_EQ(http.calls[kInv], 1);  // an old companion is not asked every 5 s
}

TEST(mp_poller_drops_an_inventory_from_a_companion_that_was_replaced_meanwhile) {
    FakeHttp http;
    http.replies[kVit] = {true, 200, kVitalsOk, ""};
    http.replies[kInv] = {true, 200, reply("[]", 0), ""};
    MultiplayerPoller p(http, mp_session(), companion(), "01Z0ZABJPX");
    http.on_get = [&](const std::string& path) {
        if (path != kInv) return;
        MpConfig other = companion();
        other.companion_port = 5000;
        p.set_companion(other);
    };
    p.want_inventory();
    p.tick(0);
    CHECK(p.snapshot().inventory_state == ProbeState::Pending);
    CHECK(!p.snapshot().inventory);
}

TEST(inventory_view_names_sorts_and_filters) {
    const items::LocalizationTable en{{"ui_s", "Hunting sword"}, {"ui_a", "Apple"}};
    const items::LocalizationTable pl{{"ui_s", "Miecz myśliwski"}, {"ui_a", "Jabłko"}};
    const std::string xml = std::string("<ItemClasses><MeleeWeapon Id=\"") + kSword +
                            "\" Name=\"sword\" UIName=\"ui_s\"/><Food Id=\"" + kApple + "\" Name=\"apple\" UIName=\"ui_a\"/></ItemClasses>";
    const auto db = items::build_item_database({{"item.xml", xml}}, items::ItemTypeTables{}, &en, &pl);
    OwnInventory inv;
    inv.entries = {{"99999999-0000-4000-8000-000000000009", 2, 100, 0, false, ""},
                   {"22222222-BBBB-4BBB-8BBB-000000000002", 5, 40, 0, false, ""},  // GUID case must not matter
                   {kSword, 1, 90, 2, true, ""},
                   {kApple, 1, 100, 0, false, "Złote jabłko"}};
    auto v = items::build_inventory_view(inv, &db, items::Language::Polish, "");
    CHECK_EQ(v.size(), std::size_t(4));
    CHECK_EQ(v[0].name, std::string("Miecz myśliwski"));  // worn first
    CHECK_EQ(v[1].name, inv.entries[0].item);              // unknown to the catalogue: its id, not hidden
    CHECK(v[1].record == nullptr);
    CHECK_EQ(v[2].name, std::string("Jabłko"));
    CHECK(v[2].record != nullptr);
    CHECK_EQ(v[3].name, std::string("Złote jabłko"));  // the server's own name for a tagged item
    CHECK_EQ(items::build_inventory_view(inv, &db, items::Language::Polish, "JABŁ").size(), std::size_t(2));
    CHECK_EQ(items::build_inventory_view(inv, &db, items::Language::English, "hunting").size(), std::size_t(1));
    CHECK_EQ(items::build_inventory_view(inv, nullptr, items::Language::Polish, "").size(), std::size_t(4));
}

TEST(mp_functions_report_what_works_on_this_server) {
    MultiplayerState s;
    s.is_multiplayer = true;
    s.session_state = ProbeState::Ok;
    s.vitals_state = ProbeState::Ok;
    s.inventory_state = ProbeState::Failed;
    s.inventory_reason = "za stary companion";
    GrantServiceView g;
    g.available = true;
    g.caps.known = true;
    g.caps.enabled = true;
    g.caps.who = "admins";
    g.caps.admin = true;
    items::RepoStatus catalog;
    catalog.state = items::RepoState::Ready;
    using A = render::Availability;
    auto f = render::build_mp_functions(s, g, catalog);
    CHECK(find(f, "Status serwera")->state == A::Works);
    CHECK(find(f, "Twoja postać")->state == A::Works);
    CHECK(find(f, "Mój ekwipunek")->state == A::Unavailable);
    CHECK_EQ(find(f, "Mój ekwipunek")->reason, std::string("za stary companion"));  // for the Status page only
    CHECK(find(f, "Mój ekwipunek")->note.empty());                                   // UI-1: no reason on the function's page
    CHECK(find(f, "Katalog przedmiotów")->state == A::Works);
    CHECK(find(f, "Dodawanie przedmiotów")->state == A::Works);
    CHECK(find(f, "Pole widzenia kamery")->state == A::Unavailable);

    // D14: an ordinary player, linked by address, on a server that allows it - works, and says how
    g.caps.who = "everyone";
    g.caps.admin = false;
    g.caps.link = "address";
    f = render::build_mp_functions(s, g, catalog);
    CHECK(find(f, "Dodawanie przedmiotów")->state == A::Works);
    CHECK(find(f, "Dodawanie przedmiotów")->note.find("adresie IP") != std::string::npos);
    g.caps.who = "admins";
    g.caps.link.clear();

    g.caps.admin = false;
    f = render::build_mp_functions(s, g, catalog);
    CHECK(find(f, "Dodawanie przedmiotów")->state == A::Unavailable);
    CHECK(find(f, "Dodawanie przedmiotów")->reason.find("administrator") != std::string::npos);
    CHECK(find(f, "Dodawanie przedmiotów")->note.empty());
    g.caps.enabled = false;
    g.caps.message = "wyłączone";
    f = render::build_mp_functions(s, g, catalog);
    CHECK(find(f, "Dodawanie przedmiotów")->reason.find("wyłączone") != std::string::npos);
    g.caps = {};
    f = render::build_mp_functions(s, g, catalog);
    CHECK(find(f, "Dodawanie przedmiotów")->state == A::Checking);
    g.caps_error = "timeout";
    f = render::build_mp_functions(s, g, catalog);
    CHECK(find(f, "Dodawanie przedmiotów")->state == A::Unavailable);
    CHECK_EQ(find(f, "Dodawanie przedmiotów")->reason, std::string("timeout"));

    CHECK(render::build_mp_functions(MultiplayerState{}, g, catalog).empty());  // Single Player
}
