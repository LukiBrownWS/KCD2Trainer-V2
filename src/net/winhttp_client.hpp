// IHttpClient over WinHTTP (winhttp.dll, a stock Windows system DLL). Plain HTTP only - both
// endpoints it is used for (KCD:MP's http_status and the kt_vitals companion) are plain HTTP.
#pragma once
#include "net/http_client.hpp"

namespace kt::net {

class WinHttpClient final : public IHttpClient {
public:
    WinHttpClient();
    ~WinHttpClient() override;
    WinHttpClient(const WinHttpClient&) = delete;
    WinHttpClient& operator=(const WinHttpClient&) = delete;

    HttpResponse get(const std::string& host, std::uint16_t port, const std::string& path,
                     const std::vector<HttpHeader>& headers, int timeout_ms) override;
    HttpResponse post(const std::string& host, std::uint16_t port, const std::string& path,
                      const std::vector<HttpHeader>& headers, const std::string& json_body, int timeout_ms) override;

private:
    HttpResponse send(const wchar_t* method, const std::string& host, std::uint16_t port, const std::string& path,
                      const std::vector<HttpHeader>& headers, const std::string* body, int timeout_ms);
    void* session_ = nullptr;  // HINTERNET
};

}  // namespace kt::net
