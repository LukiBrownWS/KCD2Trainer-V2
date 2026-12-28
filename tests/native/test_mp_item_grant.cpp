// Item grant (KCD:MP) - unit tests of the pure parts and integration tests of the service against
// a FAKE HTTP client that plays the kt_grant companion. Mock tests, not tests against a real server.
#include <stdexcept>
#include "test.hpp"

#include <deque>
#include <functional>
#include <utility>
#include <string>
#include <vector>

#include "data/mp_item_grant.hpp"
#include "contracts/companion_link.hpp"
#include "core/json.hpp"

using namespace kt;

namespace {

const char* kSword = "a1b2c3d4-0000-4000-8000-000000000001";

struct Sent {
    std::string method, host, path, body;
    unsigned port;
    std::vector<net::HttpHeader> headers;
};

class FakeCompanion final : public net::IHttpClient {
public:
    net::HttpResponse get(const std::string& host, std::uint16_t port, const std::string& path,
                          const std::vector<net::HttpHeader>& headers, int) override {
        sent.push_back({"GET", host, path, "", port, headers});
        if (on_get) std::exchange(on_get, nullptr)();
        return next(caps);
    }
    net::HttpResponse post(const std::string& host, std::uint16_t port, const std::string& path,
                           const std::vector<net::HttpHeader>& headers, const std::string& body, int) override {
        sent.push_back({"POST", host, path, body, port, headers});
        if (post_throws) throw std::runtime_error("send failed inside the client");
        return next(grants);
    }
    std::vector<Sent> sent;
    std::deque<net::HttpResponse> caps, grants;
    std::function<void()> on_get;  // runs once, while the request is "on the wire"
    bool post_throws = false;
    std::size_t posts() const {
        std::size_t n = 0;
        for (const auto& s : sent) n += s.method == "POST";
        return n;
    }

private:
    static net::HttpResponse next(std::deque<net::HttpResponse>& q) {
        if (q.empty()) return {false, 0, "", "nothing scripted"};
        auto r = q.front();
        if (q.size() > 1) q.pop_front();
        return r;
    }
};

net::HttpResponse ok(int status, const std::string& body) { return {true, status, body, ""}; }

const char* kCapsOn =
    R"({"v":1,"companion":"kt_vitals","version":"1.0.0","grant":{"enabled":true,"who":"everyone","admin":false,"max_amount":50,"per_minute":10,"items_per_minute":500,"quality":true,"health":true,"unverified":false}})";

std::string granted(const std::string& rid, int amount, bool confirmed = true, const std::string& cls = kSword,
                    bool replayed = false) {
    return std::string(R"({"v":1,"ok":true,"status":"granted","code":")") +
           (confirmed ? "granted" : "granted_unconfirmed") + R"(","message":"m","request_id":")" + rid +
           R"(","item":")" + kSword + R"(","class":")" + cls + R"(","name":"sword_hunting","display":"Hunting Sword","category":"MeleeWeapon","amount":)" +
           std::to_string(amount) + R"(,"character":"Henry","confirmed":)" + (confirmed ? "true" : "false") +
           R"(,"before":0,"after":)" + std::to_string(confirmed ? amount : 0) + R"(,"replayed":)" +
           (replayed ? "true" : "false") + "}";
}

struct Rig {
    FakeCompanion http;
    int ids = 0;
    double now = 100.0;
    std::vector<std::string> logs;
    MultiplayerItemGrantService svc;
    explicit Rig(MpConfig cfg = config(), const wchar_t* cmd = L"x.exe -KcdMp_connect 203.0.113.7:7777 -KcdMp_name Henry",
                 std::string code = "01Z0ZABJPX")
        : svc(http, classify_session(true, cmd), cfg, std::move(code),
              [this] { return "00000000000000a" + std::to_string(++ids); },
              [this](const std::string& l) { logs.push_back(l); }, [this] { return now; }) {}
    // CLIENT-1: the companion is opt-in - an explicit host (here the server the trainer also talks to) is
    // what "configured" means now; there is no server-address fallback.
    static MpConfig config() {
        MpConfig c;
        c.companion_host = "203.0.113.7";
        c.companion_port = 27880;
        return c;
    }
    void run(double seconds) {
        for (double t = 0; t <= seconds; t += 0.5) svc.tick(now += 0.5);
    }
};

ItemGrantRequest req(int amount = 1) {
    ItemGrantRequest r;
    r.item_id = kSword;
    r.item_name = "Hunting Sword";
    r.amount = amount;
    return r;
}

}  // namespace

TEST(grant_guid_and_request_validation) {
    CHECK(is_class_guid(kSword));
    CHECK(is_class_guid("A1B2C3D4-0000-4000-8000-00000000000F"));
    CHECK(!is_class_guid("sword"));
    CHECK(!is_class_guid("a1b2c3d4-0000-4000-8000-00000000000"));
    CHECK(validate_grant_request(req(1)).empty());
    CHECK(validate_grant_request(req(5000)).empty());
    CHECK(!validate_grant_request(req(0)).empty());
    CHECK(!validate_grant_request(req(5001)).empty());
    CHECK(validate_grant_request(req(5001), 1000000).empty());
    ItemGrantRequest q = req();
    q.quality = 5;
    CHECK(validate_grant_request(q).find("jakość") != std::string::npos);
    q = req();
    q.health = 101;
    CHECK(validate_grant_request(q).find("stan") != std::string::npos);
    q = req();
    q.item_id = "not-a-guid";
    CHECK(validate_grant_request(q).find("GUID") != std::string::npos);
}

TEST(grant_body_is_the_v1_protocol) {
    ItemGrantRequest r = req(3);
    r.quality = 2;
    r.request_id = "0123456789abcdef";
    net::JsonValue v;
    std::string err;
    CHECK(net::parse_json(build_grant_body(r), v, err));
    CHECK_EQ(v.get("v")->as_number(), 1.0);
    CHECK_EQ(v.get("request_id")->as_string(), std::string("0123456789abcdef"));
    CHECK_EQ(v.get("item")->as_string(), std::string(kSword));
    CHECK_EQ(v.get("amount")->as_number(), 3.0);
    CHECK_EQ(v.get("quality")->as_number(), 2.0);
    CHECK(v.get("health")->is_null());
}

