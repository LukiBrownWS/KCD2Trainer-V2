// Real WinHTTP against a real loopback socket (no game, no network beyond 127.0.0.1): proves the
// transport layer the MP poller uses actually speaks HTTP, sends the link header and enforces its limits.
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
#include <string>
#include <thread>

#include "net/winhttp_client.hpp"
#include "test.hpp"

namespace {

// Accepts exactly one connection, records the request head, replies with `reply` verbatim.
class OneShotServer {
public:
    explicit OneShotServer(std::string reply) : reply_(std::move(reply)) {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        bind(listener_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        int len = sizeof(addr);
        getsockname(listener_, reinterpret_cast<sockaddr*>(&addr), &len);
        port_ = ntohs(addr.sin_port);
        listen(listener_, 1);
        thread_ = std::thread([this] {
            SOCKET c = accept(listener_, nullptr, nullptr);
            if (c == INVALID_SOCKET) return;
            char buf[4096];
            std::string head;
            while (head.find("\r\n\r\n") == std::string::npos) {
                const int n = recv(c, buf, sizeof(buf), 0);
                if (n <= 0) break;
                head.append(buf, n);
            }
            // read a body of Content-Length bytes too (POST tests)
            const auto cl = head.find("Content-Length: ");
            const auto end = head.find("\r\n\r\n");
            if (cl != std::string::npos && end != std::string::npos) {
                const std::size_t want = std::stoul(head.substr(cl + 16));
                while (head.size() < end + 4 + want) {
                    const int n = recv(c, buf, sizeof(buf), 0);
                    if (n <= 0) break;
                    head.append(buf, n);
                }
            }
            request_ = head;
            if (!reply_.empty()) send(c, reply_.data(), static_cast<int>(reply_.size()), 0);
            else Sleep(1500);  // never answer: lets the client's timeout fire
            closesocket(c);
        });
    }
    ~OneShotServer() {
        closesocket(listener_);
        if (thread_.joinable()) thread_.join();
        WSACleanup();
    }
    std::uint16_t port() const { return port_; }
    std::string request() {
        if (thread_.joinable()) thread_.join();
        return request_;
    }

private:
    std::string reply_;
    SOCKET listener_ = INVALID_SOCKET;
    std::uint16_t port_ = 0;
    std::thread thread_;
    std::string request_;
};

}  // namespace

TEST(winhttp_client_gets_body_status_and_sends_headers) {
    OneShotServer server("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 11\r\n"
                         "Connection: close\r\n\r\n{\"ok\":true}");
    kt::net::WinHttpClient client;
    const auto r = client.get("127.0.0.1", server.port(), "/kt/v1/vitals", {{"X-KT-Link", "01Z0ZABJPX"}}, 3000);
    CHECK(r.transport_ok);
    CHECK_EQ(r.status, 200);
    CHECK_EQ(r.body, std::string("{\"ok\":true}"));
    const std::string req = server.request();
    CHECK(req.find("GET /kt/v1/vitals HTTP/1.1") == 0);
    CHECK(req.find("X-KT-Link: 01Z0ZABJPX") != std::string::npos);
}

TEST(winhttp_client_reports_non_200_status) {
    OneShotServer server("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    kt::net::WinHttpClient client;
    const auto r = client.get("127.0.0.1", server.port(), "/", {}, 3000);
    CHECK(r.transport_ok);
    CHECK_EQ(r.status, 503);
}

TEST(winhttp_client_times_out) {
    OneShotServer server("");
    kt::net::WinHttpClient client;
    const auto r = client.get("127.0.0.1", server.port(), "/", {}, 500);
    CHECK(!r.transport_ok);
    CHECK(!r.error.empty());
    CHECK(!r.not_sent);  // connected and sent, only the answer is missing
}

TEST(winhttp_client_knows_that_nothing_was_sent_without_a_connection) {
    std::uint16_t port;
    {
        OneShotServer gone("x");
        port = gone.port();
    }
    kt::net::WinHttpClient client;
    for (const int timeout : {300, 5000}) {  // the connection attempt times out / is refused
        const auto r = client.post("127.0.0.1", port, "/kt/v1/grant", {}, "{}", timeout);
        CHECK(!r.transport_ok);
        CHECK(r.not_sent);
    }
}

TEST(winhttp_client_refuses_oversized_body) {
    const std::string body(kt::net::kMaxHttpBodyBytes + 10, 'a');
    OneShotServer server("HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) +
                         "\r\nConnection: close\r\n\r\n" + body);
    kt::net::WinHttpClient client;
    const auto r = client.get("127.0.0.1", server.port(), "/", {}, 3000);
    CHECK(!r.transport_ok);
    CHECK(r.error.find("large") != std::string::npos);
}

TEST(winhttp_client_does_not_follow_redirects) {
    OneShotServer server("HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:1/elsewhere\r\nContent-Length: 0\r\n"
                         "Connection: close\r\n\r\n");
    kt::net::WinHttpClient client;
    const auto r = client.get("127.0.0.1", server.port(), "/", {{"X-KT-Link", "01Z0ZABJPX"}}, 3000);
    CHECK(r.transport_ok);
    CHECK_EQ(r.status, 302);  // reported as-is, the link header is never carried to another host
}

TEST(winhttp_client_posts_a_json_body) {
    OneShotServer server("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}");
    kt::net::WinHttpClient client;
    const std::string body = R"({"v":1,"item":"x"})";
    const auto r = client.post("127.0.0.1", server.port(), "/kt/v1/grant", {{"X-KT-Link", "01Z0ZABJPX"}}, body, 3000);
    CHECK(r.transport_ok);
    CHECK_EQ(r.status, 200);
    const std::string req = server.request();
    CHECK(req.find("POST /kt/v1/grant HTTP/1.1") == 0);
    CHECK(req.find("Content-Type: application/json") != std::string::npos);
    CHECK(req.find("Content-Length: 18") != std::string::npos);
    CHECK(req.size() >= body.size() && req.compare(req.size() - body.size(), body.size(), body) == 0);
}

TEST(winhttp_client_connection_refused) {
    kt::net::WinHttpClient client;
    const auto r = client.get("127.0.0.1", 1, "/", {}, 1000);  // nothing listens on TCP 1
    CHECK(!r.transport_ok);
    CHECK(!r.error.empty());
}
#endif
