#include "test.hpp"

#include <algorithm>
#include <deque>
#include <string>
#include <vector>

#include "data/mp_data_source.hpp"
#include "data/mp_poller.hpp"
#include "net/http_client.hpp"

using kt::MpConfig;
using kt::MultiplayerPoller;
using kt::ProbeState;

namespace {

struct Request {
    std::string host;
    unsigned port;
    std::string path;
    std::vector<kt::net::HttpHeader> headers;
};

// Integration fake for kt::net::IHttpClient: answers queued responses per path, records every request.
class FakeHttp final : public kt::net::IHttpClient {
public:
    kt::net::HttpResponse get(const std::string& host, std::uint16_t port, const std::string& path,
                              const std::vector<kt::net::HttpHeader>& headers, int) override {
        requests.push_back({host, port, path, headers});
        auto& q = path == "/" ? status_replies : vitals_replies;
        if (q.empty()) return kt::net::HttpResponse{false, 0, "", "no reply queued"};
        auto r = q.front();
        if (q.size() > 1) q.pop_front();
        return r;
    }
    std::vector<Request> requests;
    std::deque<kt::net::HttpResponse> status_replies;
    std::deque<kt::net::HttpResponse> vitals_replies;
};

kt::net::HttpResponse ok(const std::string& body) { return {true, 200, body, ""}; }

const char* kStatus = R"({"name":"srv","level":"klaster","gamemode":"freeroam","version":"0.53.0","players":2,)"
                      R"("maxPlayers":32,"uptimeSeconds":60,"worldTime":"08:00","playerList":["Ann","Henry"]})";
const char* kVitals =
    R"({"v":1,"linked":true,"inWorld":true,"dead":false,"health":80,"maxHealth":100,"stamina":50,"maxStamina":100})";

kt::SessionInfo mp_session(const wchar_t* cmd = L"x.exe -KcdMp_connect 203.0.113.7:7777 -KcdMp_name Henry") {
    return kt::classify_session(true, cmd);
}

MpConfig config_with_companion() {
    MpConfig c;
    c.companion_port = 27880;
    return c;
}

}  // namespace

TEST(mp_poller_single_player_session_makes_no_requests) {
    FakeHttp http;
    MultiplayerPoller poller(http, kt::classify_session(false, L"KingdomCome.exe"), config_with_companion(), "01Z0ZABJPX");
    poller.tick(0.0);
    poller.tick(100.0);
    CHECK(http.requests.empty());
    CHECK(!poller.snapshot().is_multiplayer);
}

TEST(mp_poller_first_tick_queries_status_and_companion) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    http.vitals_replies.push_back(ok(kVitals));
    MultiplayerPoller poller(http, mp_session(), config_with_companion(), "01Z0ZABJPX");
    poller.tick(0.0);
    CHECK_EQ(http.requests.size(), static_cast<std::size_t>(2));
    CHECK_EQ(http.requests[0].host, std::string("203.0.113.7"));
    CHECK_EQ(http.requests[0].port, 7777u);
    CHECK_EQ(http.requests[0].path, std::string("/"));
    CHECK_EQ(http.requests[1].port, 27880u);
    CHECK_EQ(http.requests[1].path, std::string("/kt/v1/vitals"));
    CHECK_EQ(http.requests[1].headers.size(), static_cast<std::size_t>(1));
    CHECK_EQ(http.requests[1].headers[0].name, std::string("X-KT-Link"));
    CHECK_EQ(http.requests[1].headers[0].value, std::string("01Z0ZABJPX"));
    const auto s = poller.snapshot();
    CHECK(s.is_multiplayer);
    CHECK(s.session_state == ProbeState::Ok);
    CHECK_EQ(s.server.name, std::string("srv"));
    CHECK_EQ(s.self_listed, 1);
    CHECK(s.vitals_state == ProbeState::Ok);
    CHECK_EQ(s.vitals.health, 80.0);
}