TEST(grant_reply_interpretation) {
    ItemGrantRequest r = req(2);
    r.request_id = "00000000000000a1";
    auto g = interpret_grant_reply(ok(200, granted(r.request_id, 2)), r);
    CHECK(g.state == GrantState::Granted);
    CHECK(g.confirmed && g.matches_definition && g.before == 0 && g.after == 2);
    CHECK_EQ(g.character, std::string("Henry"));
    g = interpret_grant_reply(ok(200, granted(r.request_id, 2, false)), r);
    CHECK(g.state == GrantState::GrantedUnconfirmed);
    g = interpret_grant_reply(ok(200, granted(r.request_id, 2, true, "ffffffff-ffff-4fff-8fff-ffffffffffff")), r);
    CHECK(!g.matches_definition);  // the server resolved a different class: flagged, not hidden
    CHECK(describe_grant_result(g).find("inną niż wybrana") != std::string::npos);
    g = interpret_grant_reply(ok(200, granted("ffffffffffffffff", 2)), r);
    CHECK(g.state == GrantState::Unknown);  // a reply for another request is not this request's answer
    g = interpret_grant_reply(ok(403, R"({"v":1,"ok":false,"status":"refused","code":"not_admin","message":"only server admins may add items here"})"), r);
    CHECK(g.state == GrantState::Refused);
    CHECK_EQ(g.code, std::string("not_admin"));
    CHECK(describe_grant_result(g).find("tylko administratorzy") != std::string::npos);
    g = interpret_grant_reply(ok(403, R"({"v":1,"error":"not_linked"})"), r);
    CHECK(g.state == GrantState::Refused);
    CHECK_EQ(g.code, std::string("not_linked"));
    g = interpret_grant_reply({false, 0, "", "timed out (12002)"}, r);
    CHECK(g.state == GrantState::Unknown);
    g = interpret_grant_reply(ok(200, "garbage"), r);
    CHECK(g.state == GrantState::Unknown);
    g = interpret_grant_reply(ok(404, R"({"v":1,"error":"not_found"})"), r);
    CHECK(g.state == GrantState::Refused);
    CHECK(describe_grant_result(g).find("kt_grant") != std::string::npos);  // old companion without grant module
}

// ITEM-NET-1: a no-answer outcome carries the WinHTTP/Win32 error number for 0.54.0 diagnostics; a
// complete HTTP answer leaves it at 0.
TEST(grant_reply_carries_the_transport_error_code) {
    ItemGrantRequest r = req(1);
    r.request_id = "00000000000000a1";
    net::HttpResponse lost{false, 0, "", "could not connect (12029)"};
    lost.error_code = 12029;
    lost.not_sent = true;
    auto g = interpret_grant_reply(lost, r);
    CHECK(g.state == GrantState::Unknown);
    CHECK_EQ(g.code, std::string("no_connection"));
    CHECK_EQ(g.transport_error_code, 12029);
    // A complete HTTP answer is not a transport failure: no error number.
    g = interpret_grant_reply(ok(200, granted(r.request_id, 1)), r);
    CHECK_EQ(g.transport_error_code, 0);
}

TEST(grant_capabilities_parse) {
    std::string why;
    auto c = parse_capabilities(200, kCapsOn, why);
    CHECK(c.known && c.enabled && c.max_amount == 50 && c.quality && c.health && c.who == "everyone");
    c = parse_capabilities(200, R"({"v":1,"grant":{"enabled":false,"code":"grant_disabled","message":"the server operator has not enabled item grants","max_amount":100}})", why);
    CHECK(c.known && !c.enabled && c.code == "grant_disabled");
    c = parse_capabilities(404, R"({"v":1,"error":"not_found"})", why);
    CHECK(!c.known);
    CHECK(why.find("kt_grant") != std::string::npos);
    c = parse_capabilities(403, R"({"v":1,"error":"not_linked"})", why);
    CHECK(!c.known && why.find("/kt_link") == std::string::npos && why.find("nie powiązał") != std::string::npos);
    c = parse_capabilities(403, R"({"v":1,"error":"ambiguous_address"})", why);
    CHECK(!c.known && why.find("kilku graczy") != std::string::npos);
}

TEST(grant_service_single_item_end_to_end_with_fake_companion) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    rig.run(1);  // capabilities
    CHECK(rig.svc.view().caps.enabled);
    CHECK_EQ(rig.svc.submit(req(1)), std::string());
    CHECK(rig.svc.view().busy);
    rig.run(1);
    const auto v = rig.svc.view();
    CHECK(!v.busy);
    CHECK(v.current.state == GrantState::Granted);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(1));
    const Sent& s = rig.http.sent.back();
    CHECK_EQ(s.host, std::string("203.0.113.7"));
    CHECK_EQ(s.port, 27880u);
    CHECK_EQ(s.path, std::string("/kt/v1/grant"));
    CHECK(s.headers.size() == 1 && s.headers[0].name == "X-KT-Link" && s.headers[0].value == "01Z0ZABJPX");
    CHECK(s.body.find(kSword) != std::string::npos);
    CHECK_EQ(v.history.size(), static_cast<std::size_t>(1));
    for (const auto& l : rig.logs) CHECK(l.find("203.0.113.7") == std::string::npos && l.find("01Z0ZABJPX") == std::string::npos);
}

TEST(grant_service_amount_validation_happens_before_sending) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    CHECK(rig.svc.submit(req(5001)).find("5000") != std::string::npos);
    CHECK(rig.svc.submit(req(0)).find("1") != std::string::npos);
    ItemGrantRequest bad = req();
    bad.item_id = "sword";
    CHECK(!rig.svc.submit(bad).empty());
    rig.run(1);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(0));
}

TEST(grant_service_clicks_while_busy_are_queued_each_with_its_own_id) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    rig.http.grants.push_back(ok(200, granted("00000000000000a2", 1)));
    rig.http.grants.push_back(ok(200, granted("00000000000000a3", 1)));
    CHECK(rig.svc.submit(req()).empty());
    CHECK(rig.svc.submit(req()).empty());
    CHECK(rig.svc.submit_batch({req()}).empty());
    CHECK_EQ(rig.svc.view().batch.total, 3);
    rig.run(10);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(3));
    CHECK_EQ(rig.svc.view().batch.granted, 3);
    CHECK(!rig.svc.view().busy);
}

