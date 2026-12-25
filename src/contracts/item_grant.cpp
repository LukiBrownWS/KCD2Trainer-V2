#include "contracts/item_grant.hpp"

#include "contracts/companion_link.hpp"

#include <charconv>
#include <cmath>
#include <utility>

namespace kt {
namespace {

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

std::string num2(double v) {  // locale-independent, at most 2 decimals ("2.75", "0.55", "3")
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof(buf), std::round(v * 100.0) / 100.0, std::chars_format::fixed, 2);
    std::string s = r.ec == std::errc() ? std::string(buf, r.ptr) : std::string("?");
    while (s.size() > 1 && s.find('.') != std::string::npos && (s.back() == '0' || s.back() == '.')) {
        const bool dot = s.back() == '.';
        s.pop_back();
        if (dot) break;
    }
    return s;
}

// The companion's refusal codes in the UI's language; "" = show the server's own words.
std::string refusal_text(const std::string& code) {
    static const std::pair<const char*, const char*> k[] = {
        {"not_admin", "na tym serwerze przedmioty mogą dodawać tylko administratorzy"},
        {"grant_disabled", "operator serwera wyłączył dodawanie przedmiotów"},
        {"unknown_item", "katalog tego serwera nie zna tego przedmiotu"},
        {"item_denied", "operator serwera nie pozwala dodawać tego przedmiotu"},
        {"category_denied", "operator serwera nie pozwala dodawać tej kategorii"},
        {"not_in_world", "Twojej postaci nie ma teraz w świecie gry"},
        {"disconnected", "serwer zgłasza, że nie jesteś połączony"},
        {"no_uid", "gra nie wysłała identyfikatora gracza – dołącz przez launcher KCD:MP"},
        {"no_grant_module", "companion tego serwera nie ma modułu kt_grant"},
        {"rate_limited", "za dużo zapytań na sekundę"},
    };
    for (const auto& [c, text] : k)
        if (code == c) return text;
    return {};
}

}  // namespace

const char* to_string(GrantState s) {
    switch (s) {
        case GrantState::Idle: return "idle";
        case GrantState::Sending: return "sending";
        case GrantState::Retrying: return "retrying";
        case GrantState::Granted: return "granted";
        case GrantState::GrantedUnconfirmed: return "granted (unconfirmed)";
        case GrantState::Refused: return "refused";
        case GrantState::NotDelivered: return "not delivered";
        case GrantState::Unknown: return "unknown";
    }
    return "?";
}

bool is_class_guid(std::string_view s) {
    if (s.size() != 36) return false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? s[i] != '-' : !is_hex(s[i])) return false;
    }
    return true;
}

std::string validate_grant_request(const ItemGrantRequest& r, int max_amount) {
    if (!is_class_guid(r.item_id)) return "identyfikator przedmiotu nie jest GUID-em klasy";
    if (r.amount < 1 || r.amount > max_amount) return "ilość musi być w zakresie 1–" + std::to_string(max_amount);
    if (r.quality && (*r.quality < 1 || *r.quality > 4)) return "jakość musi być w zakresie I–IV";
    if (r.health && (*r.health < 0 || *r.health > 100)) return "stan musi być w zakresie 0–100";
    return {};
}