TEST(mp_poller_respects_intervals) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    http.vitals_replies.push_back(ok(kVitals));
    MpConfig c = config_with_companion();
    c.status_interval_seconds = 10.0;
    c.vitals_interval_seconds = 1.0;
    MultiplayerPoller poller(http, mp_session(), c, "01Z0ZABJPX");
    poller.tick(0.0);   // status + vitals
    poller.tick(0.5);   // nothing due
    poller.tick(1.0);   // vitals
    poller.tick(10.0);  // status + vitals
    std::size_t status_calls = 0, vitals_calls = 0;
    for (const auto& r : http.requests) (r.path == "/" ? status_calls : vitals_calls)++;
    CHECK_EQ(status_calls, static_cast<std::size_t>(2));
    CHECK_EQ(vitals_calls, static_cast<std::size_t>(3));
}

TEST(mp_poller_status_failures_are_reported_with_reason) {
    FakeHttp http;
    http.status_replies.push_back({true, 503, "", ""});
    MultiplayerPoller poller(http, mp_session(), MpConfig{}, "01Z0ZABJPX");
    poller.tick(0.0);
    auto s = poller.snapshot();
    CHECK(s.session_state == ProbeState::Failed);
    CHECK(s.session_reason.find("503") != std::string::npos);

    FakeHttp down;
    down.status_replies.push_back({false, 0, "", "connection refused (12029)"});
    MultiplayerPoller p2(down, mp_session(), MpConfig{}, "01Z0ZABJPX");
    p2.tick(0.0);
    s = p2.snapshot();
    CHECK(s.session_state == ProbeState::Failed);
    CHECK(s.session_reason.find("12029") != std::string::npos);
    CHECK(s.session_reason.find("http_status") != std::string::npos);
    CHECK(s.session_reason.find("203.0.113.7") == std::string::npos);  // no server address in reasons/logs
}

TEST(mp_poller_self_listed_states) {
    FakeHttp http;
    http.status_replies.push_back(ok(R"({"name":"s","players":1,"playerList":["Ann"]})"));
    MultiplayerPoller poller(http, mp_session(), MpConfig{}, "01Z0ZABJPX");
    poller.tick(0.0);
    CHECK_EQ(poller.snapshot().self_listed, 0);

    FakeHttp hidden;  // players > 0 but no names published: unknown, not "no"
    hidden.status_replies.push_back(ok(R"({"name":"s","players":3,"playerList":[]})"));
    MultiplayerPoller p2(hidden, mp_session(), MpConfig{}, "01Z0ZABJPX");
    p2.tick(0.0);
    CHECK_EQ(p2.snapshot().self_listed, -1);

    FakeHttp no_name;
    no_name.status_replies.push_back(ok(kStatus));
    MultiplayerPoller p3(no_name, mp_session(L"x.exe -KcdMp_connect h:7777"), MpConfig{}, "01Z0ZABJPX");
    p3.tick(0.0);
    CHECK_EQ(p3.snapshot().self_listed, -1);
}

TEST(mp_poller_no_companion_port_means_not_configured_and_no_request) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    MultiplayerPoller poller(http, mp_session(), MpConfig{}, "01Z0ZABJPX");
    poller.tick(0.0);
    CHECK_EQ(http.requests.size(), static_cast<std::size_t>(1));
    const auto s = poller.snapshot();
    CHECK(s.vitals_state == ProbeState::NotConfigured);
    CHECK(s.vitals_reason.find("port companiona") != std::string::npos);
}

TEST(mp_poller_unknown_endpoint_is_not_configured) {
    FakeHttp http;
    MultiplayerPoller poller(http, kt::classify_session(true, L"KingdomCome.exe"), config_with_companion(), "01Z0ZABJPX");
    poller.tick(0.0);
    CHECK(http.requests.empty());
    const auto s = poller.snapshot();
    CHECK(s.session_state == ProbeState::NotConfigured);
    CHECK(s.vitals_state == ProbeState::NotConfigured);
}

TEST(mp_poller_explicit_companion_host_is_used) {
    FakeHttp http;
    http.vitals_replies.push_back(ok(kVitals));
    MpConfig c = config_with_companion();
    c.companion_host = "198.51.100.2";
    MultiplayerPoller poller(http, kt::classify_session(true, L"KingdomCome.exe"), c, "01Z0ZABJPX");
    poller.tick(0.0);
    CHECK_EQ(http.requests.size(), static_cast<std::size_t>(1));
    CHECK_EQ(http.requests[0].host, std::string("198.51.100.2"));
}