TEST(grant_service_lost_reply_is_retried_with_the_same_request_id) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back({false, 0, "", "connection reset (12030)"});
    rig.http.grants.push_back({false, 0, "", "timed out (12002)"});
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1, true, kSword, true)));
    CHECK(rig.svc.submit(req()).empty());
    rig.svc.tick(rig.now += 0.5);
    CHECK(rig.svc.view().current.state == GrantState::Retrying);
    CHECK(rig.svc.view().busy);
    rig.run(20);
    const auto v = rig.svc.view();
    CHECK(v.current.state == GrantState::Granted);
    CHECK(v.current.replayed);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(3));
    std::size_t same = 0;
    for (const auto& s : rig.http.sent)
        if (s.method == "POST" && s.body.find("00000000000000a1") != std::string::npos) ++same;
    CHECK_EQ(same, static_cast<std::size_t>(3));  // every attempt carried the same request id
    CHECK_EQ(rig.ids, 1);
}

TEST(grant_service_gives_up_honestly_after_max_attempts) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back({false, 0, "", "timed out (12002)"});
    CHECK(rig.svc.submit(req()).empty());
    rig.run(300);
    const auto v = rig.svc.view();
    CHECK(v.current.state == GrantState::Unknown);
    CHECK(!v.busy);
    CHECK(describe_grant_result(v.current).find("sprawdź ekwipunek") != std::string::npos);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(kGrantMaxAttempts));
}

TEST(grant_service_disconnect_and_relink_recovers_the_result) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back({false, 0, "", "connection reset (12030)"});         // reply lost
    rig.http.grants.push_back(ok(403, R"({"v":1,"error":"not_linked"})"));         // player reconnected, not relinked yet
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1, true, kSword, true)));  // relinked: replay
    CHECK(rig.svc.submit(req()).empty());
    rig.run(60);
    const auto v = rig.svc.view();
    CHECK(v.current.state == GrantState::Granted);
    CHECK(v.current.replayed);
}

TEST(grant_service_not_linked_on_a_first_attempt_is_a_refusal) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(403, R"({"v":1,"error":"not_linked"})"));
    CHECK(rig.svc.submit(req()).empty());
    rig.run(1);
    const auto v = rig.svc.view();
    CHECK(v.current.state == GrantState::Refused);
    const std::string text = describe_grant_result(v.current);
    CHECK(text.find("/kt_link") == std::string::npos && text.find("nie powiązał") != std::string::npos);
}

TEST(grant_service_automatic_link_refusals_are_refusals_with_their_reason) {
    for (const char* code : {"no_player_at_address", "ambiguous_address", "linked_elsewhere"}) {
        Rig rig;
        rig.http.caps.push_back(ok(200, kCapsOn));
        rig.run(1);
        rig.http.grants.push_back(ok(403, std::string(R"({"v":1,"error":")") + code + R"("})"));
        CHECK(rig.svc.submit(req()).empty());
        rig.run(1);
        const auto v = rig.svc.view();
        CHECK(v.current.state == GrantState::Refused);
        CHECK_EQ(v.current.code, std::string(code));
        const std::string text = describe_grant_result(v.current);
        CHECK(text.find("niedostępna") != std::string::npos && text.find("/kt_link") == std::string::npos);
    }
}

TEST(grant_service_server_refusals_are_shown_with_the_reason) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(409, R"({"v":1,"ok":false,"status":"refused","code":"not_in_world","message":"your character is not in the world right now","request_id":"00000000000000a1"})"));
    CHECK(rig.svc.submit(req()).empty());
    rig.run(1);
    CHECK(rig.svc.view().current.state == GrantState::Refused);
    CHECK(describe_grant_result(rig.svc.view().current).find("nie ma teraz w świecie") != std::string::npos);
}

TEST(grant_service_unavailable_without_configuration) {
    FakeCompanion http;
    // CLIENT-1: no companion host set (the default) -> not configured, nothing sent, button greyed out.
    MultiplayerItemGrantService no_host(http, classify_session(true, L"x.exe -KcdMp_connect h:1"), MpConfig{}, "01Z0ZABJPX",
                                        [] { return std::string("0000000000000001"); });
    CHECK(!no_host.view().available);
    CHECK(no_host.view().unavailable_reason.find("nie jest skonfigurowany") != std::string::npos);
    CHECK(no_host.submit(req()).find("nie jest skonfigurowany") != std::string::npos);
    no_host.tick(1);
    CHECK(http.sent.empty());

    MpConfig c;  // host and port set, but the random generator failed to make a link code
    c.companion_host = "198.51.100.2";
    c.companion_port = 27880;
    MultiplayerItemGrantService no_code(http, classify_session(true, L"x.exe -KcdMp_connect h:1"), c, "",
                                        [] { return std::string("0000000000000001"); });
    CHECK(!no_code.view().available);
    CHECK(no_code.view().unavailable_reason.find("kodu połączenia") != std::string::npos);

    MultiplayerItemGrantService sp(http, classify_session(false, L"x.exe"), c, "01Z0ZABJPX",
                                   [] { return std::string("0000000000000001"); });
    CHECK(!sp.view().available);
}

TEST(grant_service_the_server_decides_not_the_trainer) {
    Rig rig;
    rig.http.caps.push_back(ok(200, R"({"v":1,"grant":{"enabled":false,"code":"grant_disabled","message":"the server operator has not enabled item grants","max_amount":100}})"));
    rig.run(1);
    rig.http.grants.push_back(ok(403, R"({"v":1,"ok":false,"status":"refused","code":"grant_disabled","message":"off","request_id":"00000000000000a1"})"));
    CHECK(rig.svc.submit(req(200)).empty());
    rig.run(2);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(1));
    CHECK(rig.svc.view().current.state == GrantState::Refused);
    CHECK(describe_grant_result(rig.svc.view().current).find("operator serwera wyłączył") != std::string::npos);
}

TEST(grant_service_companion_address_can_change_while_running) {
    Rig rig(MpConfig{});
    CHECK(!rig.svc.view().available);
    rig.run(1);
    CHECK(rig.http.sent.empty());
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.svc.set_companion(Rig::config());
    CHECK(rig.svc.view().available);
    rig.run(1);
    CHECK(rig.svc.view().caps.known);
    CHECK(!rig.http.sent.empty());
}

