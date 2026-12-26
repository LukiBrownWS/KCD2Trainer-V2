// KCD2Trainer-V2-ItemGiver: standalone console tool for granting items to players on KCD:MP
// servers through the kt_grant companion module. No DLL injection, no game process needed.
//
// Usage: KCD2Trainer-V2-ItemGiver.exe --game-dir <path> --server <host:port>
//        [--companion-port <port>] [--link-code <code>]
//
// Reuses the trainer's portable library: item database, HTTP transport, grant protocol.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <windows.h>

#include "data/link_code.hpp"
#include "data/link_store.hpp"
#include "data/mp_item_grant.hpp"
#include "data/mp_poller.hpp"
#include "data/mp_session.hpp"
#include "catalog/item_details.hpp"
#include "catalog/item_database.hpp"
#include "render/item_grant_form.hpp"
#include "catalog/item_model.hpp"
#include "items/item_repository.hpp"
#include "catalog/item_search.hpp"
#include "items/item_sources.hpp"
#include "net/http_client.hpp"
#include "net/winhttp_client.hpp"

namespace {

struct Args {
    std::wstring game_dir;
    std::string server_host;
    uint16_t server_port = 0;
    uint16_t companion_port = kt::kDefaultCompanionPort;
    std::string link_code;
};

// Why the companion gave no answer, worded for the player (COMP-1): the cause, the host asked - here always the
// server address passed as a command-line argument - and the port.
std::string companion_silent_reason(const Args& args, const kt::net::HttpResponse& resp) {
    kt::CompanionTarget t;
    t.host = args.server_host;
    t.host_source = kt::CompanionHostSource::Argument;
    t.port = args.companion_port;
    return kt::describe_companion_failure(t, resp).reason;
}

std::wstring to_wide(const char* s) {
    if (!s || !*s) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n - 1 : 0), L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), n);
    return w;
}

std::string to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

void print_usage() {
    std::puts(
        "KCD2Trainer-V2-ItemGiver — dodawanie przedmiotów do KCD:MP\n"
        "\n"
        "Użycie:\n"
        "  KCD2Trainer-V2-ItemGiver.exe --game-dir <ścieżka> --server <host:port>\n"
        "      [--companion-port <port>] [--link-code <kod>]\n"
        "\n"
        "  --game-dir         Folder z grą (zawiera Data\\Tables.pak)\n"
        "  --server           Adres serwera KCD:MP (host:port)\n"
        "  --companion-port   Port companiona kt_vitals (domyślnie 27880)\n"
        "  --link-code        Kod połączenia (jeśli już znany; inaczej generowany)\n");
}

bool parse_endpoint(const char* s, std::string& host, uint16_t& port) {
    std::string_view sv(s);
    auto colon = sv.rfind(':');
    if (colon == std::string_view::npos || colon == 0) return false;
    host = std::string(sv.substr(0, colon));
    auto port_sv = sv.substr(colon + 1);
    int p = 0;
    for (char c : port_sv) {
        if (c < '0' || c > '9') return false;
        p = p * 10 + (c - '0');
        if (p > 65535) return false;
    }
    if (p == 0) return false;
    port = static_cast<uint16_t>(p);
    return true;
}

bool parse_args(int argc, char** argv, Args& args) {
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (std::strcmp(a, "--help") == 0 || std::strcmp(a, "-h") == 0) {
            print_usage();
            return false;
        }
        if (std::strcmp(a, "--game-dir") == 0 && i + 1 < argc) {
            args.game_dir = to_wide(argv[++i]);
        } else if (std::strcmp(a, "--server") == 0 && i + 1 < argc) {
            if (!parse_endpoint(argv[++i], args.server_host, args.server_port)) {
                std::fprintf(stderr, "Błąd: nieprawidłowy adres serwera: %s (oczekiwano host:port)\n", argv[i]);
                return false;
            }
        } else if (std::strcmp(a, "--companion-port") == 0 && i + 1 < argc) {
            int p = std::atoi(argv[++i]);
            if (p < 1 || p > 65535) {
                std::fprintf(stderr, "Błąd: nieprawidłowy port companiona: %s\n", argv[i]);
                return false;
            }
            args.companion_port = static_cast<uint16_t>(p);
        } else if (std::strcmp(a, "--link-code") == 0 && i + 1 < argc) {
            args.link_code = argv[++i];
        } else {
            std::fprintf(stderr, "Błąd: nieznany argument: %s\n", a);
            print_usage();
            return false;
        }
    }
    if (args.game_dir.empty()) {
        std::fputs("Błąd: wymagany --game-dir\n", stderr);
        print_usage();
        return false;
    }
    if (args.server_host.empty()) {
        std::fputs("Błąd: wymagany --server host:port\n", stderr);
        print_usage();
        return false;
    }
    return true;
}

