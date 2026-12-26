#include "net/winhttp_client.hpp"

#include <windows.h>
#include <winhttp.h>

#include <atomic>

namespace kt::net {
namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// Records which WinHTTP call failed and its error number, so a caller can classify the failure without parsing
// the text. Reads the last error first: nothing may touch it before.
void fail(HttpResponse& r, const char* what) {
    const DWORD code = GetLastError();
    r.error = std::string(what) + " failed (" + std::to_string(code) + ")";
    r.error_code = static_cast<int>(code);
}

struct Handle {
    HINTERNET h = nullptr;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
};

// Runs once a connection exists and the request starts to leave; a connection that is never made does
// not get here. WinHTTP's error number alone cannot tell: 12002 is both "no connection" and "no answer".
void CALLBACK on_sending(HINTERNET, DWORD_PTR context, DWORD status, LPVOID, DWORD) {
    if (context && status == WINHTTP_CALLBACK_STATUS_SENDING_REQUEST)
        reinterpret_cast<std::atomic<bool>*>(context)->store(true);
}

}  // namespace

WinHttpClient::WinHttpClient() {
    session_ = WinHttpOpen(L"KCD2Trainer-V2", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                           WINHTTP_NO_PROXY_BYPASS, 0);
}

WinHttpClient::~WinHttpClient() {
    if (session_) WinHttpCloseHandle(static_cast<HINTERNET>(session_));
}

HttpResponse WinHttpClient::get(const std::string& host, std::uint16_t port, const std::string& path,
                                const std::vector<HttpHeader>& headers, int timeout_ms) {
    return send(L"GET", host, port, path, headers, nullptr, timeout_ms);
}

HttpResponse WinHttpClient::post(const std::string& host, std::uint16_t port, const std::string& path,
                                 const std::vector<HttpHeader>& headers, const std::string& json_body, int timeout_ms) {
    return send(L"POST", host, port, path, headers, &json_body, timeout_ms);
}

HttpResponse WinHttpClient::send(const wchar_t* method, const std::string& host, std::uint16_t port,
                                 const std::string& path, const std::vector<HttpHeader>& headers,
                                 const std::string* body, int timeout_ms) {
    HttpResponse r;
    if (!session_) {
        r.error = "WinHttpOpen failed";
        return r;
    }
    WinHttpSetTimeouts(static_cast<HINTERNET>(session_), timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    Handle connect{WinHttpConnect(static_cast<HINTERNET>(session_), widen(host).c_str(), port, 0)};
    if (!connect.h) {
        fail(r, "WinHttpConnect");
        return r;
    }
    std::atomic<bool> sending{false};  // outlives the request handle below
    Handle request{WinHttpOpenRequest(connect.h, method, widen(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, 0)};
    if (!request.h) {
        fail(r, "WinHttpOpenRequest");
        return r;
    }
    WinHttpSetTimeouts(request.h, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    // Never follow redirects: a hostile status endpoint must not be able to point this GET (and
    // the vitals request's X-KT-Link header) at another host. A 3xx is reported as-is.
    DWORD disable = WINHTTP_DISABLE_REDIRECTS;
    if (!WinHttpSetOption(request.h, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable))) {
        fail(r, "WinHttpSetOption(DISABLE_REDIRECTS)");  // fail closed
        return r;
    }
    std::wstring head;
    for (const auto& h : headers) head += widen(h.name) + L": " + widen(h.value) + L"\r\n";
    if (body) head += L"Content-Type: application/json\r\n";
    if (body && body->size() > kMaxHttpBodyBytes) {
        r.error = "request body too large";
        return r;
    }
    const bool watched = WinHttpSetStatusCallback(request.h, on_sending, WINHTTP_CALLBACK_FLAG_SEND_REQUEST, 0) !=
                         WINHTTP_INVALID_STATUS_CALLBACK;
    void* data = body ? const_cast<char*>(body->data()) : WINHTTP_NO_REQUEST_DATA;
    const DWORD data_len = body ? static_cast<DWORD>(body->size()) : 0;
    if (!WinHttpSendRequest(request.h, head.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : head.c_str(),
                            head.empty() ? 0 : static_cast<DWORD>(-1L), data, data_len, data_len,
                            reinterpret_cast<DWORD_PTR>(&sending))) {
        fail(r, "WinHttpSendRequest");
        r.not_sent = watched && !sending.load();
        return r;
    }
    if (!WinHttpReceiveResponse(request.h, nullptr)) {
        fail(r, "WinHttpReceiveResponse");
        return r;
    }
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) {
        fail(r, "WinHttpQueryHeaders");
        return r;
    }
    std::string reply;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.h, &available)) {
            fail(r, "WinHttpQueryDataAvailable");
            return r;
        }
        if (available == 0) break;
        if (reply.size() + available > kMaxHttpBodyBytes) {
            r.error = "response body too large (limit " + std::to_string(kMaxHttpBodyBytes) + " bytes)";
            return r;
        }
        std::string chunk(available, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request.h, chunk.data(), available, &read)) {
            fail(r, "WinHttpReadData");
            return r;
        }
        reply.append(chunk.data(), read);
    }
    r.transport_ok = true;
    r.status = static_cast<int>(status);
    r.body = std::move(reply);
    return r;
}

}  // namespace kt::net
