// The transport seam of the multiplayer layer: the poller only ever talks to this interface, so it
// is integration-tested against a fake (tests/native/test_mp_poller.cpp) and runs against
// WinHttpClient in the game.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace kt::net {

constexpr std::size_t kMaxHttpBodyBytes = 64 * 1024;

struct HttpHeader {
    std::string name;
    std::string value;
};

struct HttpResponse {
    bool transport_ok = false;  // a complete HTTP response arrived (any status code)
    int status = 0;
    std::string body;
    std::string error;  // non-empty whenever !transport_ok
    bool not_sent = false;  // certain that not one byte of the request left (no connection was made)
    int error_code = 0;     // the WinHTTP/Win32 error number behind `error` (0 = none recorded, e.g. a fake client)
};

class IHttpClient {
public:
    virtual ~IHttpClient() = default;
    // Plain-HTTP GET, blocking, never follows redirects. timeout_ms applies PER PHASE (resolve,
    // connect, send, receive, each read), so one call can take a multiple of it. Must never throw.
    virtual HttpResponse get(const std::string& host, std::uint16_t port, const std::string& path,
                             const std::vector<HttpHeader>& headers, int timeout_ms) = 0;
    // Plain-HTTP POST of a JSON body (Content-Type: application/json). Same rules as get(). A client
    // without POST support answers a transport error instead of pretending.
    virtual HttpResponse post(const std::string& /*host*/, std::uint16_t /*port*/, const std::string& /*path*/,
                              const std::vector<HttpHeader>& /*headers*/, const std::string& /*json_body*/,
                              int /*timeout_ms*/) {
        return HttpResponse{false, 0, "", "this HTTP client does not support POST"};
    }
};

}  // namespace kt::net
