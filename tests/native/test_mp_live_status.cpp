// Opt-in live check against a REAL KcdMp.Server's documented http_status endpoint. Skipped unless
// KT_LIVE_KCDMP_STATUS=host:port is set (e.g. a private local server started for this purpose).
#ifdef _WIN32
#include <cstdlib>
#include <cstdio>
#include <ctime>

#include "data/mp_session.hpp"
#include "data/mp_status.hpp"
#include "net/winhttp_client.hpp"
#include "test.hpp"

TEST(live_kcdmp_status_endpoint_parses_when_requested) {
    const char* target = std::getenv("KT_LIVE_KCDMP_STATUS");
    if (!target || !*target) SKIP("needs KT_LIVE_KCDMP_STATUS (a real KcdMp.Server; scripts/live_companion.sh)");
    std::wstring cmd = L"x.exe -KcdMp_connect ";
    for (const char* p = target; *p; ++p) cmd += static_cast<wchar_t>(*p);
    const auto ep = kt::parse_kcdmp_connect(cmd);
    CHECK(ep.has_value());
    if (!ep) return;
    kt::net::WinHttpClient client;
    const auto resp = client.get(ep->host, ep->port, "/", {}, 3000);
    CHECK(resp.transport_ok);
    const auto s = kt::parse_server_status(resp.status, resp.body);
    CHECK(s.ok);
    CHECK(!s.name.empty());
    CHECK(s.max_players > 0);
    std::printf("  live: name=%s level=%s gamemode=%s version=%s players=%d/%d\n", s.name.c_str(), s.level.c_str(),
                s.gamemode.c_str(), s.version.c_str(), s.players, s.max_players);
}
#endif

#ifdef _WIN32
#include "data/mp_poller.hpp"

namespace {
bool player_at_test_address() { return std::getenv("KT_LIVE_ADDRESS_LINK") || std::getenv("KT_LIVE_SHIPPED_POLICY"); }

// CLIENT-1: the companion is opt-in now - there is no server-address fallback. In the live harness the
// companion runs on the same host as the server (127.0.0.1), so the explicit companion host is the
// server's own host, parsed from KT_LIVE_KCDMP_STATUS=host:port.
kt::MpConfig live_config(const char* target, const char* vport) {
    kt::MpConfig c = kt::parse_mp_config(std::string("companion_port = ") + vport);
    const std::string t = target;
    c.companion_host = t.substr(0, t.rfind(':'));
    return c;
}
}  // namespace

// Opt-in end-to-end: the real MultiplayerPoller + WinHttpClient against a real KcdMp.Server running
// the kt_vitals companion. KT_LIVE_KCDMP_STATUS=host:port and KT_LIVE_KTVITALS_PORT=<port>.
// With no player linked, the companion must refuse with not_linked and the poller must say so.
TEST(live_poller_end_to_end_when_requested) {
    const char* target = std::getenv("KT_LIVE_KCDMP_STATUS");
    const char* vport = std::getenv("KT_LIVE_KTVITALS_PORT");
    if (!target || !*target || !vport || !*vport)
        SKIP("needs KT_LIVE_KCDMP_STATUS and KT_LIVE_KTVITALS_PORT (scripts/live_companion.sh)");
    if (player_at_test_address()) SKIP("this live run has a player at the test's own address");
    std::wstring cmd = L"x.exe -KcdMp_connect ";
    for (const char* p = target; *p; ++p) cmd += static_cast<wchar_t>(*p);
    kt::net::WinHttpClient http;
    kt::MpConfig config = live_config(target, vport);
    kt::MultiplayerPoller poller(http, kt::classify_session(false, cmd), config, "01Z0ZABJPX");
    poller.tick(0.0);
    const auto s = poller.snapshot();
    CHECK(s.session_state == kt::ProbeState::Ok);
    CHECK(s.vitals_state == kt::ProbeState::Failed);
    CHECK(s.vitals.outcome == kt::VitalsOutcome::NotLinked);
    // a reason, and never a chat command to type
    CHECK(!s.vitals_reason.empty() && s.vitals_reason.find("/kt_link") == std::string::npos);
    std::printf("  live e2e: session=%s vitals_reason=%s\n", s.server.gamemode.c_str(), s.vitals_reason.c_str());
}
#endif