TEST(grant_unconfirmed_and_give_error_are_not_called_added) {
    ItemGrantRequest r = req(1);
    r.request_id = "00000000000000a1";
    // kt_grant 1.0 (review I-2): ok=false, status "unconfirmed" when the records do not show the item
    auto g = interpret_grant_reply(ok(200, std::string(R"({"v":1,"ok":false,"status":"unconfirmed","code":"granted_unconfirmed","message":"m","request_id":"00000000000000a1","item":")") +
                                               kSword + R"(","class":")" + kSword + R"(","amount":1,"confirmed":false,"before":0,"after":0})"),
                                   r);
    CHECK(g.state == GrantState::GrantedUnconfirmed);
    const std::string text = describe_grant_result(g);
    CHECK(text.find("NIE potwierdzono") != std::string::npos);
    CHECK(text.find("Dodano") == std::string::npos);
    g = interpret_grant_reply(ok(500, R"({"v":1,"ok":false,"status":"unknown","code":"give_error","message":"the server's GivePlayerItem failed; check your inventory","request_id":"00000000000000a1"})"), r);
    CHECK(g.state == GrantState::Unknown);
    CHECK_EQ(g.code, std::string("give_error"));
}

TEST(grant_service_does_not_retry_definitive_unknowns) {
    // review M-6: a replay would answer the same - finish at once with the exact reason
    const std::pair<int, const char*> cases[] = {
        {500, R"({"v":1,"ok":false,"status":"unknown","code":"give_error","message":"x","request_id":"00000000000000a1"})"},
        {200, R"({"v":1,"ok":true,"status":"granted","code":"granted","request_id":"00000000000000a1","item":"i","class":"c","amount":7,"confirmed":true})"},
        {200, R"({"v":1,"ok":true,"status":"granted","code":"granted","request_id":"ffffffffffffffff","amount":1,"confirmed":true})"}};
    for (const auto& [status, body] : cases) {
        Rig rig;
        rig.http.caps.push_back(ok(200, kCapsOn));
        rig.run(1);
        rig.http.grants.push_back(ok(status, body));
        CHECK(rig.svc.submit(req()).empty());
        rig.run(30);
        CHECK(rig.svc.view().current.state == GrantState::Unknown);
        CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(1));
    }
}

TEST(grant_service_not_linked_after_a_rate_limit_is_a_refusal_not_unknown) {
    // review M-6: nothing can have been given when no attempt had an unknown outcome
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(429, R"({"v":1,"error":"rate_limited"})"));
    rig.http.grants.push_back(ok(403, R"({"v":1,"error":"not_linked"})"));
    CHECK(rig.svc.submit(req()).empty());
    rig.run(30);
    CHECK(rig.svc.view().current.state == GrantState::Refused);
    CHECK_EQ(rig.svc.view().current.code, std::string("not_linked"));
}

// ---- Stage 5 round 2 ------------------------------------------------------------------------

namespace {
// The real KCD2 1.5.6 "Jaspis" / "Jasper" class (Tables.pak item__dlc.xml, CraftingMaterial
// bsmt_jaspis, Weight 0.55) - the user's BSP acceptance case. The companion reply is SCRIPTED here.
const char* kJasper = "e0db7ff2-cde0-455f-9af8-ce4f39055196";

std::string jasper_reply(const std::string& rid, int before, int after) {
    return std::string(R"({"v":1,"ok":true,"status":"granted","code":"granted","message":"m","request_id":")") + rid +
           R"(","item":")" + kJasper + R"(","class":")" + kJasper +
           R"(","name":"bsmt_jaspis","display":"Jasper","category":"CraftingMaterial","weight":0.55,"amount":5,"health":100,"character":"Henry","confirmed":true,"before":)" +
           std::to_string(before) + R"(,"after":)" + std::to_string(after) + R"(,"replayed":false})";
}
}  // namespace

TEST(grant_jasper_x5_end_to_end_with_fake_companion) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(200, jasper_reply("00000000000000a1", 0, 5)));
    ItemGrantRequest r;
    r.item_id = kJasper;
    r.item_name = "Jaspis";
    r.amount = 5;
    r.health = 100;
    r.unit_weight = 0.55;
    CHECK(rig.svc.submit(r).empty());
    rig.run(1);
    const auto v = rig.svc.view();
    CHECK(v.current.state == GrantState::Granted);
    CHECK(v.current.matches_definition);
    CHECK_EQ(v.current.before, 0LL);
    CHECK_EQ(v.current.after, 5LL);
    CHECK(v.current.server_unit_weight && *v.current.server_unit_weight == 0.55);
    const std::string text = describe_grant_result(v.current);
    CHECK(text.find("Dodano 5× Jasper") != std::string::npos);
    CHECK(text.find("(0 → 5)") != std::string::npos);
    CHECK(text.find("2.75") != std::string::npos);  // 5 x 0.55 - a cross-check, not the confirmation
    const Sent& s = rig.http.sent.back();
    CHECK(s.body.find(R"("amount":5)") != std::string::npos);
    CHECK(s.body.find(R"("health":100)") != std::string::npos);
    CHECK(s.body.find(R"("quality":null)") != std::string::npos);
}

TEST(grant_bodies_for_amounts_qualities_and_conditions) {
    for (int amount : {1, 5, 250}) {
        for (int q = 1; q <= 4; ++q) {
            for (int h : {0, 50, 100}) {
                ItemGrantRequest r = req(amount);
                r.quality = q;
                r.health = h;
                r.request_id = "0123456789abcdef";
                CHECK(validate_grant_request(r).empty());
                net::JsonValue v;
                std::string err;
                CHECK(net::parse_json(build_grant_body(r), v, err));
                CHECK_EQ(v.get("amount")->as_number(), static_cast<double>(amount));
                CHECK_EQ(v.get("quality")->as_number(), static_cast<double>(q));
                CHECK_EQ(v.get("health")->as_number(), static_cast<double>(h));
            }
        }
    }
}

