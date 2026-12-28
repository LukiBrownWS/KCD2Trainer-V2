// Network diagnostics (ITEM-NET-1): unit tests of the recorder and the IHttpClient decorator, against a
// fake HTTP client. These are mock tests, not tests against a real server.
#include "test.hpp"

#include <string>
#include <vector>

#include "net/net_diagnostics.hpp"

using namespace kt;
using namespace kt::net;

namespace {

// A fake client that answers from a scripted queue and remembers what it was asked. A fixed clock lets a
// test assert the recorded round-trip exactly.
class FakeHttp final : public IHttpClient {
public:
    HttpResponse get(const std::string& host, std::uint16_t port, const std::string& path,
                     const std::vector<HttpHeader>&, int) override {
        last_host = host;
        last_port = port;
        last_path = path;
        return pop();
    }
    HttpResponse post(const std::string& host, std::uint16_t port, const std::string& path,
                      const std::vector<HttpHeader>&, const std::string& body, int) override {
        last_host = host;
        last_port = port;
        last_path = path;
        last_body = body;
        ++posts;
        return pop();
    }
    std::vector<HttpResponse> queue;
    std::string last_host, last_path, last_body;
    std::uint16_t last_port = 0;
    int posts = 0;

private:
    std::size_t i_ = 0;
    HttpResponse pop() {
        if (queue.empty()) return {false, 0, "", "nothing scripted"};
        const HttpResponse r = queue[i_ < queue.size() ? i_ : queue.size() - 1];
        if (i_ + 1 < queue.size()) ++i_;
        return r;
    }
};

HttpResponse ok(int status, const std::string& body) { return {true, status, body, ""}; }
HttpResponse fail(int code, bool not_sent = false) {
    HttpResponse r{false, 0, "", "boom (" + std::to_string(code) + ")"};
    r.error_code = code;
    r.not_sent = not_sent;
    return r;
}

}  // namespace

TEST(net_diag_records_a_successful_call) {
    NetDiagnostics diag;
    NetExchange e;
    e.method = "GET";
    e.host = "127.0.0.1";
    e.port = 7777;
    e.path = "/";
    e.transport_ok = true;
    e.status = 200;
    e.response_bytes = 42;
    e.round_trip_ms = 12;
    diag.record(e);

    const NetDiagnosticsSnapshot s = diag.snapshot();
    CHECK_EQ(s.total, 1u);
    CHECK_EQ(s.http_ok, 1u);
    CHECK_EQ(s.http_error, 0u);
    CHECK_EQ(s.transport_failures, 0u);
    CHECK_EQ(s.last_round_trip_ms, 12);
    CHECK_EQ(s.recent.size(), std::size_t{1});
    CHECK_EQ(s.recent.front().status, 200);
}

TEST(net_diag_classifies_http_error_and_transport_failure) {
    NetDiagnostics diag;
    NetExchange http_err;
    http_err.transport_ok = true;
    http_err.status = 503;
    diag.record(http_err);
    NetExchange no_answer;
    no_answer.transport_ok = false;
    no_answer.error_code = 12029;
    diag.record(no_answer);

    const NetDiagnosticsSnapshot s = diag.snapshot();
    CHECK_EQ(s.total, 2u);
    CHECK_EQ(s.http_ok, 0u);
    CHECK_EQ(s.http_error, 1u);
    CHECK_EQ(s.transport_failures, 1u);
    CHECK_EQ(s.last_error_code, 12029);
}

TEST(net_diag_ring_keeps_newest_and_caps_size) {
    NetDiagnostics diag;
    const unsigned n = NetDiagnostics::kCapacity + 10;
    for (unsigned i = 0; i < n; ++i) {
        NetExchange e;
        e.transport_ok = true;
        e.status = 200;
        e.path = "/" + std::to_string(i);
        diag.record(e);
    }
    const NetDiagnosticsSnapshot s = diag.snapshot();
    CHECK_EQ(s.total, n);  // the running total counts everything
    CHECK_EQ(s.recent.size(), NetDiagnostics::kCapacity);  // but only the last kCapacity are kept
    CHECK_EQ(s.recent.front().path, std::string("/") + std::to_string(n - 1));  // newest first
    CHECK_EQ(s.recent.back().path, std::string("/") + std::to_string(n - NetDiagnostics::kCapacity));
}

