// Why the kt_vitals companion gave no usable answer - one cause, one code, one description. The trainer used to say
// "companion nie odpowiada" for everything; the player (and the log) now learn which of these it is, which host and
// port were asked and where that host came from (the settings, or the server's own -KcdMp_connect address).
// Pure: the transport that fails (net/winhttp_client) and the pollers that ask (data/) sit above this.
//
//   timeout         no connection in time (WinHTTP 12002 before anything was sent): a firewalled or unreachable port
//   no_reply        connected, request sent, no answer in time: something listens but does not answer
//   refused         the machine is up and nothing listens on the port (12029)
//   bad_host        the host name does not exist or is not a valid address (12007, 12005)
//   connection_lost the connection was reset or closed mid-request (12030, 12031)
//   other_service   something answers that is not the companion (no companion JSON, or not even HTTP: 12152)
//   no_grant_module the companion answers but has no kt_grant (or is too old to have it)
//   transport_error any other transport failure; the technical detail says which
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace kt {

enum class CompanionCause {
    Timeout,
    NoReply,
    Refused,
    BadHost,
    ConnectionLost,
    OtherService,
    NoGrantModule,
    TransportError,
};

// Where the host that was asked comes from.
enum class CompanionHostSource {
    Setting,        // typed in the trainer's settings (the companion field on the Status page)
    ServerAddress,  // the server's own address from -KcdMp_connect
    Argument,       // a command-line argument of the standalone Item Giver
};

struct CompanionWhere {
    std::string host;
    CompanionHostSource source = CompanionHostSource::ServerAddress;
    std::uint16_t port = 0;
};

// What a failed request looked like, as plain data (net::HttpResponse is a layer above).
struct CompanionTransport {
    int error_code = 0;             // the WinHTTP / Win32 error number; 0 = not recorded (see error_text)
    std::string_view error_text;    // "WinHttpSendRequest failed (12002)": the number is read from here when error_code is 0
    bool not_sent = false;          // certain that no connection was made, so nothing left
};

const char* companion_cause_code(CompanionCause cause);
CompanionCause classify_companion_transport(const CompanionTransport& failure);

// True when the body is a JSON object with a numeric "v" - every answer the companion gives, errors included.
// Anything else on the companion's port is another service.
bool looks_like_companion_reply(std::string_view body);

// The description, ending with " (detail)" when a technical detail is given.
std::string companion_cause_text(CompanionCause cause, const CompanionWhere& where, std::string_view detail);

// A reason from companion_cause_text without its trailing " (detail)"; any other reason unchanged. Two probes that
// found the same cause on the same host and port have the same core, whatever each one's detail says.
std::string companion_reason_core(std::string_view reason);

}  // namespace kt