TEST(grant_no_connection_is_not_delivered_and_timeout_is_unknown) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back({false, 0, "", "WinHttpSendRequest failed (12029)"});  // cannot connect, every time
    CHECK(rig.svc.submit(req()).empty());
    rig.run(120);
    auto v = rig.svc.view();
    CHECK(v.current.state == GrantState::NotDelivered);
    CHECK_EQ(v.current.code, std::string("no_connection"));
    CHECK(describe_grant_result(v.current).find("niczego nie dodano") != std::string::npos);

    Rig t;
    t.http.caps.push_back(ok(200, kCapsOn));
    t.run(1);
    t.http.grants.push_back({false, 0, "", "WinHttpReceiveResponse failed (12002)"});  // sent, no answer
    CHECK(t.svc.submit(req()).empty());
    t.run(120);
    v = t.svc.view();
    CHECK(v.current.state == GrantState::Unknown);
    CHECK_EQ(v.current.code, std::string("timeout"));
    CHECK(describe_grant_result(v.current).find("przekroczono czas") != std::string::npos);
}

TEST(grant_is_not_offered_or_sent_while_the_companion_does_not_answer) {
    const net::HttpResponse down{false, 0, "", "WinHttpSendRequest failed (12002)", true};
    Rig rig;  // a KCD:MP server without kt_vitals: its port 27880 never answers
    rig.http.caps.push_back(down);
    CHECK(rig.svc.submit(req()).empty());  // clicked before the first answer: accepted, then settled at once
    rig.run(1);
    auto v = rig.svc.view();
    CHECK(!v.busy);
    CHECK(v.current.state == GrantState::NotDelivered);
    CHECK(describe_grant_result(v.current).find("niczego nie dodano") != std::string::npos);
    CHECK(!v.available);
    CHECK(v.unavailable_reason.find("27880") != std::string::npos);
    CHECK(rig.svc.submit(req()) == v.unavailable_reason);
    CHECK(rig.svc.submit_batch({req(), req()}) == v.unavailable_reason);
    rig.run(5);
    CHECK(!rig.svc.view().busy);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(0));

    rig.http.caps.push_back(ok(200, kCapsOn));  // the operator starts it: usable again without a restart
    rig.http.grants.push_back(ok(200, granted("00000000000000a2", 1)));
    rig.run(25);
    CHECK(rig.svc.view().available);
    CHECK(rig.svc.submit(req()).empty());
    rig.run(1);
    CHECK(rig.svc.view().current.state == GrantState::Granted);

    Rig batch;
    batch.http.caps.push_back(down);
    CHECK(batch.svc.submit_batch({req(), req(), req()}).empty());
    batch.run(2);
    CHECK_EQ(batch.svc.view().batch.not_delivered, 1);
    CHECK_EQ(batch.svc.view().batch.not_sent, 2);
    CHECK_EQ(batch.http.posts(), static_cast<std::size_t>(0));
}

TEST(grant_on_a_server_without_the_companion_names_the_operator_as_the_only_way) {
    // A server the player does not run: the documented API gives a player no way to add items without the
    // operator's kt_grant, and the trainer must say so instead of leaving a bare "port closed".
    const std::string need = grant_needs_operator_text();
    CHECK(need.find("operator") != std::string::npos);
    CHECK(need.find("kt_grant") != std::string::npos);

    const net::HttpResponse down{false, 0, "", "WinHttpSendRequest failed (12002)", true};
    Rig rig;
    rig.http.caps.push_back(down);
    rig.run(1);
    const std::string reason = rig.svc.view().unavailable_reason;
    CHECK(reason.find("27880") != std::string::npos);  // the technical cause stays visible
    CHECK(reason.find(need) != std::string::npos);     // and the reason + who can change it is added

    // The same words when the companion answers but has no grant module (an old companion).
    const ItemGrantRequest r = req();
    GrantResult g = interpret_grant_reply(ok(404, R"({"v":1,"error":"not_found"})"), r);
    CHECK(g.state == GrantState::Refused);
    // The refusal itself is the result of what the player just did, and stays short (UI-1): it names the
    // missing module; the full "only the operator can change this" hint is on the Status page.
    CHECK(describe_grant_result(g).find("kt_grant") != std::string::npos);
    CHECK(describe_grant_result(g).find(need) == std::string::npos);
}

TEST(grant_running_series_survives_one_unanswered_rules_refresh) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.caps.clear();
    rig.http.caps.push_back({false, 0, "", "WinHttpSendRequest failed (12002)", true});
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    rig.http.grants.push_back(ok(200, granted("00000000000000a2", 1)));
    CHECK(rig.svc.submit_batch({req(), req()}).empty());
    rig.svc.tick(rig.now += 0.5);  // the first is given
    rig.svc.refresh_capabilities();
    rig.svc.tick(rig.now += 0.01);  // this refresh is lost while the second waits for its turn
    rig.run(30);
    const auto v = rig.svc.view();
    CHECK(!v.busy);
    CHECK_EQ(v.batch.granted, 2);
    CHECK_EQ(v.batch.not_delivered, 0);
}

TEST(grant_that_throws_while_sending_gives_up_after_its_attempts) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.post_throws = true;
    CHECK(rig.svc.submit(req()).empty());
    rig.run(200);
    const auto v = rig.svc.view();
    CHECK(!v.busy);
    CHECK(v.current.state == GrantState::Unknown);  // it cannot know what left: never "nothing added"
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(kGrantMaxAttempts));
}

TEST(grant_series_goes_on_when_recording_a_result_throws) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.svc.set_result_sink([](const GrantResult&) { throw std::runtime_error("history failed"); });
    rig.run(1);
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    rig.http.grants.push_back(ok(200, granted("00000000000000a2", 1)));
    CHECK(rig.svc.submit_batch({req(), req()}).empty());
    rig.run(30);
    CHECK(!rig.svc.view().busy);
    CHECK_EQ(rig.svc.view().batch.granted, 2);
}

TEST(grant_connect_timeout_is_not_delivered) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back({false, 0, "", "WinHttpSendRequest failed (12002)", true});
    CHECK(rig.svc.submit(req()).empty());
    rig.run(120);
    CHECK(rig.svc.view().current.state == GrantState::NotDelivered);
}