#ifdef _WIN32
#include "data/mp_item_grant.hpp"
#include "contracts/companion_link.hpp"

// Opt-in end-to-end against a REAL KcdMp.Server running kt_vitals + kt_grant (grants enabled).
// KT_LIVE_KCDMP_STATUS=host:port and KT_LIVE_KTVITALS_PORT=<port>. No player is linked, so the real
// companion must refuse with not_linked - and the service must say so, and send nothing twice.
TEST(live_item_grant_service_against_a_real_companion_when_requested) {
    const char* target = std::getenv("KT_LIVE_KCDMP_STATUS");
    const char* vport = std::getenv("KT_LIVE_KTVITALS_PORT");
    if (!target || !*target || !vport || !*vport)
        SKIP("needs KT_LIVE_KCDMP_STATUS and KT_LIVE_KTVITALS_PORT (scripts/live_companion.sh)");
    if (player_at_test_address()) SKIP("this live run has a player at the test's own address");
    std::wstring cmd = L"x.exe -KcdMp_connect ";
    for (const char* p = target; *p; ++p) cmd += static_cast<wchar_t>(*p);
    kt::net::WinHttpClient http;
    kt::MpConfig config = live_config(target, vport);
    int n = 0;
    double now = 1000.0;
    kt::MultiplayerItemGrantService svc(http, kt::classify_session(false, cmd), config, "01Z0ZABJPX",
                                        [&n] { return "feedfacefeedface" + std::to_string(1000 + ++n); }, nullptr,
                                        [&now] { return now; });
    svc.tick(now);
    auto v = svc.view();
    CHECK(v.available);
    CHECK(!v.caps.known);
    CHECK(!v.caps_error.empty() && v.caps_error.find("/kt_link") == std::string::npos);
    kt::ItemGrantRequest r;
    r.item_id = "000a72ec-f904-4e06-8c57-2eac8ab6ec73";  // a real base-game class GUID (shieldCuman_06)
    r.item_name = "Cuman shield";
    r.amount = 2;
    CHECK_EQ(svc.submit(r), std::string());
    svc.tick(now += 0.5);
    v = svc.view();
    CHECK(v.current.state == kt::GrantState::Refused);
    CHECK(kt::is_companion_link_refusal(v.current.code));  // no player at the test's address
    CHECK_EQ(v.current.attempts, 1);
    std::printf("  live grant: %s\n", kt::describe_grant_result(v.current).c_str());
}
#endif