TEST(mp_poller_vitals_refusals_and_no_last_known_good) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    http.vitals_replies.push_back(ok(kVitals));
    http.vitals_replies.push_back({true, 403, R"({"v":1,"error":"not_linked"})", ""});
    MultiplayerPoller poller(http, mp_session(), config_with_companion(), "01Z0ZABJPX");
    poller.tick(0.0);
    CHECK(poller.snapshot().vitals_state == ProbeState::Ok);
    poller.tick(1.0);
    const auto s = poller.snapshot();
    CHECK(s.vitals_state == ProbeState::Failed);
    CHECK(s.vitals_reason.find("nie powiązał") != std::string::npos);
    CHECK(s.vitals_reason.find("/kt_link") == std::string::npos);    // no chat step
    CHECK(s.vitals_reason.find("01Z0ZABJPX") == std::string::npos);  // review M6: the code stays out of reasons/logs
    CHECK_EQ(s.vitals.health, 0.0);  // the earlier 80 is not kept as a stale value
}

// The automatic link's refusals each say why the feature is unavailable; none asks for a chat command.
TEST(mp_poller_automatic_link_refusals_have_their_own_reasons) {
    const std::pair<const char*, const char*> cases[] = {
        {"no_player_at_address", "adresu IP"},
        {"ambiguous_address", "kilku graczy"},
        {"linked_elsewhere", "innym trenerem"},
    };
    for (const auto& [code, words] : cases) {
        FakeHttp http;
        http.status_replies.push_back(ok(kStatus));
        http.vitals_replies.push_back({true, 403, std::string(R"({"v":1,"error":")") + code + R"("})", ""});
        MultiplayerPoller poller(http, mp_session(), config_with_companion(), "01Z0ZABJPX");
        poller.tick(0.0);
        const auto s = poller.snapshot();
        CHECK(s.vitals_state == ProbeState::Failed);
        CHECK(s.vitals.outcome == kt::VitalsOutcome::NotLinked);
        CHECK(s.vitals_reason.find(words) != std::string::npos);
        CHECK(s.vitals_reason.find("niedostępna") != std::string::npos);
        CHECK(s.vitals_reason.find("/kt_link") == std::string::npos);
        CHECK(s.inventory_reason == s.vitals_reason);
    }
}

// A-01: linked_elsewhere clears by itself once the earlier link expires (kt_vitals 2.4.1) - the reason
// must not claim it lasts until the player rejoins, and the poller keeps asking, so the new code links then.
TEST(mp_poller_linked_elsewhere_clears_after_the_earlier_link_expires) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    http.vitals_replies.push_back({true, 403, R"({"v":1,"error":"linked_elsewhere"})", ""});
    http.vitals_replies.push_back({true, 200, kVitals, ""});
    MultiplayerPoller poller(http, mp_session(), config_with_companion(), "01Z0ZABJPX");
    poller.tick(0.0);
    auto s = poller.snapshot();
    CHECK(s.vitals_state == ProbeState::Failed);
    CHECK(s.vitals_reason.find("wygaśnięcia") != std::string::npos);
    CHECK(s.vitals_reason.find("link_ttl_minutes") != std::string::npos);
    poller.tick(1000.0);
    s = poller.snapshot();
    CHECK(s.vitals_state == ProbeState::Ok);
}

TEST(mp_poller_vitals_transport_failure_backs_off) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    http.vitals_replies.push_back({false, 0, "", "timed out (12002)"});
    MultiplayerPoller poller(http, mp_session(), config_with_companion(), "01Z0ZABJPX");
    poller.tick(0.0);
    const auto s = poller.snapshot();
    CHECK(s.vitals_state == ProbeState::Failed);
    CHECK(s.vitals_reason.find("nie odpowiada") != std::string::npos);
    const auto before = http.requests.size();
    poller.tick(1.0);
    poller.tick(2.0);
    CHECK_EQ(http.requests.size(), before);  // backed off (5 s) instead of hammering every second
    poller.tick(5.0);
    CHECK_EQ(http.requests.size(), before + 1);
}