TEST(grant_lost_reply_is_still_followed_up_when_the_companion_goes_silent) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.caps.push_back({false, 0, "", "WinHttpSendRequest failed (12002)", true});
    rig.http.grants.push_back({false, 0, "", "WinHttpReceiveResponse failed (12002)"});  // this one was sent
    rig.http.grants.push_back({false, 0, "", "WinHttpSendRequest failed (12002)", true});
    CHECK(rig.svc.submit(req()).empty());
    rig.svc.refresh_capabilities();
    rig.run(200);
    CHECK(rig.svc.view().current.state == GrantState::Unknown);  // may have been added: never "nothing added"
}

// kt_grant refuses to change a character over a link made from the address alone; the trainer says so in Polish.
TEST(grant_over_an_address_link_is_read_only_with_a_reason) {
    std::string why;
    const auto c = parse_capabilities(
        200,
        R"({"v":1,"grant":{"enabled":false,"code":"address_link_read_only","message":"a link made from your IP address alone is read-only","max_amount":100}})",
        why);
    CHECK(c.known && !c.enabled && c.code == "address_link_read_only");
    CHECK(c.message.find("tylko do odczytu") != std::string::npos);
    ItemGrantRequest r = req();
    const auto g = interpret_grant_reply(
        ok(403, R"({"v":1,"ok":false,"status":"refused","code":"address_link_read_only","message":"read-only"})"), r);
    CHECK(g.state == GrantState::Refused);
    const std::string text = describe_grant_result(g);
    CHECK(text.find("tylko do odczytu") != std::string::npos && text.find("/kt_link") == std::string::npos);
    // the operator can switch it on (D14): the reason names the setting, not a chat command
    CHECK(c.message.find("allow_address_link") != std::string::npos);
}

// D14 on: an ordinary player's trainer, linked by address, may add items; the view says how it is linked.
TEST(grant_over_an_allowed_address_link_is_enabled_and_says_so) {
    std::string why;
    const auto c = parse_capabilities(
        200,
        R"({"v":1,"companion":"kt_vitals","version":"1.3.0","grant":{"enabled":true,"who":"everyone","admin":false,"link":"address","max_amount":100,"per_minute":10,"items_per_minute":500,"quality":true,"health":true,"unverified":false}})",
        why);
    CHECK(c.known && c.enabled && !c.admin && c.who == "everyone");
    CHECK_EQ(c.link, std::string("address"));
    const auto old = parse_capabilities(200, kCapsOn, why);
    CHECK_EQ(old.link, std::string());  // an older companion does not say
}

// Two players at the same address after the link: kt_grant switches grants off; the reason is Polish.
TEST(grant_capabilities_on_an_ambiguous_address_give_the_link_reason) {
    std::string why;
    const auto c = parse_capabilities(
        200, R"({"v":1,"grant":{"enabled":false,"code":"ambiguous_address","message":"several players","max_amount":100}})",
        why);
    CHECK(c.known && !c.enabled);
    CHECK_EQ(c.message, companion_link_refusal_text("ambiguous_address"));
    ItemGrantRequest r = req();
    const auto g = interpret_grant_reply(
        ok(403, R"({"v":1,"ok":false,"status":"refused","code":"ambiguous_address","message":"several players"})"), r);
    CHECK(g.state == GrantState::Refused);
    CHECK(describe_grant_result(g).find("kilku graczy") != std::string::npos);
}

TEST(grant_link_expired_is_a_refusal_that_renews_by_itself) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(403, R"({"v":1,"error":"link_expired"})"));
    CHECK(rig.svc.submit(req()).empty());
    rig.run(1);
    const auto v = rig.svc.view();
    CHECK(v.current.state == GrantState::Refused);
    CHECK_EQ(v.current.code, std::string("link_expired"));
    const std::string text = describe_grant_result(v.current);
    CHECK(text.find("/kt_link") == std::string::npos && text.find("odnowi") != std::string::npos);
}

TEST(grant_batch_runs_sequentially_with_a_report) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    rig.http.grants.push_back(ok(403, R"({"v":1,"ok":false,"status":"refused","code":"category_denied","message":"the server operator does not allow Money items","request_id":"00000000000000a2"})"));
    rig.http.grants.push_back(ok(200, granted("00000000000000a3", 1)));
    std::vector<ItemGrantRequest> batch{req(1), req(1), req(1)};
    ItemGrantRequest bad = req(1);
    bad.item_id = "nope";
    batch.push_back(bad);
    const std::string why = rig.svc.submit_batch(batch);
    CHECK(why.empty());
    CHECK(rig.svc.view().busy);
    CHECK_EQ(rig.svc.view().batch.total, 4);
    rig.run(30);
    const auto v = rig.svc.view();
    CHECK(!v.busy);
    CHECK_EQ(v.batch.total, 4);
    CHECK_EQ(v.batch.granted, 2);
    CHECK_EQ(v.batch.refused, 2);  // one by the server, one invalid locally (never sent)
    CHECK_EQ(v.batch.unknown, 0);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(3));
    std::vector<std::string> ids;
    for (const auto& s : rig.http.sent)
        if (s.method == "POST") ids.push_back(s.body.substr(s.body.find("request_id") + 13, 16));
    CHECK(ids.size() == 3 && ids[0] != ids[1] && ids[1] != ids[2]);  // every grant its own request id
    CHECK(describe_batch(v.batch).find("dodane 2") != std::string::npos);
}

TEST(grant_batch_large_series_and_empty_selection) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    CHECK(rig.svc.submit_batch({}).find("nic nie zaznaczono") != std::string::npos);
    CHECK(rig.svc.submit_batch(std::vector<ItemGrantRequest>(300, req(1))).empty());
    CHECK_EQ(rig.svc.view().batch.total, 300);
}

TEST(grant_parameters_text_is_parameters_not_an_inventory_instance) {
    ItemGrantRequest r;
    r.item_id = kJasper;
    r.item_name = "Jaspis";
    r.amount = 5;
    r.health = 100;
    const std::string t = grant_parameters_text(r);
    net::JsonValue v;
    std::string err;
    CHECK(net::parse_json(t, v, err));
    CHECK_EQ(v.get("item")->as_string(), std::string(kJasper));
    CHECK_EQ(v.get("amount")->as_number(), 5.0);
    CHECK_EQ(v.get("health")->as_number(), 100.0);
    CHECK(v.get("quality")->is_null());
    CHECK(v.get("note")->as_string().find("not a copy of an inventory item") != std::string::npos);
}