#ifdef _WIN32
// The whole chain with a linked player (scripts/live_companion.sh: real server, real companion, virtual
// player). KT_LIVE_LINK_CODE is the code that player linked.
TEST(live_linked_player_vitals_and_confirmed_grant_when_requested) {
    const char* target = std::getenv("KT_LIVE_KCDMP_STATUS");
    const char* vport = std::getenv("KT_LIVE_KTVITALS_PORT");
    const char* code = std::getenv("KT_LIVE_LINK_CODE");
    if (!target || !*target || !vport || !*vport || !code || !*code)
        SKIP("needs KT_LIVE_LINK_CODE (scripts/live_companion.sh ... code)");
    std::wstring cmd = L"x.exe -KcdMp_name KtTester -KcdMp_connect ";
    for (const char* p = target; *p; ++p) cmd += static_cast<wchar_t>(*p);
    const kt::SessionInfo session = kt::classify_session(false, cmd);
    const kt::MpConfig config = live_config(target, vport);
    kt::net::WinHttpClient http;

    kt::MultiplayerPoller poller(http, session, config, code);
    poller.want_inventory();
    poller.tick(0.0);
    auto s = poller.snapshot();
    CHECK(s.vitals_state == kt::ProbeState::Ok);

    double now = 1000.0;
    int n = 0;
    const std::string run = std::to_string(static_cast<unsigned long long>(std::time(nullptr)));
    kt::MultiplayerItemGrantService svc(http, session, config, code,
                                        [&] { return "feedface" + run + std::to_string(1000 + ++n); }, nullptr,
                                        [&now] { return now; });
    svc.tick(now);
    CHECK(svc.view().caps.known);
    kt::ItemGrantRequest r;
    r.item_id = "000a72ec-f904-4e06-8c57-2eac8ab6ec73";
    r.item_name = "Cuman shield";
    r.amount = 2;
    CHECK_EQ(svc.submit(r), std::string());
    svc.tick(now += 0.5);
    auto v = svc.view();
    CHECK(v.current.state == kt::GrantState::Granted);
    CHECK(v.current.confirmed);
    CHECK_EQ(v.current.after - v.current.before, 2);
    std::printf("  live linked grant: %s (server records %d -> %d)\n", kt::describe_grant_result(v.current).c_str(),
                v.current.before, v.current.after);

    r.item_id = "ffffffff-0000-4000-8000-00000000dead";  // accepted by the server, never recorded
    CHECK_EQ(svc.submit(r), std::string());
    svc.tick(now += 0.5);
    v = svc.view();
    CHECK(v.current.state == kt::GrantState::GrantedUnconfirmed);
    std::printf("  live unrecorded give: %s\n", kt::describe_grant_result(v.current).c_str());
}
#endif

#ifdef _WIN32
// D14, the user's success path (scripts/live_companion.sh ... address): real server, real companion with
// the shipped grant policy (enabled, who = "everyone", allow_address_link), one virtual NON-admin player
// who typed no chat command and connects from 127.0.0.1 - the address this test's trainer asks from. The
// companion must link by address, allow the grant, give it to THAT player's character and confirm it from
// the inventory records. Real: the server process, its Lua/NLua, sockets (peer address), JSON, timers, the
// whole trainer HTTP stack. Stand-ins (live_gamemode.lua): the player, GetPlayerIP, GetPlayerInventory and
// GivePlayerItem - so this does NOT prove a real client's IP matching or a real inventory.
TEST(live_address_linked_ordinary_player_grant_when_requested) {
    const char* target = std::getenv("KT_LIVE_KCDMP_STATUS");
    const char* vport = std::getenv("KT_LIVE_KTVITALS_PORT");
    if (!target || !*target || !vport || !*vport || !std::getenv("KT_LIVE_ADDRESS_LINK"))
        SKIP("needs KT_LIVE_ADDRESS_LINK (scripts/live_companion.sh ... address)");
    std::wstring cmd = L"x.exe -KcdMp_name KtTester -KcdMp_connect ";
    for (const char* p = target; *p; ++p) cmd += static_cast<wchar_t>(*p);
    const kt::SessionInfo session = kt::classify_session(false, cmd);
    const kt::MpConfig config = live_config(target, vport);
    kt::net::WinHttpClient http;
    const char* code = "01Z0ZABJPX";  // the trainer's own per-run code; nobody types it anywhere

    kt::MultiplayerPoller poller(http, session, config, code);
    poller.tick(0.0);
    CHECK(poller.snapshot().vitals_state == kt::ProbeState::Ok);  // linked with no /kt_link

    double now = 1000.0;
    int n = 0;
    const std::string run = std::to_string(static_cast<unsigned long long>(std::time(nullptr)));
    kt::MultiplayerItemGrantService svc(http, session, config, code,
                                        [&] { return "beef" + run + std::to_string(1000 + ++n); }, nullptr,
                                        [&now] { return now; });
    svc.tick(now);
    auto v = svc.view();
    CHECK(v.caps.known && v.caps.enabled);
    CHECK(!v.caps.admin && v.caps.who == "everyone");
    CHECK_EQ(v.caps.link, std::string("address"));
    kt::ItemGrantRequest r;
    r.item_id = "000a72ec-f904-4e06-8c57-2eac8ab6ec73";
    r.item_name = "Cuman shield";
    r.amount = 3;
    CHECK_EQ(svc.submit(r), std::string());
    svc.tick(now += 0.5);
    v = svc.view();
    CHECK(v.current.state == kt::GrantState::Granted);
    CHECK(v.current.confirmed);
    CHECK_EQ(v.current.after - v.current.before, 3);
    CHECK_EQ(v.current.character, std::string("KtTester"));
    CHECK(!v.current.character_mismatch);
    std::printf("  live address grant (no /kt_link, not admin): %s (records %d -> %d, character %s)\n",
                kt::describe_grant_result(v.current).c_str(), v.current.before, v.current.after,
                v.current.character.c_str());
}
#endif

