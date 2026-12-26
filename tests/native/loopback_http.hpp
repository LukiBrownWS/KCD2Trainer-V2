// A small HTTP server on the loopback interface for tests of the real transport (WinHTTP): several requests, a
// handler that decides per request what the "companion" does - answer, stay silent, hang up, reset - and a port
// that can be reused after stop(), so a companion restart can be played.
#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace kt_test {

struct LoopbackAction {
    enum class Kind { Reply, Silent, Close, Reset, Garbage } kind = Kind::Reply;
    std::string bytes;  // Reply: the whole HTTP reply; Garbage: bytes that are not HTTP

    static LoopbackAction reply(std::string raw) { return {Kind::Reply, std::move(raw)}; }
    static LoopbackAction json(int status, const std::string& body) {
        return reply("HTTP/1.1 " + std::to_string(status) + (status == 200 ? " OK" : " X") +
                     "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) +
                     "\r\nConnection: close\r\n\r\n" + body);
    }
    static LoopbackAction silent() { return {Kind::Silent, {}}; }
    static LoopbackAction close() { return {Kind::Close, {}}; }
    static LoopbackAction reset() { return {Kind::Reset, {}}; }
    static LoopbackAction garbage(std::string raw) { return {Kind::Garbage, std::move(raw)}; }
};

class LoopbackServer {
public:
    // The request head (request line and headers) in; what to do out.
    using Handler = std::function<LoopbackAction(const std::string& head)>;

    explicit LoopbackServer(Handler handler, std::uint16_t port = 0) : handler_(std::move(handler)) {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(port);
        if (bind(listener_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
            ok_ = false;
            return;
        }
        int len = sizeof(addr);
        getsockname(listener_, reinterpret_cast<sockaddr*>(&addr), &len);
        port_ = ntohs(addr.sin_port);
        listen(listener_, 8);
        thread_ = std::thread([this] { accept_loop(); });
    }
    ~LoopbackServer() {
        stop();
        WSACleanup();
    }
    LoopbackServer(const LoopbackServer&) = delete;
    LoopbackServer& operator=(const LoopbackServer&) = delete;

    bool listening() const { return ok_; }
    std::uint16_t port() const { return port_; }

    // Closes the listener and every connection still open; the port is free again afterwards.
    void stop() {
        if (stopped_.exchange(true)) return;
        if (listener_ != INVALID_SOCKET) closesocket(listener_);
        if (thread_.joinable()) thread_.join();
        std::vector<std::thread> workers;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            workers.swap(workers_);
        }
        for (auto& w : workers) w.join();
    }

    std::vector<std::string> requests() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return requests_;
    }

private:
    void accept_loop() {
        while (!stopped_.load()) {
            fd_set set;
            FD_ZERO(&set);
            FD_SET(listener_, &set);
            timeval tv{0, 50000};
            if (select(0, &set, nullptr, nullptr, &tv) <= 0) continue;
            SOCKET c = accept(listener_, nullptr, nullptr);
            if (c == INVALID_SOCKET) continue;
            std::lock_guard<std::mutex> lock(mutex_);
            workers_.emplace_back([this, c] { serve(c); });
        }
    }

    void serve(SOCKET c) {
        char buf[4096];
        std::string head;
        while (head.find("\r\n\r\n") == std::string::npos && !stopped_.load()) {
            const int n = recv(c, buf, sizeof(buf), 0);
            if (n <= 0) {
                closesocket(c);
                return;
            }
            head.append(buf, n);
        }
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
        {
            std::lock_guard<std::mutex> lock(mutex_);
            requests_.push_back(head);
        }
        const LoopbackAction a = handler_ ? handler_(head) : LoopbackAction::close();
        switch (a.kind) {
            case LoopbackAction::Kind::Reply:
            case LoopbackAction::Kind::Garbage:
                send(c, a.bytes.data(), static_cast<int>(a.bytes.size()), 0);
                break;
            case LoopbackAction::Kind::Silent:  // hold the connection until the client gives up or the server stops
                while (!stopped_.load()) {
                    u_long avail = 0;
                    fd_set set;
                    FD_ZERO(&set);
                    FD_SET(c, &set);
                    timeval tv{0, 50000};
                    if (select(0, &set, nullptr, nullptr, &tv) > 0 && recv(c, buf, sizeof(buf), 0) <= 0) break;
                    (void)avail;
                }
                break;
            case LoopbackAction::Kind::Close: break;
            case LoopbackAction::Kind::Reset: {
                linger l{1, 0};  // closesocket sends RST instead of FIN
                setsockopt(c, SOL_SOCKET, SO_LINGER, reinterpret_cast<const char*>(&l), sizeof(l));
                break;
            }
        }
        closesocket(c);
    }

    Handler handler_;
    SOCKET listener_ = INVALID_SOCKET;
    std::uint16_t port_ = 0;
    bool ok_ = true;
    std::atomic<bool> stopped_{false};
    std::thread thread_;
    mutable std::mutex mutex_;
    std::vector<std::thread> workers_;
    std::vector<std::string> requests_;
};

// A port nothing listens on: bound by a server that is already gone.
inline std::uint16_t free_closed_port() {
    LoopbackServer gone(nullptr);
    return gone.port();
}

}  // namespace kt_test
#endif