TEST(grant_logs_never_contain_the_link_code_address_or_player_name) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    rig.svc.submit(req());
    rig.run(1);
    rig.http.grants.clear();
    rig.http.grants.push_back(ok(403, R"({"v":1,"error":"not_linked"})"));
    rig.now += 5;
    rig.svc.submit(req());
    rig.run(1);
    CHECK(!rig.logs.empty());
    for (const auto& l : rig.logs) {
        CHECK(l.find("01Z0ZABJPX") == std::string::npos);
        CHECK(l.find("203.0.113.7") == std::string::npos);
        CHECK(l.find("Henry") == std::string::npos);
    }
}

TEST(grant_repeat_last_is_a_new_request_with_a_new_id) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    CHECK(!rig.svc.view().last_request);
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 3)));
    CHECK(rig.svc.submit(req(3)).empty());
    rig.run(1);
    auto v = rig.svc.view();
    CHECK(v.last_request && v.last_request->amount == 3 && v.last_request->item_id == kSword);
    rig.now += 5;
    rig.http.grants.clear();
    rig.http.grants.push_back(ok(200, granted("00000000000000a2", 3)));
    CHECK(rig.svc.submit(*v.last_request).empty());  // "Repeat Last Grant"
    rig.run(1);
    CHECK_EQ(rig.svc.view().current.request_id, std::string("00000000000000a2"));
    CHECK(rig.svc.view().current.state == GrantState::Granted);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(2));
}

TEST(grant_no_answer_is_never_presented_as_an_added_item) {
    // every non-answer: transport errors, garbage, empty 200, 5xx, foreign replies, server "unknown"
    const net::HttpResponse cases[] = {
        {false, 0, "", "WinHttpReceiveResponse failed (12002)"},
        {false, 0, "", "WinHttpSendRequest failed (12029)"},
        {false, 0, "", "WinHttpReceiveResponse failed (12030)"},
        {false, 0, "", "anything else"},
        {true, 200, "", ""},
        {true, 200, "not json", ""},
        {true, 200, "{}", ""},
        {true, 502, "<html>bad gateway</html>", ""},
        {true, 500, R"({"v":1,"error":"internal"})", ""},
        {true, 500, R"({"v":1,"ok":false,"status":"unknown","code":"give_error","request_id":"00000000000000a1"})", ""},
        {true, 200, R"({"v":1,"ok":true,"status":"granted","request_id":"ffffffffffffffff","amount":1,"confirmed":true})", ""},
        {true, 200, R"({"v":1,"ok":false,"status":"unconfirmed","code":"granted_unconfirmed","request_id":"00000000000000a1","amount":1})", ""},
    };
    ItemGrantRequest r = req(1);
    r.request_id = "00000000000000a1";
    for (const auto& c : cases) {
        const GrantResult g = interpret_grant_reply(c, r);
        CHECK(g.state != GrantState::Granted);
        CHECK(describe_grant_result(g).find("Dodano") == std::string::npos);
    }
    // and end to end: a request whose replies are all lost finishes as Unknown, never Granted
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back({false, 0, "", "WinHttpReceiveResponse failed (12002)"});
    CHECK(rig.svc.submit(req()).empty());
    rig.run(200);
    CHECK(rig.svc.view().current.state == GrantState::Unknown);
    CHECK(rig.svc.view().batch.granted == 0);
}

TEST(grant_confirmation_requires_exactly_the_ordered_increase) {
    ItemGrantRequest r = req(5);
    r.request_id = "00000000000000a1";
    // a reply claiming confirmation while its own numbers disagree is not shown as confirmed
    const GrantResult g = interpret_grant_reply(
        ok(200, std::string(R"({"v":1,"ok":true,"status":"granted","code":"granted","request_id":"00000000000000a1","class":")") +
                    kSword + R"(","amount":5,"confirmed":true,"before":0,"after":6})"),
        r);
    CHECK(g.state == GrantState::GrantedUnconfirmed);
    CHECK(describe_grant_result(g).find("Dodano") == std::string::npos);
}

TEST(grant_repeat_last_follows_the_last_request_actually_sent_in_a_batch) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    rig.http.grants.push_back(ok(200, granted("00000000000000a2", 2)));
    CHECK(rig.svc.submit_batch({req(1), req(2)}).empty());
    rig.run(20);
    const auto v = rig.svc.view();
    CHECK(v.last_request && v.last_request->amount == 2);
}

// ---- round-2 review -----------------------------------------------------------------------------

TEST(grant_refusal_after_a_lost_reply_is_never_shown_as_nothing_added) {
    // Critical 1: give done, reply lost, then the link expired / the operator switched grants off
    for (const char* body : {R"({"v":1,"error":"link_expired"})",
                             R"({"v":1,"ok":false,"status":"refused","code":"grant_disabled","message":"off","request_id":"00000000000000a1"})",
                             R"({"v":1,"error":"not_found"})"}) {
        Rig rig;
        rig.http.caps.push_back(ok(200, kCapsOn));
        rig.run(1);
        rig.http.grants.push_back({false, 0, "", "WinHttpReceiveResponse failed (12002)"});
        rig.http.grants.push_back(ok(403, body));
        CHECK(rig.svc.submit(req()).empty());
        rig.run(300);
        const auto v = rig.svc.view();
        CHECK(v.current.state == GrantState::Unknown);
        CHECK(describe_grant_result(v.current).find("sprawdź ekwipunek") != std::string::npos);
    }
    // but a refusal the server REPLAYS for this request id is its real outcome
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back({false, 0, "", "WinHttpReceiveResponse failed (12002)"});
    rig.http.grants.push_back(ok(403, R"({"v":1,"ok":false,"status":"refused","code":"category_denied","message":"no","request_id":"00000000000000a1","replayed":true})"));
    CHECK(rig.svc.submit(req()).empty());
    rig.run(60);
    CHECK(rig.svc.view().current.state == GrantState::Refused);
}