#ifdef _WIN32
// C-01 (scripts/live_companion.sh ... shipped <items.json>): the operator's package as it ships - kt_settings.lua
// unchanged but for port and bind - and the game's item catalogue, on a real server. The other live modes switch the
// catalogue check and the category rules off. Real: the server, its GetItemInfo, the policy, the transport. Stand-ins
// (live_gamemode.lua): the player, their inventory records and GivePlayerItem.
TEST(live_shipped_policy_and_catalogue_when_requested) {
    const char* target = std::getenv("KT_LIVE_KCDMP_STATUS");
    const char* vport = std::getenv("KT_LIVE_KTVITALS_PORT");
    if (!target || !*target || !vport || !*vport || !std::getenv("KT_LIVE_SHIPPED_POLICY"))
        SKIP("needs KT_LIVE_SHIPPED_POLICY (scripts/live_companion.sh ... shipped <items.json>)");
    kt::net::WinHttpClient http;
    kt::ServerGrantAdapter companion(http, "01Z0ZABJPX", 5000);
    companion.set_target("127.0.0.1", static_cast<std::uint16_t>(std::atoi(vport)));

    const auto caps_reply = companion.fetch_capabilities();
    CHECK(caps_reply.transport_ok);
    std::string why;
    const kt::GrantCapabilities caps = kt::parse_capabilities(caps_reply.status, caps_reply.body, why);
    CHECK(caps.known && caps.enabled);
    CHECK_EQ(caps.who, std::string("everyone"));
    CHECK_EQ(caps.max_amount, 100);

    const std::string run = std::to_string(static_cast<unsigned long long>(std::time(nullptr)));
    int n = 0;
    const auto ask = [&](const char* item, int amount) {
        kt::ItemGrantRequest r;
        r.request_id = "c0de" + run + std::to_string(1000 + ++n);
        r.item_id = item;
        r.amount = amount;
        const kt::GrantResult g = kt::interpret_grant_reply(companion.send_grant(r), r);
        std::printf("  live shipped: %s x%d -> %s %d->%d\n", item, amount, g.code.empty() ? "granted" : g.code.c_str(),
                    g.before, g.after);
        return g;
    };
    const char* jasper = "e0db7ff2-cde0-455f-9af8-ce4f39055196";
    const auto granted = ask(jasper, 5);
    CHECK(granted.state == kt::GrantState::Granted);
    CHECK(granted.confirmed);
    CHECK_EQ(granted.after - granted.before, 5);

    const auto money = ask("5ef63059-322e-4e1b-abe8-926e100c770e", 1);  // Groschen, category Money
    CHECK(money.state == kt::GrantState::Refused);
    CHECK_EQ(money.code, std::string("category_denied"));
    const auto unknown = ask("0b10c7fd-5a1b-4a0f-8f0c-5c9d1a9d6e01", 1);  // well-formed, not an item of the game
    CHECK(unknown.state == kt::GrantState::Refused);
    CHECK_EQ(unknown.code, std::string("unknown_item"));
    const auto too_many = ask(jasper, 101);
    CHECK(too_many.state == kt::GrantState::Refused);
    CHECK_EQ(too_many.code, std::string("bad_amount"));

    const auto after = ask(jasper, 1);  // the refusals above changed nothing
    CHECK_EQ(after.before, granted.after);
}
#endif
