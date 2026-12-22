// Item grant (KCD:MP) - unit tests of the pure parts and integration tests of the service against
// a FAKE HTTP client that plays the kt_grant companion. Mock tests, not tests against a real server.
#include "test.hpp"

#include <deque>
#include <string>
#include <vector>

#include "data/mp_item_grant.hpp"
#include "net/json.hpp"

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
        return next(caps);
    }
    net::HttpResponse post(const std::string& host, std::uint16_t port, const std::string& path,
                           const std::vector<net::HttpHeader>& headers, const std::string& body, int) override {
        sent.push_back({"POST", host, path, body, port, headers});
        return next(grants);
    }
    std::vector<Sent> sent;
    std::deque<net::HttpResponse> caps, grants;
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
    static MpConfig config() {
        MpConfig c;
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
    GrantCapabilities caps;  // unknown yet: only the absolute limits apply
    CHECK(validate_grant_request(req(1), caps).empty());
    CHECK(!validate_grant_request(req(0), caps).empty());
    CHECK(!validate_grant_request(req(5001), caps).empty());
    ItemGrantRequest q = req();
    q.quality = 5;
    CHECK(validate_grant_request(q, caps).find("quality") != std::string::npos);
    q = req();
    q.health = 101;
    CHECK(validate_grant_request(q, caps).find("condition") != std::string::npos);
    q = req();
    q.item_id = "not-a-guid";
    CHECK(validate_grant_request(q, caps).find("GUID") != std::string::npos);
    caps.known = true;
    caps.enabled = true;
    caps.max_amount = 50;
    caps.quality = false;
    CHECK(validate_grant_request(req(51), caps).find("50") != std::string::npos);
    q = req();
    q.quality = 2;
    CHECK(validate_grant_request(q, caps).find("quality") != std::string::npos);
    caps.enabled = false;
    caps.message = "the server operator has not enabled item grants";
    CHECK(validate_grant_request(req(), caps).find("not enabled") != std::string::npos);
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
    CHECK(describe_grant_result(g).find("different") != std::string::npos);
    g = interpret_grant_reply(ok(200, granted("ffffffffffffffff", 2)), r);
    CHECK(g.state == GrantState::Unknown);  // a reply for another request is not this request's answer
    g = interpret_grant_reply(ok(403, R"({"v":1,"ok":false,"status":"refused","code":"not_admin","message":"only server admins may add items here"})"), r);
    CHECK(g.state == GrantState::Refused);
    CHECK_EQ(g.code, std::string("not_admin"));
    CHECK(describe_grant_result(g).find("only server admins") != std::string::npos);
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
    CHECK(!c.known && why.find("/kt_link") != std::string::npos);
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
    CHECK(rig.svc.submit(req(51)).find("50") != std::string::npos);
    CHECK(rig.svc.submit(req(0)).find("1") != std::string::npos);
    ItemGrantRequest bad = req();
    bad.item_id = "sword";
    CHECK(!rig.svc.submit(bad).empty());
    rig.run(1);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(0));
}

TEST(grant_service_rejects_duplicates_while_busy_and_too_fast) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.http.grants.push_back(ok(200, granted("00000000000000a1", 1)));
    rig.run(1);
    CHECK(rig.svc.submit(req()).empty());
    CHECK(rig.svc.submit(req()).find("in progress") != std::string::npos);  // double click
    rig.svc.tick(rig.now += 0.1);
    CHECK(rig.svc.submit(req()).find("wait") != std::string::npos);  // right after completion
    rig.now += 2.0;
    rig.http.grants.clear();
    rig.http.grants.push_back(ok(200, granted("00000000000000a2", 1)));
    CHECK(rig.svc.submit(req()).empty());
    rig.run(1);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(2));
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
    CHECK(describe_grant_result(v.current).find("check your inventory") != std::string::npos);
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
    CHECK(describe_grant_result(v.current).find("/kt_link") != std::string::npos);
}

TEST(grant_service_server_refusals_are_shown_with_the_reason) {
    Rig rig;
    rig.http.caps.push_back(ok(200, kCapsOn));
    rig.run(1);
    rig.http.grants.push_back(ok(409, R"({"v":1,"ok":false,"status":"refused","code":"not_in_world","message":"your character is not in the world right now","request_id":"00000000000000a1"})"));
    CHECK(rig.svc.submit(req()).empty());
    rig.run(1);
    CHECK(rig.svc.view().current.state == GrantState::Refused);
    CHECK(describe_grant_result(rig.svc.view().current).find("not in the world") != std::string::npos);
}

TEST(grant_service_unavailable_without_configuration) {
    FakeCompanion http;
    MultiplayerItemGrantService no_port(http, classify_session(true, L"x.exe -KcdMp_connect h:1"), MpConfig{}, "01Z0ZABJPX",
                                        [] { return std::string("0000000000000001"); });
    CHECK(!no_port.view().available);
    CHECK(no_port.view().unavailable_reason.find("companion_port") != std::string::npos);
    CHECK(no_port.submit(req()).find("companion_port") != std::string::npos);
    MpConfig c;
    c.companion_port = 27880;
    MultiplayerItemGrantService no_code(http, classify_session(true, L"x.exe -KcdMp_connect h:1"), c, "",
                                        [] { return std::string("0000000000000001"); });
    CHECK(!no_code.view().available);
    MultiplayerItemGrantService sp(http, classify_session(false, L"x.exe"), c, "01Z0ZABJPX",
                                   [] { return std::string("0000000000000001"); });
    CHECK(!sp.view().available);
    no_port.tick(1);
    CHECK(http.sent.empty());
}

TEST(grant_service_capabilities_disabled_blocks_submit_with_the_operator_reason) {
    Rig rig;
    rig.http.caps.push_back(ok(200, R"({"v":1,"grant":{"enabled":false,"code":"grant_disabled","message":"the server operator has not enabled item grants","max_amount":100}})"));
    rig.run(1);
    CHECK(rig.svc.submit(req()).find("not enabled") != std::string::npos);
    CHECK_EQ(rig.http.posts(), static_cast<std::size_t>(0));
}

TEST(grant_confirmation_text_names_item_amount_and_options) {
    ItemGrantRequest r = req(3);
    r.quality = 4;
    r.health = 80;
    const std::string t = grant_confirmation_text(r, "Henry");
    CHECK(t.find("3") != std::string::npos);
    CHECK(t.find("Hunting Sword") != std::string::npos);
    CHECK(t.find(kSword) != std::string::npos);
    CHECK(t.find("IV") != std::string::npos);
    CHECK(t.find("80") != std::string::npos);
    CHECK(t.find("Henry") != std::string::npos);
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
    CHECK(text.find("NOT confirmed") != std::string::npos);
    CHECK(text.find("Added") == std::string::npos);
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