TEST(net_diag_clear_resets_everything) {
    NetDiagnostics diag;
    NetExchange e;
    e.transport_ok = true;
    e.status = 200;
    diag.record(e);
    diag.clear();
    const NetDiagnosticsSnapshot s = diag.snapshot();
    CHECK_EQ(s.total, 0u);
    CHECK_EQ(s.recent.size(), std::size_t{0});
    CHECK_EQ(s.last_round_trip_ms, -1);
}

TEST(diag_client_forwards_bytes_and_records_get) {
    FakeHttp fake;
    fake.queue.push_back(ok(200, "hello"));
    NetDiagnostics diag;
    double t = 1000.0;
    DiagnosticsHttpClient client(fake, diag, [&t] { return t; });

    const HttpResponse r = client.get("host.example", 7777, "/", {}, 2000);
    CHECK(r.transport_ok);
    CHECK_EQ(r.status, 200);
    CHECK_EQ(r.body, std::string("hello"));  // bytes pass through unchanged
    CHECK_EQ(fake.last_host, std::string("host.example"));
    CHECK_EQ(fake.last_path, std::string("/"));

    const NetDiagnosticsSnapshot s = diag.snapshot();
    CHECK_EQ(s.total, 1u);
    CHECK_EQ(s.recent.front().method, std::string("GET"));
    CHECK_EQ(s.recent.front().host, std::string("host.example"));
    CHECK_EQ(s.recent.front().port, std::uint16_t{7777});
    CHECK_EQ(s.recent.front().response_bytes, std::size_t{5});
}

TEST(diag_client_times_the_call_with_the_clock) {
    FakeHttp fake;
    fake.queue.push_back(ok(200, ""));
    NetDiagnostics diag;
    double t = 10.0;
    // get() reads the clock at start (10.0) and once the call returns; advance it in between.
    DiagnosticsHttpClient client(fake, diag, [&t] {
        const double now = t;
        t += 0.25;  // every read moves 250 ms; start+end => 250 ms recorded
        return now;
    });
    client.get("h", 1, "/", {}, 100);
    const NetDiagnosticsSnapshot s = diag.snapshot();
    CHECK_EQ(s.recent.front().round_trip_ms, 250);
}

TEST(diag_client_records_a_failed_post_with_its_error_code) {
    FakeHttp fake;
    fake.queue.push_back(fail(12029, /*not_sent=*/true));
    NetDiagnostics diag;
    DiagnosticsHttpClient client(fake, diag, [] { return 0.0; });

    const HttpResponse r = client.post("h", 2, "/kt/v1/grant", {}, "{\"v\":1}", 100);
    CHECK(!r.transport_ok);
    CHECK_EQ(fake.posts, 1);
    CHECK_EQ(fake.last_body, std::string("{\"v\":1}"));  // body forwarded unchanged

    const NetDiagnosticsSnapshot s = diag.snapshot();
    CHECK_EQ(s.transport_failures, 1u);
    CHECK_EQ(s.last_error_code, 12029);
    CHECK_EQ(s.recent.front().method, std::string("POST"));
    CHECK(s.recent.front().not_sent);
    CHECK_EQ(s.recent.front().path, std::string("/kt/v1/grant"));
}

TEST(net_diag_format_line_mentions_path_status_and_error) {
    NetExchange okx;
    okx.method = "GET";
    okx.host = "127.0.0.1";
    okx.port = 7777;
    okx.path = "/kt/v1/capabilities";
    okx.transport_ok = true;
    okx.status = 200;
    okx.response_bytes = 128;
    okx.round_trip_ms = 7;
    const std::string line_ok = NetDiagnostics::format_line(okx);
    CHECK(line_ok.find("/kt/v1/capabilities") != std::string::npos);
    CHECK(line_ok.find("HTTP 200") != std::string::npos);
    CHECK(line_ok.find("7 ms") != std::string::npos);

    NetExchange bad;
    bad.method = "POST";
    bad.host = "127.0.0.1";
    bad.port = 7777;
    bad.path = "/kt/v1/grant";
    bad.transport_ok = false;
    bad.error_code = 12002;
    const std::string line_bad = NetDiagnostics::format_line(bad);
    CHECK(line_bad.find("no answer") != std::string::npos);
    CHECK(line_bad.find("err 12002") != std::string::npos);
}