double now_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct SearchState {
    std::vector<uint32_t> results;
    kt::items::ItemQuery query;
};

void print_item_short(int index, const kt::items::ItemRecord& r) {
    const auto& name = r.display_name(kt::items::Language::Polish);
    std::printf("  %3d. %-40s [%s] %s\n", index + 1, name.c_str(), r.kind.c_str(),
                r.id.substr(0, 8).c_str());
}

void print_item_detail(const kt::items::ItemRecord& r) {
    std::printf("  ID:       %s\n", r.id.c_str());
    std::printf("  Nazwa:    %s\n", r.display_name(kt::items::Language::Polish).c_str());
    std::printf("  Nazwa EN: %s\n", r.display_name(kt::items::Language::English).c_str());
    std::printf("  Nazwa wew.: %s\n", r.internal_name.c_str());
    std::printf("  Typ:      %s\n", r.kind.c_str());
    std::printf("  Kategoria: %s\n", kt::items::label_pl(r.category));
    std::printf("  Źródło:   %s\n", r.origin.c_str());
    if (r.weight) std::printf("  Waga:     %.2f\n", *r.weight);
    if (r.price) std::printf("  Cena:     %s gr\n", kt::items::price_text(*r.price).c_str());
    if (r.max_quality) std::printf("  Max jakość: %d\n", *r.max_quality);
    if (r.quest) std::puts("  [PRZEDMIOT FABULARNY]");
    if (r.dev) std::puts("  [PRZEDMIOT TESTOWY]");
}

void print_grant_result(const kt::GrantResult& g) {
    std::printf("  %s\n", kt::describe_grant_result(g).c_str());
}

void print_capabilities(const kt::GrantCapabilities& c, const std::string& error) {
    if (!error.empty()) {
        std::printf("  Zasady serwera nieznane: %s\n", error.c_str());
        return;
    }
    if (!c.known) {
        std::puts("  Zasady serwera jeszcze nie pobrane.");
        return;
    }
    std::printf("  Dodawanie: %s\n", c.enabled ? "włączone" : "wyłączone");
    if (!c.enabled && !c.message.empty()) std::printf("  Powód: %s\n", c.message.c_str());
    if (c.admin) std::puts("  Wymagany: admin");
    std::printf("  Jakość: %s, Stan: %s\n", c.quality ? "tak" : "nie", c.health ? "tak" : "nie");
    if (c.max_amount > 0) std::printf("  Max ilość: %d\n", c.max_amount);
    if (c.per_minute > 0) std::printf("  Limit/min: %d zapytań\n", c.per_minute);
    if (c.items_per_minute > 0) std::printf("  Limit/min: %d przedmiotów\n", c.items_per_minute);
    if (!c.categories.empty()) {
        std::printf("  Dozwolone kategorie:");
        for (const auto& cat : c.categories) std::printf(" %s", cat.c_str());
        std::putchar('\n');
    }
    if (!c.version.empty()) std::printf("  Wersja companiona: %s\n", c.version.c_str());
}

void print_help() {
    std::puts(
        "\nKomendy:\n"
        "  search <tekst>         Szukaj przedmiotów po nazwie (PL/EN/wewnętrzna/ID)\n"
        "  list                   Pokaż ostatnie wyniki wyszukiwania\n"
        "  info <nr|GUID>         Szczegóły przedmiotu\n"
        "  give <nr|GUID> [ilość] [jakość] [stan]  Dodaj przedmiot\n"
        "  caps                   Zasady serwera (capabilities)\n"
        "  link                   Pokaż kod połączenia\n"
        "  help                   Ta pomoc\n"
        "  quit                   Wyjście\n"
        "\n"
        "  Jakość: 1-4 (I-IV), stan: 0-100. Pomiń = domyślna.\n");
}