TEST(mp_poller_logs_only_state_changes) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    http.vitals_replies.push_back(ok(kVitals));
    std::vector<std::string> lines;
    MultiplayerPoller poller(http, mp_session(), config_with_companion(), "01Z0ZABJPX",
                             [&](const std::string& l) { lines.push_back(l); });
    for (int i = 0; i < 30; ++i) poller.tick(static_cast<double>(i));
    CHECK_EQ(lines.size(), static_cast<std::size_t>(2));  // one per channel, not one per poll
    for (const auto& l : lines) {
        CHECK(l.find("203.0.113.7") == std::string::npos);
        CHECK(l.find("Henry") == std::string::npos);
    }
}

TEST(mp_data_source_reports_vitals_as_player_state) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    http.vitals_replies.push_back(ok(kVitals));
    MultiplayerPoller poller(http, mp_session(), config_with_companion(), "01Z0ZABJPX");
    kt::MultiplayerDataSource src(&poller);
    CHECK(!src.get_player_state().available);  // not polled yet
    poller.tick(0.0);
    const auto ps = src.get_player_state();
    CHECK(ps.available);
    CHECK_EQ(ps.health, 80.0);
    CHECK_EQ(ps.stamina, 50.0);
    CHECK(src.get_multiplayer_state().is_multiplayer);
    kt::MultiplayerDataSource none;
    CHECK(!none.get_player_state().available);
    CHECK(!none.get_multiplayer_state().is_multiplayer);
}

TEST(mp_config_parses_mp_ini) {
    auto c = kt::parse_mp_config("# kt\ncompanion_port = 27880\ncompanion_host = 198.51.100.2\n");
    CHECK_EQ(c.companion_port, 27880);
    CHECK_EQ(c.companion_host, std::string("198.51.100.2"));
    c = kt::parse_mp_config("companion_port = nonsense\ncompanion_host = bad/host\n");
    CHECK_EQ(c.companion_port, 0);
    CHECK(c.companion_host.empty());  // rejected, not passed on to WinHTTP
    c = kt::parse_mp_config("");
    CHECK_EQ(c.companion_port, 0);
}

TEST(mp_poller_without_link_code_does_not_query_the_companion) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    MultiplayerPoller poller(http, mp_session(), config_with_companion(), "");  // RNG failed
    poller.tick(0.0);
    CHECK_EQ(http.requests.size(), static_cast<std::size_t>(1));  // status only
    const auto s = poller.snapshot();
    CHECK(s.vitals_state == ProbeState::NotConfigured);
    CHECK(s.vitals_reason.find("kodu połączenia") != std::string::npos);
}

// KCD:MP 0.54.0 migration (DECISIONS.md D16): the client build reaches the menu state with its protocol.
TEST(mp_poller_publishes_the_client_version_and_its_protocol) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    MultiplayerPoller poller(
        http, kt::classify_session(true, L"x.exe -KcdMp_connect 203.0.113.7:7777 -KcdMp_name Henry", "0.54.0"),
        config_with_companion(), "01Z0ZABJPX");
    const auto s = poller.snapshot();  // known from the first moment, before any probe answered
    CHECK_EQ(s.client_version, std::string("0.54.0"));
    CHECK_EQ(s.client_protocol, 138);

    MultiplayerPoller unknown(
        http, kt::classify_session(true, L"x.exe -KcdMp_connect 203.0.113.7:7777", "0.99.0"), MpConfig{}, "01Z0ZABJPX");
    CHECK_EQ(unknown.snapshot().client_version, std::string("0.99.0"));
    CHECK_EQ(unknown.snapshot().client_protocol, -1);
}

