#include "net/net_diagnostics.hpp"

#include <chrono>

namespace kt::net {

void NetDiagnostics::record(const NetExchange& e) {
    std::lock_guard<std::mutex> lock(mutex_);
    ++total_;
    if (!e.transport_ok) {
        ++transport_failures_;
        last_error_code_ = e.error_code;
    } else if (e.status >= 200 && e.status < 300) {
        ++http_ok_;
    } else {
        ++http_error_;
    }
    last_round_trip_ms_ = e.round_trip_ms;
    if (ring_.size() < kCapacity) {
        ring_.push_back(e);
    } else {
        ring_[start_] = e;
        start_ = (start_ + 1) % kCapacity;
    }
}

NetDiagnosticsSnapshot NetDiagnostics::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    NetDiagnosticsSnapshot s;
    s.total = total_;
    s.transport_failures = transport_failures_;
    s.http_ok = http_ok_;
    s.http_error = http_error_;
    s.last_error_code = last_error_code_;
    s.last_round_trip_ms = last_round_trip_ms_;
    s.recent.reserve(ring_.size());
    // Newest first: walk the ring backwards from the most recently written slot.
    for (std::size_t i = 0; i < ring_.size(); ++i) {
        const std::size_t idx = (start_ + ring_.size() - 1 - i) % ring_.size();
        s.recent.push_back(ring_[idx]);
    }
    return s;
}

void NetDiagnostics::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    ring_.clear();
    start_ = 0;
    total_ = 0;
    transport_failures_ = 0;
    http_ok_ = 0;
    http_error_ = 0;
    last_error_code_ = 0;
    last_round_trip_ms_ = -1;
}

std::string NetDiagnostics::format_line(const NetExchange& e) {
    std::string out = "net: " + e.method + " " + (e.host.empty() ? std::string("?") : e.host) + ":" +
                      std::to_string(e.port) + e.path + " -> ";
    if (e.transport_ok) {
        out += "HTTP " + std::to_string(e.status) + " (" + std::to_string(e.response_bytes) + " B)";
    } else {
        out += "no answer";
        if (e.error_code) out += " [err " + std::to_string(e.error_code) + "]";
        if (e.not_sent) out += " (not sent)";
    }
    if (e.round_trip_ms >= 0) out += ", " + std::to_string(e.round_trip_ms) + " ms";
    return out;
}

DiagnosticsHttpClient::DiagnosticsHttpClient(IHttpClient& inner, NetDiagnostics& diag, Clock clock)
    : inner_(inner),
      diag_(diag),
      clock_(clock ? std::move(clock) : Clock([] {
          return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
      })) {}

NetExchange DiagnosticsHttpClient::observe(const char* method, const std::string& host, std::uint16_t port,
                                           const std::string& path, double start, const HttpResponse& r) const {
    NetExchange e;
    e.method = method;
    e.host = host;
    e.port = port;
    e.path = path;
    e.transport_ok = r.transport_ok;
    e.status = r.status;
    e.error_code = r.error_code;
    e.not_sent = r.not_sent;
    e.response_bytes = r.body.size();
    const double end = clock_ ? clock_() : start;
    e.when = end;
    e.round_trip_ms = (end >= start) ? static_cast<long long>((end - start) * 1000.0 + 0.5) : -1;
    return e;
}

HttpResponse DiagnosticsHttpClient::get(const std::string& host, std::uint16_t port, const std::string& path,
                                        const std::vector<HttpHeader>& headers, int timeout_ms) {
    const double start = clock_ ? clock_() : 0.0;
    HttpResponse r = inner_.get(host, port, path, headers, timeout_ms);
    diag_.record(observe("GET", host, port, path, start, r));
    return r;
}

HttpResponse DiagnosticsHttpClient::post(const std::string& host, std::uint16_t port, const std::string& path,
                                         const std::vector<HttpHeader>& headers, const std::string& json_body,
                                         int timeout_ms) {
    const double start = clock_ ? clock_() : 0.0;
    HttpResponse r = inner_.post(host, port, path, headers, json_body, timeout_ms);
    diag_.record(observe("POST", host, port, path, start, r));
    return r;
}

}  // namespace kt::net