std::string trim(const std::string& s) {
    auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::vector<std::string> split_words(const std::string& s) {
    std::vector<std::string> words;
    std::string w;
    for (char c : s) {
        if (c == ' ' || c == '\t') {
            if (!w.empty()) { words.push_back(w); w.clear(); }
        } else {
            w += c;
        }
    }
    if (!w.empty()) words.push_back(w);
    return words;
}

const kt::items::ItemRecord* resolve_item(const std::string& token, const SearchState& search,
                                           const kt::items::ItemDatabase& db) {
    if (kt::is_class_guid(token)) return db.find(token);
    int idx = 0;
    for (char c : token) {
        if (c < '0' || c > '9') return nullptr;
        idx = idx * 10 + (c - '0');
    }
    if (idx < 1 || idx > static_cast<int>(search.results.size())) return nullptr;
    return &db.records()[search.results[static_cast<size_t>(idx - 1)]];
}

}  // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    Args args;
    if (!parse_args(argc, argv, args)) return 1;

    // Link code: reuse the one remembered for this server (…\KCD2Trainer-V2\links) so a second run of
    // the Item Giver within the companion's link TTL keeps the same link instead of being refused
    // linked_elsewhere (ITEM-1). A missing or corrupt file yields a fresh code. An explicit --link-code
    // wins and is then remembered too, so a later run without it reuses it. The code is never logged.
    if (args.link_code.empty()) {
        args.link_code = kt::remembered_link_code(args.server_host, args.server_port);
        if (args.link_code.empty()) {
            std::fputs("Błąd: nie udało się wygenerować kodu połączenia\n", stderr);
            return 1;
        }
    } else if (!kt::is_valid_link_code(args.link_code)) {
        std::fprintf(stderr, "Błąd: nieprawidłowy kod połączenia: %s\n", args.link_code.c_str());
        return 1;
    } else {
        kt::remember_link_code(args.server_host, args.server_port, args.link_code);
    }

    // Load items from game files
    std::puts("Ładowanie bazy przedmiotów...");
    auto plan = kt::items::discover_item_sources(args.game_dir, {});
    if (!plan.discovery_error.empty()) {
        std::fprintf(stderr, "Błąd: %s\n", plan.discovery_error.c_str());
        std::fprintf(stderr, "Upewnij się, że --game-dir wskazuje folder z Data\\Tables.pak\n");
        return 1;
    }

    kt::items::ItemRepository repo;
    auto opener = kt::items::file_pak_opener();
    repo.load(plan, opener);

    auto items = repo.snapshot();
    if (!items) {
        auto st = repo.status();
        std::fprintf(stderr, "Błąd ładowania przedmiotów: %s\n", st.message.c_str());
        return 1;
    }

    std::printf("Załadowano %zu przedmiotów z %zu plików", items->db.records().size(), items->db.stats().files_read);
    if (items->mods_with_items > 0)
        std::printf(" (%zu z %zu modów serwera, %zu nadpisań)", items->mods_with_items, items->mods_total,
                    items->db.stats().mod_overrides);
    std::puts(".");
    for (const auto& note : items->notes) std::printf("  Uwaga: %s\n", note.c_str());

    // Set up HTTP client and grant adapter
    kt::net::WinHttpClient http;
    kt::ServerGrantAdapter adapter(http, args.link_code, 5000);
    adapter.set_target(args.server_host, args.companion_port);

    std::printf("\nSerwer: %s:%d, companion port: %d\n", args.server_host.c_str(), args.server_port,
                args.companion_port);
    std::printf("Companion wiąże ten program z Twoją postacią po adresie IP (uruchom go na komputerze z grą);\n"
                "nic nie trzeba wpisywać na czacie.\n");

    // Fetch initial capabilities
    kt::GrantCapabilities caps;
    std::string caps_error;
    {
        std::puts("\nPobieram zasady serwera...");
        auto resp = adapter.fetch_capabilities();
        if (resp.transport_ok) {
            caps = kt::parse_capabilities(resp.status, resp.body, caps_error);
        } else {
            caps_error = companion_silent_reason(args, resp);
        }
        print_capabilities(caps, caps_error);
    }

    print_help();

    SearchState search;
    std::string line;

    while (true) {
        std::printf("\n> ");
        std::fflush(stdout);
        if (!std::getline(std::cin, line)) break;
        line = trim(line);
        if (line.empty()) continue;

        auto words = split_words(line);
        const auto& cmd = words[0];

        if (cmd == "quit" || cmd == "exit" || cmd == "q") {
            break;
        } else if (cmd == "help" || cmd == "?") {
            print_help();
        } else if (cmd == "search" || cmd == "s") {
            if (words.size() < 2) {
                std::puts("Użycie: search <tekst>");
                continue;
            }
            search.query = kt::items::ItemQuery{};
            search.query.language = kt::items::Language::Polish;
            search.query.include_dev = true;
            search.query.include_npc_tools = true;
            // Join all words after "search" as the query text
            std::string qtext;
            for (size_t i = 1; i < words.size(); ++i) {
                if (i > 1) qtext += ' ';
                qtext += words[i];
            }
            search.query.text = qtext;
            search.results = items->index->run(search.query);
            if (search.results.empty()) {
                std::puts("Brak wyników.");
            } else {
                size_t show = std::min<size_t>(search.results.size(), 25);
                std::printf("Znaleziono %zu przedmiotów (pokazuję %zu):\n", search.results.size(), show);
                for (size_t i = 0; i < show; ++i)
                    print_item_short(static_cast<int>(i), items->db.records()[search.results[i]]);
                if (search.results.size() > 25)
                    std::printf("  ... i %zu więcej. Zawęź wyszukiwanie.\n", search.results.size() - 25);
            }
        } else if (cmd == "list" || cmd == "l") {
            if (search.results.empty()) {
                std::puts("Brak wyników. Użyj: search <tekst>");
                continue;
            }
            size_t show = std::min<size_t>(search.results.size(), 50);
            for (size_t i = 0; i < show; ++i)
                print_item_short(static_cast<int>(i), items->db.records()[search.results[i]]);
        } else if (cmd == "info" || cmd == "i") {
            if (words.size() < 2) {
                std::puts("Użycie: info <nr|GUID>");
                continue;
            }
            const auto* rec = resolve_item(words[1], search, items->db);
            if (!rec) {
                std::puts("Nie znaleziono przedmiotu. Podaj numer z listy lub pełny GUID.");
                continue;
            }
            print_item_detail(*rec);
        } else if (cmd == "give" || cmd == "g") {
            if (words.size() < 2) {
                std::puts("Użycie: give <nr|GUID> [ilość] [jakość] [stan]");
                continue;
            }
            const auto* rec = resolve_item(words[1], search, items->db);
            if (!rec) {
                std::puts("Nie znaleziono przedmiotu. Podaj numer z listy lub pełny GUID.");
                continue;
            }

            kt::items::GrantForm form;
            if (words.size() >= 3) form.amount = std::atoi(words[2].c_str());
            if (words.size() >= 4) form.quality = std::atoi(words[3].c_str());
            if (words.size() >= 5) form.health = std::atoi(words[4].c_str());
            if (form.amount < 1) form.amount = 1;

            auto req = kt::items::make_grant_request(*rec, form, kt::items::Language::Polish);
            req.request_id = kt::random_request_id();
            if (req.request_id.empty()) {
                std::puts("Błąd generatora losowego (request_id).");
                continue;
            }

            auto why = kt::validate_grant_request(req);
            if (!why.empty()) {
                std::printf("Błąd walidacji: %s\n", why.c_str());
                continue;
            }

            std::printf("Dodaję %d× %s", req.amount, rec->display_name(kt::items::Language::Polish).c_str());
            if (form.quality) std::printf(" (jakość %d)", *form.quality);
            if (form.health) std::printf(" (stan %d)", *form.health);
            std::puts("...");

            int attempts = 0;
            kt::GrantResult result;
            while (attempts < kt::kGrantMaxAttempts) {
                ++attempts;
                auto resp = adapter.send_grant(req);
                result = kt::interpret_grant_reply(resp, req);
                result.attempts = attempts;

                if (result.state == kt::GrantState::Granted || result.state == kt::GrantState::GrantedUnconfirmed ||
                    result.state == kt::GrantState::Refused || result.state == kt::GrantState::NotDelivered) {
                    break;
                }
                if (result.state == kt::GrantState::Unknown) {
                    bool definitive = result.code == "give_error" || result.code == "unknown" ||
                                     result.code == "amount_mismatch" || result.code == "foreign_reply";
                    if (definitive) break;
                    if (result.code == "no_connection") {
                        std::printf("  Próba %d/%d: brak połączenia z companionem\n", attempts, kt::kGrantMaxAttempts);
                    } else {
                        std::printf("  Próba %d/%d: %s\n", attempts, kt::kGrantMaxAttempts, result.message.c_str());
                    }
                    if (attempts < kt::kGrantMaxAttempts) {
                        int wait = std::min(attempts * 2, 15);
                        std::printf("  Ponawiam za %ds (ta sama prośba %s)...\n", wait, req.request_id.substr(0, 8).c_str());
                        std::this_thread::sleep_for(std::chrono::seconds(wait));
                    }
                }
            }
            print_grant_result(result);
        } else if (cmd == "caps" || cmd == "c") {
            std::puts("Pobieram zasady serwera...");
            auto resp = adapter.fetch_capabilities();
            if (resp.transport_ok)
                caps = kt::parse_capabilities(resp.status, resp.body, caps_error);
            else
                caps_error = companion_silent_reason(args, resp);
            print_capabilities(caps, caps_error);
        } else if (cmd == "link") {
            std::printf("Kod połączenia: %s\n", args.link_code.c_str());
            std::puts("(identyfikator tego programu; companion wiąże go z Twoją postacią po adresie IP)");
        } else {
            std::printf("Nieznana komenda: %s. Wpisz help.\n", cmd.c_str());
        }
    }

    std::puts("Do widzenia.");
    return 0;
}
