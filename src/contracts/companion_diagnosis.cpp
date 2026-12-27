#include "contracts/companion_diagnosis.hpp"

#include "core/json.hpp"

namespace kt {
namespace {

// WinHTTP (winhttp.h) error numbers, spelled out here because this layer does not include the Windows headers.
constexpr int kWinHttpTimeout = 12002;            // ERROR_WINHTTP_TIMEOUT
constexpr int kWinHttpInvalidUrl = 12005;         // ERROR_WINHTTP_INVALID_URL
constexpr int kWinHttpNameNotResolved = 12007;    // ERROR_WINHTTP_NAME_NOT_RESOLVED
constexpr int kWinHttpCannotConnect = 12029;      // ERROR_WINHTTP_CANNOT_CONNECT
constexpr int kWinHttpConnectionError = 12030;    // ERROR_WINHTTP_CONNECTION_ERROR
constexpr int kWinHttpResendRequest = 12031;      // ERROR_WINHTTP_RESEND_REQUEST
constexpr int kWinHttpInvalidServerReply = 12152; // ERROR_WINHTTP_INVALID_SERVER_RESPONSE

// The last "(digits)" in a text: how a transport error is written ("WinHttpSendRequest failed (12002)").
int number_in_text(std::string_view text) {
    int found = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '(') continue;
        std::size_t j = i + 1;
        long value = 0;
        while (j < text.size() && text[j] >= '0' && text[j] <= '9' && value < 100000000) value = value * 10 + (text[j++] - '0');
        if (j > i + 1 && j < text.size() && text[j] == ')') found = static_cast<int>(value);
    }
    return found;
}

const char* source_text(CompanionHostSource s) {
    switch (s) {
        case CompanionHostSource::Setting: return "ustawienie trenera";
        case CompanionHostSource::ServerAddress: return "adres serwera z -KcdMp_connect";
        case CompanionHostSource::Argument: return "argument programu";
    }
    return "?";
}

std::string where_text(const CompanionWhere& w) {
    return "host " + w.host + " (" + source_text(w.source) + "), port TCP " + std::to_string(w.port);
}

// Every description starts with this word; companion_reason_core relies on it.
constexpr const char* kReasonPrefix = "companion ";

}  // namespace

const char* companion_cause_code(CompanionCause cause) {
    switch (cause) {
        case CompanionCause::Timeout: return "timeout";
        case CompanionCause::NoReply: return "no_reply";
        case CompanionCause::Refused: return "refused";
        case CompanionCause::BadHost: return "bad_host";
        case CompanionCause::ConnectionLost: return "connection_lost";
        case CompanionCause::OtherService: return "other_service";
        case CompanionCause::NoGrantModule: return "no_grant_module";
        case CompanionCause::TransportError: return "transport_error";
    }
    return "transport_error";
}

CompanionCause classify_companion_transport(const CompanionTransport& failure) {
    const int code = failure.error_code != 0 ? failure.error_code : number_in_text(failure.error_text);
    switch (code) {
        // WinHTTP says 12002 both for "no connection could be made" and for "connected, no answer"; whether the
        // request ever left (not_sent) tells the two apart.
        case kWinHttpTimeout: return failure.not_sent ? CompanionCause::Timeout : CompanionCause::NoReply;
        case kWinHttpCannotConnect: return CompanionCause::Refused;
        case kWinHttpNameNotResolved:
        case kWinHttpInvalidUrl: return CompanionCause::BadHost;
        case kWinHttpConnectionError:
        case kWinHttpResendRequest: return CompanionCause::ConnectionLost;
        case kWinHttpInvalidServerReply: return CompanionCause::OtherService;
        default: return CompanionCause::TransportError;
    }
}

bool looks_like_companion_reply(std::string_view body) {
    net::JsonValue v;
    std::string err;
    if (!net::parse_json(std::string(body), v, err) || !v.is_object()) return false;
    const net::JsonValue* version = v.get("v");
    return version && version->is_number();
}

std::string companion_cause_text(CompanionCause cause, const CompanionWhere& where, std::string_view detail) {
    const std::string w = where_text(where);
    std::string text;
    switch (cause) {
        case CompanionCause::Timeout:
            text = "companion nie odpowiada – upłynął czas łączenia: " + w +
                   ". Serwer nie przepuszcza połączeń na ten port (zapora, brak przekierowania portu) albo kt_vitals na "
                   "nim nie działa";
            break;
        case CompanionCause::NoReply:
            text = "companion nie odpowiada – połączono, ale nie padła odpowiedź: " + w +
                   ". Port zajmuje usługa, która nie odpowiada na zapytania, albo companion się zawiesił";
            break;
        case CompanionCause::Refused:
            text = "companion odmówił połączenia: " + w +
                   ". Komputer jest osiągalny, ale na tym porcie nic nie nasłuchuje – kt_vitals nie działa na tym "
                   "serwerze albo używa innego portu";
            break;
        case CompanionCause::BadHost:
            text = "companion niedostępny – nie da się ustalić adresu: " + w +
                   ". Nazwa hosta nie istnieje albo jest błędna – popraw adres companiona w ustawieniach";
            break;
        case CompanionCause::ConnectionLost:
            text = "companion zerwał połączenie w trakcie zapytania: " + w +
                   ". Zwykle to restart serwera albo companiona – trener sam ponawia próbę";
            break;
        case CompanionCause::OtherService:
            text = "companion niedostępny – pod tym adresem odpowiada inna usługa: " + w +
                   ". Odpowiedź nie pochodzi z kt_vitals: to inna usługa albo połączenie zamknięto bez poprawnej "
                   "odpowiedzi HTTP – sprawdź port companiona";
            break;
        case CompanionCause::NoGrantModule:
            text = "companion nie ma modułu kt_grant: " + w +
                   ". Companion odpowiada, ale albo nie ma modułu kt_grant, albo jest starszym kt_vitals, więc nie "
                   "obsługuje dodawania przedmiotów";
            break;
        case CompanionCause::TransportError:
            text = "companion niedostępny – błąd połączenia: " + w;
            break;
    }
    if (!detail.empty()) text += " (" + std::string(detail) + ")";
    return text;
}

std::string companion_reason_core(std::string_view reason) {
    const std::string_view prefix = kReasonPrefix;
    if (reason.size() <= prefix.size() || reason.compare(0, prefix.size(), prefix) != 0 || reason.back() != ')')
        return std::string(reason);
    int depth = 0;
    for (std::size_t i = reason.size(); i-- > 0;) {
        if (reason[i] == ')') ++depth;
        else if (reason[i] == '(' && --depth == 0) {
            std::size_t end = i;
            while (end > 0 && reason[end - 1] == ' ') --end;
            return end == 0 ? std::string(reason) : std::string(reason.substr(0, end));
        }
    }
    return std::string(reason);
}

}  // namespace kt
