#include "contracts/companion_link.hpp"

#include "core/json.hpp"

namespace kt {

bool is_companion_link_refusal(std::string_view code) {
    return code == "not_linked" || code == "link_expired" || code == "no_player_at_address" ||
           code == "ambiguous_address" || code == "linked_elsewhere";
}

std::string companion_link_refusal_text(std::string_view code) {
    if (code == "no_player_at_address")
        return "companion nie widzi żadnego gracza łączącego się z adresu IP, z którego pyta trener (np. VPN albo "
               "serwer za przekierowaniem) – nie da się bezpiecznie ustalić Twojej postaci, funkcja niedostępna";
    if (code == "ambiguous_address")
        return "z tego samego adresu IP gra kilku graczy (np. wspólna sieć) – companion nie wie, która postać jest "
               "Twoja, więc nikogo nie wiąże; funkcja niedostępna";
    if (code == "linked_elsewhere")
        return "Twoja postać jest już powiązana z innym trenerem z tego adresu (np. druga kopia trenera) – "
               "companion nie przełącza aktywnego powiązania; funkcja niedostępna do jego wygaśnięcia "
               "(link_ttl_minutes w kt_settings.lua, domyślnie 12 h) albo ponownego wejścia na serwer – "
               "trener sam ponawia próbę";
    if (code == "link_expired")
        return "powiązanie z companionem wygasło – companion odnowi je przy następnym zapytaniu";
    return "companion nie powiązał tego trenera z Twoją postacią (companion starszy niż kt_vitals 2.3.0 nie "
           "wiąże automatycznie) – funkcja niedostępna";
}

std::string address_link_read_only_text() {
    return "powiązanie ustalone tylko po adresie IP jest tylko do odczytu – serwer nie ma dowodu, że ten trener "
           "należy do Ciebie, więc nie pozwala nim zmieniać postaci; dodawanie przedmiotów niedostępne (operator "
           "serwera może to włączyć: grant.allow_address_link = true w kt_settings.lua)";
}

std::string companion_refusal_code(const std::string& body) {
    net::JsonValue v;
    std::string err;
    if (!net::parse_json(body, v, err) || !v.is_object()) return "not_linked";
    const net::JsonValue* e = v.get("error");
    if (!e || !e->is_string() || e->text.empty()) return "not_linked";
    return e->text;
}

}  // namespace kt
