// Network diagnostics for the KCD:MP layer (ITEM-NET-1). A read-only observer of the trainer's own
// HTTP traffic to the KCD:MP server's documented http_status endpoint and the server operator's
// companion (kt_vitals / kt_grant). It records nothing the trainer does not already send; it adds no
// request of its own and never branches game behaviour on what it sees. Its purpose is the reproducible
// 0.54.0 real-client test: a single rolling record of what went over the wire (path, HTTP status,
// WinHTTP error number, round-trip) that the test procedure can read back from the log.
//
//  NetExchange             one completed (or failed) HTTP call: what was asked and what came back
//  NetDiagnostics          a thread-safe ring buffer of the most recent exchanges, plus running totals
//  DiagnosticsHttpClient    an IHttpClient decorator: times every get()/post() of an inner client and
//                           records it, so the poller and the grant service are observed without either
//                           of them knowing about diagnostics (one recorder shared by both).
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "net/http_client.hpp"

namespace kt::net {

// One HTTP call the trainer made to a server or companion. Personal data is never put here: the path and
// host are server-side, the link code travels in a header that is not recorded.
struct NetExchange {
    std::string method;        // "GET" or "POST"
    std::string host;          // the host asked (server or companion), never the player's name
    std::uint16_t port = 0;
    std::string path;          // "/", "/kt/v1/capabilities", "/kt/v1/grant", ...
    bool transport_ok = false; // a complete HTTP answer arrived (any status)
    int status = 0;            // HTTP status when transport_ok, else 0
    int error_code = 0;        // the WinHTTP/Win32 error number when !transport_ok (0 = none recorded)
    bool not_sent = false;     // certain not one byte of the request left (no connection was made)
    long long round_trip_ms = -1;  // wall time the call took, -1 when no clock was available
    std::size_t response_bytes = 0;
    double when = 0.0;         // the recorder's clock reading when the call returned (seconds, monotonic)
};

// A rolling view of the most recent network activity, for the log and the 0.54.0 test procedure.
struct NetDiagnosticsSnapshot {
    std::vector<NetExchange> recent;  // newest first, at most capacity()
    unsigned total = 0;               // every call ever recorded
    unsigned transport_failures = 0;  // calls that got no complete HTTP answer
    unsigned http_ok = 0;             // calls that answered 2xx
    unsigned http_error = 0;          // calls that answered a non-2xx status
    int last_error_code = 0;          // the WinHTTP number of the most recent transport failure (0 = none)
    long long last_round_trip_ms = -1;  // the most recent call's round-trip
};

// Thread-safe. The worker thread (poller, grant) records; the UI / log thread reads snapshots.
class NetDiagnostics {
public:
    static constexpr std::size_t kCapacity = 64;

    void record(const NetExchange& e);
    NetDiagnosticsSnapshot snapshot() const;
    void clear();

    // A one-line, human-readable summary of an exchange for the log (no personal data).
    static std::string format_line(const NetExchange& e);

private:
    mutable std::mutex mutex_;
    std::vector<NetExchange> ring_;  // size <= kCapacity, oldest at front
    std::size_t start_ = 0;          // index of the oldest entry once the ring is full
    unsigned total_ = 0;
    unsigned transport_failures_ = 0;
    unsigned http_ok_ = 0;
    unsigned http_error_ = 0;
    int last_error_code_ = 0;
    long long last_round_trip_ms_ = -1;
};

// Wraps any IHttpClient, times each call, and records a NetExchange. Delegates unchanged bytes both ways,
// so behaviour is identical to the inner client - only observation is added. Never throws beyond what the
// inner client does (the inner contract is "must never throw").
class DiagnosticsHttpClient final : public IHttpClient {
public:
    using Clock = std::function<double()>;  // seconds, monotonic; defaults to steady_clock
    DiagnosticsHttpClient(IHttpClient& inner, NetDiagnostics& diag, Clock clock = nullptr);

    HttpResponse get(const std::string& host, std::uint16_t port, const std::string& path,
                     const std::vector<HttpHeader>& headers, int timeout_ms) override;
    HttpResponse post(const std::string& host, std::uint16_t port, const std::string& path,
                      const std::vector<HttpHeader>& headers, const std::string& json_body, int timeout_ms) override;

private:
    NetExchange observe(const char* method, const std::string& host, std::uint16_t port, const std::string& path,
                        double start, const HttpResponse& r) const;

    IHttpClient& inner_;
    NetDiagnostics& diag_;
    Clock clock_;
};

}  // namespace kt::net