TEST(grant_batch_waits_for_the_server_quota_instead_of_failing) {
    Rig rig;  // Important 2
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    rig.http.grants.push_back(ok(429, R"({"v":1,"ok":false,"status":"refused","code":"quota","message":"server limit","request_id":"00000000000000a2"})"));
    rig.http.grants.push_back(ok(429, R"({"v":1,"ok":false,"status":"refused","code":"quota","message":"server limit","request_id":"00000000000000a2"})"));
    rig.http.grants.push_back(ok(200, granted("00000000000000a2", 1)));
    CHECK(rig.svc.submit_batch({req(1), req(1)}).empty());
    rig.run(100);
    const auto v = rig.svc.view();
    CHECK(!v.busy);
    CHECK_EQ(v.batch.granted, 2);
    CHECK_EQ(v.batch.refused, 0);
}

TEST(grant_batch_can_be_cancelled_and_stops_on_session_wide_failures) {
    Rig rig;  // Important 3
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    CHECK(rig.svc.submit_batch({req(1), req(1), req(1)}).empty());
    rig.svc.cancel_remaining();
    rig.run(20);
    auto v = rig.svc.view();
    CHECK(!v.busy);
    CHECK_EQ(v.batch.granted, 1);
    CHECK_EQ(v.batch.not_sent, 2);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(1));

    for (const char* body : {R"({"v":1,"error":"not_linked"})", R"({"v":1,"error":"link_expired"})"}) {
        Rig r2;
        r2.http.caps.push_back(ok(200, kCapsOn));
        r2.run(1);
        r2.http.grants.push_back(ok(403, body));
        CHECK(r2.svc.submit_batch({req(1), req(1), req(1)}).empty());
        r2.run(30);
        CHECK(!r2.svc.view().busy);
        CHECK_EQ(r2.svc.view().batch.not_sent, 2);
        CHECK_EQ(r2.http.posts(), static_cast<std::size_t>(1));
        CHECK(describe_batch(r2.svc.view().batch).find("niewysłane 2") != std::string::npos);
    }
    Rig down;
    down.http.caps.push_back(ok(200, kCapsOn));
    down.run(1);
    down.http.grants.push_back({false, 0, "", "WinHttpSendRequest failed (12029)"});
    CHECK(down.svc.submit_batch({req(1), req(1), req(1)}).empty());
    down.run(200);
    CHECK_EQ(down.svc.view().batch.not_delivered, 1);
    CHECK_EQ(down.svc.view().batch.not_sent, 2);
}

TEST(grant_batch_rejected_locally_replaces_the_old_success_on_screen) {
    Rig rig;  // Important 4
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    CHECK(rig.svc.submit(req()).empty());
    rig.run(5);
    CHECK(rig.svc.view().current.state == GrantState::Granted);
    ItemGrantRequest bad = req(1);
    bad.item_id = "nope";
    CHECK(rig.svc.submit_batch({bad}).empty());
    CHECK(rig.svc.view().current.state == GrantState::Refused);
    CHECK_EQ(rig.svc.view().current.item_id, std::string("nope"));
}

TEST(grant_cancel_covers_an_item_waiting_on_the_quota) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    rig.http.grants.push_back(ok(429, R"({"v":1,"ok":false,"status":"refused","code":"quota","message":"server limit","request_id":"00000000000000a2"})"));
    CHECK(rig.svc.submit_batch({req(1), req(1)}).empty());
    rig.run(3);
    CHECK(rig.svc.view().busy);
    const std::string waiting = describe_grant_result(rig.svc.view().current);
    CHECK(waiting.find("limit serwera na minutę") != std::string::npos);
    CHECK(waiting.find("próba 0") == std::string::npos);
    const std::size_t posts = rig.http.posts();
    rig.svc.cancel_remaining();
    rig.run(100);
    const auto v = rig.svc.view();
    CHECK(!v.busy);
    CHECK_EQ(v.batch.not_sent, 1);
    CHECK_EQ(v.batch.granted, 1);
    CHECK_EQ(rig.http.posts(), posts);
}

// The click on "cancel" can land between the server's answer and the moment it is recorded. The clock is
// read exactly there, so it stands in for the UI thread.
TEST(grant_cancel_while_an_answer_is_being_recorded_does_not_hide_an_added_item) {
    FakeCompanion http;
    http.caps = {ok(200, kCapsOn)};
    const std::string quota = R"({"v":1,"ok":false,"status":"refused","code":"quota","message":"limit"})";
    http.grants = {ok(429, quota), ok(200, granted("0000000000000001", 1))};
    double now = 100;
    int ids = 0;
    bool cancel = false;
    MultiplayerItemGrantService* self = nullptr;
    MultiplayerItemGrantService svc(http, classify_session(true, L"KingdomCome.exe -KcdMp_connect 10.0.0.1:7777"), Rig::config(),
                                    "01Z0ZABJPX", [&ids] { return "000000000000000" + std::to_string(++ids); }, nullptr,
                                    [&] {
                                        if (cancel) self->cancel_remaining();
                                        return now;
                                    });
    self = &svc;
    CHECK(svc.submit_batch({req(1), req(1)}).empty());
    svc.tick(now += 1);
    CHECK(svc.view().current.state == GrantState::Retrying);
    cancel = true;
    for (int i = 0; i < 300 && svc.view().busy; ++i) svc.tick(now += 1);
    const auto v = svc.view();
    CHECK(!v.busy);
    CHECK(v.current.state == GrantState::Granted);
    CHECK_EQ(v.batch.granted, 1);
    CHECK_EQ(v.batch.not_sent, 1);
    CHECK_EQ(v.history.size(), std::size_t(1));  // recorded once, as what it was
}

TEST(grant_rules_of_the_previous_companion_are_dropped_when_the_address_changes_meanwhile) {
    Rig rig;
    rig.http.caps = {ok(200, kCapsOn), ok(404, "{}")};
    rig.http.on_get = [&rig] {
        MpConfig other = Rig::config();
        other.companion_port = 27999;
        rig.svc.set_companion(other);
    };
    rig.svc.tick(rig.now += 1);
    CHECK(!rig.svc.view().caps.known);
    rig.svc.tick(rig.now += 1);  // asked again at once, at the new address
    CHECK_EQ(rig.http.sent.back().port, 27999u);
    CHECK(!rig.svc.view().caps_error.empty());
}