std::string describe_grant_result(const GrantResult& g) {
    const std::string what = std::to_string(g.amount) + "× " +
                             (!g.server_display.empty() ? g.server_display
                              : !g.item_name.empty()   ? g.item_name
                                                       : g.item_id);
    switch (g.state) {
        case GrantState::Idle: return {};
        case GrantState::Sending:
            if (g.local) return "Dodaję " + what + "… (czeka, gdy gra jest zatrzymana albo się wczytuje)";
            return "Wysyłam do serwera prośbę o " + what + "…";
        case GrantState::Retrying: {
            if (g.code == "quota")
                return "Czekam na limit serwera na minutę – ta sama prośba o " + what + " zostanie wysłana ponownie";
            std::string s = "Brak odpowiedzi (próba " + std::to_string(g.attempts) + " z " +
                            std::to_string(kGrantMaxAttempts) +
                            ") – ponawiam TĘ SAMĄ prośbę; serwer dodaje najwyżej raz na prośbę";
            if (is_companion_link_refusal(g.code)) s += " (" + companion_link_refusal_text(g.code) + ")";
            else if (!g.message.empty()) s += " (" + g.message + ")";
            return s;
        }
        case GrantState::Granted:
        case GrantState::GrantedUnconfirmed: {
            std::string s;
            if (g.state == GrantState::Granted) {
                s = "Dodano " + what + (g.character.empty() ? std::string() : " – postać " + g.character) +
                    (g.local ? " – potwierdzone w ekwipunku gry" : " – potwierdzone w rejestrze ekwipunku serwera");
                if (g.before >= 0 && g.after >= 0) s += " (" + std::to_string(g.before) + " → " + std::to_string(g.after) + ")";
                const std::optional<double> w = g.server_unit_weight ? g.server_unit_weight : g.local_unit_weight;
                if (w) s += "; wyliczona waga +" + std::to_string(g.amount) + " × " + num2(*w) + " = " + num2(*w * g.amount);
            } else {
                if (g.local) return "NIE potwierdzono: " + what + " – " + g.message + "; sprawdź ekwipunek";
                s = "NIE potwierdzono: serwer zlecił " + what +
                    (g.character.empty() ? std::string() : " dla postaci " + g.character) +
                    ", ale jego rejestr ekwipunku tego nie pokazuje – sprawdź ekwipunek";
            }
            if (g.replayed) s += ". (Odpowiedź na powtórzoną prośbę: dodano raz.)";
            if (!g.matches_definition)
                s += ". UWAGA: serwer dodał klasę " + (g.server_class.empty() ? std::string("(nieznaną)") : g.server_class) +
                     ", inną niż wybrana definicja " + g.item_id;
            if (g.character_mismatch) s += ". UWAGA: serwer podał inną postać niż ta z tej sesji";
            return s;
        }
        case GrantState::Refused: {
            if (is_companion_link_refusal(g.code))
                return "Odmowa: " + companion_link_refusal_text(g.code) + " [" + g.code + "]";
            const std::string known = g.code == kAddressLinkReadOnly ? address_link_read_only_text() : refusal_text(g.code);
            const std::string text = !known.empty() ? known : g.message.empty() ? g.code : g.message;
            // The result of what the player just did stays short. For a missing grant module the longer "only the
            // server's operator can change this" hint is on the Status page (render/diagnostics_model).
            return "Odmowa: " + text + (g.code.empty() ? "" : " [" + g.code + "]");
        }
        case GrantState::NotDelivered:
            if (g.local) return "Nie dodano: " + g.message;
            return "Nie dostarczono: nie udało się połączyć z companionem (" + (g.message.empty() ? g.code : g.message) +
                   ") – niczego nie dodano";
        case GrantState::Unknown: {
            if (g.local) return "Brak pewnego wyniku (" + g.message + ") – sprawdź ekwipunek przed kolejną próbą";
            const std::string why = g.code == "timeout"           ? "przekroczono czas oczekiwania"
                                    : g.code == "connection_lost" ? "połączenie zostało zerwane"
                                                                  : (g.message.empty() ? g.code : g.message);
            return "Brak pewnej odpowiedzi serwera (" + why +
                   ") – przedmiot mógł zostać dodany albo nie; sprawdź ekwipunek przed kolejną próbą";
        }
    }
    return {};
}

std::string grant_needs_operator_text() {
    return "Przedmioty można dodać tylko na serwerze, na którym operator zainstalował i włączył companion kt_vitals "
           "z modułem kt_grant: udokumentowane API KCD:MP dodaje przedmioty wyłącznie po stronie serwera, a trener "
           "nie omija tego ograniczenia";
}

std::string grant_parameters_text(const ItemGrantRequest& r) {
    return "{\"item\":\"" + r.item_id + "\",\"amount\":" + std::to_string(r.amount) +
           ",\"quality\":" + (r.quality ? std::to_string(*r.quality) : std::string("null")) +
           ",\"health\":" + (r.health ? std::to_string(*r.health) : std::string("null")) +
           ",\"note\":\"KCD2Trainer-V2 grant parameters (class, amount, quality, condition) - not a copy of an "
           "inventory item: the server recreates only these\"}";
}

std::string describe_batch(const GrantBatchReport& b) {
    if (b.total == 0) return {};
    return "Seria: dodane " + std::to_string(b.granted) + ", niepotwierdzone " + std::to_string(b.unconfirmed) +
           ", odmowy " + std::to_string(b.refused) + ", niedostarczone " + std::to_string(b.not_delivered) +
           ", niewysłane " + std::to_string(b.not_sent) + ", bez wyniku " + std::to_string(b.unknown) + " (gotowe " +
           std::to_string(b.done) + " z " + std::to_string(b.total) + ")";
}

}  // namespace kt