TEST(mp_poller_publishes_the_servers_protocol_from_its_status) {
    FakeHttp http;
    http.status_replies.push_back(
        ok(R"({"name":"srv","version":"0.54.0","protocol":138,"players":0,"maxPlayers":32,"playerList":[]})"));
    MultiplayerPoller poller(http, mp_session(), MpConfig{}, "01Z0ZABJPX");
    poller.tick(0.0);
    CHECK_EQ(poller.snapshot().server.protocol, 138);
}

// Codex review of D16 (P2): the trainer can start with -KcdMp_connect on the command line before KcdMp_client.dll is
// mapped; the build must still show up once the module is there, without a restart.
TEST(mp_poller_picks_up_the_client_build_that_loads_after_the_session_started) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    MultiplayerPoller poller(http, kt::classify_session(false, L"x.exe -KcdMp_connect 203.0.113.7:7777"), MpConfig{},
                             "01Z0ZABJPX");
    bool loaded = false;
    std::string version;
    poller.set_client_probe([&] {
        return kt::classify_session(loaded, L"x.exe -KcdMp_connect 203.0.113.7:7777", version);
    });
    poller.tick(0.0);
    CHECK(!poller.snapshot().kcdmp_module_loaded);
    CHECK(poller.snapshot().client_version.empty());

    loaded = true;
    version = "0.54.0";
    poller.tick(1.0);  // probed at most every 5 seconds
    CHECK(poller.snapshot().client_version.empty());
    poller.tick(6.0);
    const auto s = poller.snapshot();
    CHECK(s.kcdmp_module_loaded);
    CHECK_EQ(s.client_version, std::string("0.54.0"));
    CHECK_EQ(s.client_protocol, 138);

    version = "0.53.0";  // once the build is known it is not probed again
    poller.tick(100.0);
    CHECK_EQ(poller.snapshot().client_version, std::string("0.54.0"));
}

// A module that is loaded but whose version resource cannot be read keeps being probed (the read can succeed later).
TEST(mp_poller_keeps_probing_while_the_client_version_is_unreadable) {
    FakeHttp http;
    MultiplayerPoller poller(http, kt::classify_session(true, L"x.exe -KcdMp_connect 203.0.113.7:7777"), MpConfig{},
                             "01Z0ZABJPX");
    std::string version;
    poller.set_client_probe([&] { return kt::classify_session(true, L"x.exe -KcdMp_connect 203.0.113.7:7777", version); });
    poller.tick(0.0);
    CHECK(poller.snapshot().client_version.empty());
    version = "0.52.1";
    poller.tick(6.0);
    CHECK_EQ(poller.snapshot().client_protocol, 128);
}

// A-02: "Zapisz i połącz" with a corrected address must not wait out the old address's failure back-off.
TEST(mp_poller_new_companion_address_is_asked_on_the_next_tick) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    MultiplayerPoller poller(http, mp_session(), config_with_companion(), "01Z0ZABJPX");
    const auto companion_requests = [&http] {
        return std::count_if(http.requests.begin(), http.requests.end(),
                             [](const auto& r) { return r.path == "/kt/v1/vitals"; });
    };
    poller.tick(0.0);  // no reply queued for the companion: it fails and backs off
    CHECK(poller.snapshot().vitals_state == ProbeState::Failed);
    CHECK_EQ(companion_requests(), 1);
    poller.tick(0.1);
    CHECK_EQ(companion_requests(), 1);  // the back-off holds for an unchanged address
    poller.set_companion(config_with_companion());
    poller.tick(0.2);
    CHECK_EQ(companion_requests(), 2);
    poller.tick(0.3);
    CHECK_EQ(companion_requests(), 2);  // once, then the usual schedule again
}

TEST(mp_poller_companion_address_can_change_while_running) {
    FakeHttp http;
    http.status_replies.push_back(ok(kStatus));
    MultiplayerPoller poller(http, mp_session(), MpConfig{}, "01Z0ZABJPX");
    poller.tick(0.0);
    CHECK(poller.snapshot().vitals_state == ProbeState::NotConfigured);
    poller.set_companion(config_with_companion());
    CHECK(poller.snapshot().vitals_state == ProbeState::Pending);
    const std::size_t before = http.requests.size();
    poller.tick(100.0);
    CHECK(http.requests.size() > before);
}
