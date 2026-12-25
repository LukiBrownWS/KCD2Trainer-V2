# Changelog — kt_vitals / kt_grant

## kt_vitals 2.4.2 (2026-12-25): serwer bez którejś funkcji API nie psuje startu trybu gry

- Błąd: `KtVitalsInit` miał nigdy nie zgłaszać błędu do trybu gry, a na serwerze bez `SetTimer`, `RegisterCommand`
  albo `Log` przerywał jego `OnGameModeInit`. Bez `GetServerTime`, `GetPlayerName`, `IsPlayerConnected`,
  `IsPlayerInWorld`, `IsPlayerDead` albo odczytu zdrowia/staminy port był otwarty, ale żądania zostawały bez odpowiedzi.
- Poprawka: `M.REQUIRED_API` sprawdzane przed otwarciem portu. Brak którejkolwiek = brak nasłuchu i linia
  `[kt_vitals] NOT serving: this server lacks <nazwa>`. Bez `RegisterCommand` działa samo powiązanie po adresie.
- Serwer 0.54.0 ma wszystkie te funkcje, więc nic się tam nie zmienia. Kontrakt HTTP bez zmian.
- Test: `tests/lua/test_companion_integration.lua` (atrapa serwera, każda funkcja API usuwana po kolei).

## kt_vitals 2.4.1 (2026-12-25): poprawka A-01 — odnawianie powiązania po wygaśnięciu

- Błąd: przy próbie powiązania nowego kodu (`X-KT-Link`, np. po ponownym uruchomieniu Item Givera) `auto_link`
  sprawdzał, czy poprzedni link gracza jest ważny (`still_valid`), ale nie, czy nie minął jego `link_ttl`. Link
  po czasie blokował nowy kod jako `linked_elsewhere`, choć sam przy następnym użyciu zostałby uznany za wygasły.
- Poprawka: wspólna funkcja `expired(link, t)` (ta sama reguła co dotąd w `handle`, łącznie z cofniętym zegarem).
  Blokuje tylko link ważny **i** niewygasły. Wygasły link jest usuwany, a jego kod nie wraca: gracz ma już nowy,
  aktywny link, więc stary kod dostaje `linked_elsewhere`.
- Bez zmian: pierwszy aktywny link wygrywa, kod raz powiązany należy do jednego gracza (`bound`), ochrona przed
  ponownym użyciem pid (`on_connect`, `still_valid`), przypięcie adresu. Kontrakt HTTP bez zmian (te same ścieżki,
  pola i kody błędów).

## Dodatek (2026-12-24): `kt_freeroam.lua`, KCD:MP 0.54.0 (protocol 138)

- Nowy plik `kt_freeroam.lua`: stock tryb `freeroam` + 4 wywołania companiona (`[gamemode] script =
  "gamemodes/kt_freeroam.lua"`, `[client] scripts = "gamemodes/freeroam/client"`). `freeroam.lua` zostaje
  nietknięty. Kod `kt_vitals`/`kt_grant` bez zmian (nadal 2.4.0 / 1.3.0): wszystkie 27 funkcji API używanych przez
  companion mają w 0.54.0 identyczne opisy jak w 0.52.0 (`tests/lua/test_sdk_contract.lua`, migawka `sdk_api_054.txt`).
- Sprawdzone na prawdziwym `KcdMp.Server 0.54.0 (protocol 138)`: tryb ładuje się z 29 callbackami, companion nasłuchuje,
  `/kt/v1/capabilities` odpowiada (`scripts/prepare_054_test_package.sh`); nadanie przedmiotu graczowi wirtualnemu
  po adresie IP: 0 → 3 potwierdzone (`scripts/live_companion.sh`). Z prawdziwym klientem: jeszcze nie.

## kt_vitals 2.4.0 + kt_grant 1.3.0 (2026-12-24)

- **Poprawka znaleziona na prawdziwym `KcdMp.Server` 0.52.0:** `tostring()` obiektu .NET `IPAddress` w NLua
  daje `"127.0.0.1: 1752773402"` (wartość + hash obiektu), więc powiązanie po adresie z 2.3.0 nigdy nie
  pasowało do `GetPlayerIP` (zawsze `no_player_at_address`). Nasłuch używa teraz `Address:ToString()`, a
  `normalize_address` usuwa także przyrostek NLua.
- `kt_grant`: nowy klucz `grant.allow_address_link` (brak = `false`). Przy `true` trener powiązany po adresie
  może nadawać przedmioty tej postaci (D14). Przy każdym nadaniu companion sprawdza na nowo, że z adresu łączy
  się dokładnie jeden gracz (`ambiguous_address`, odmowa niezapamiętywana). `capabilities` podaje `link`.
- Dostarczany `kt_settings.lua`: `enabled = true`, `who = "everyone"`, `allow_address_link = true`.

## kt_vitals 2.3.0 + kt_grant 1.2.0 (2026-12-23)

- Powiązanie bez komendy na czacie: nieznany kod trenera jest wiązany z jedynym połączonym graczem, którego
  `GetPlayerIP` jest adresem żądania (`GetPlayers`). Odmowy: `no_player_at_address`, `ambiguous_address`,
  `linked_elsewhere`. Link z adresu odpowiada tylko z tego adresu; po `link_ttl_minutes` jest sprawdzany na nowo.
- `/kt_link` i `/kt_unlink` zostają dla zgodności; trener ich nie wymaga. `/kt_link` nie przyjmuje kodu
  powiązanego po adresie; taki kod nigdy nie przechodzi na innego gracza.
- `kt_grant`: powiązanie tylko po adresie jest do odczytu — nadanie i `capabilities` dają
  `address_link_read_only`.

## kt_vitals 2.2.1 (2026-12-23)

- Gdy nie da się otworzyć portu, log serwera podaje adres i port oraz prawdopodobną przyczynę (port zajęty albo zły
  `bind`) zamiast samego „A .NET exception occurred in user-code”.

## kt_vitals 2.2.0 (2026-12-22)

- `GET /kt/v1/inventory`: ekwipunek połączonego gracza z `GetPlayerInventory`, tylko do odczytu.
  Starszy companion odpowiada 404, a trener pokazuje wtedy, że potrzebna jest wersja 2.2.0.

## kt_vitals 2.1.0 + kt_grant 1.1.0 (2026-12-22)

- `kt_settings.lua`: osobny plik konfiguracji operatora, czytany na nowo przy `/reload`
  (`KtVitalsSettings()`).
- Wygasanie linków (`link_ttl_minutes`, domyślnie 720; odpowiedź `link_expired`) i komenda
  `/kt_unlink` (gracz unieważnia swój kod).
- Odpowiedź na nadanie zawiera wagę jednostkową z katalogu (`weight`), jako kontrolę pomocniczą.
- Zakończone żądanie oddaje swój wynik także po wyłączeniu nadawania (pamięć `request_id` jest
  sprawdzana przed polityką).
- Ustawienia: liczby podane jako tekst i złe klucze najwyższego poziomu są zgłaszane i zastępowane
  domyślnymi.
- Brak lub błąd pliku ustawień: port nie jest otwierany. Błędny `bind` zawęża nasłuch do `127.0.0.1`.
- README: wymagania 0.54.x, konfiguracja, logowanie, odinstalowanie i rollback, test Jaspis ×5.

## kt_vitals 2.0.0 + kt_grant 1.0.0 (2026-12-22)

- Nowy opcjonalny moduł **kt_grant**: `GET /kt/v1/capabilities` i `POST /kt/v1/grant`.
  - Działa przez `GivePlayerItem` z polityką operatora (`enabled`, `who`, limity, kategorie,
    zakazy).
  - Waliduje przedmioty przez `GetItemInfo`.
  - Potwierdza nadanie przez `GetPlayerInventory`.
  - Jest idempotentny dzięki `request_id`.
  - Sprawdza obecność API przy starcie.
- kt_vitals:
  - router tras dla modułów;
  - odczyt treści POST (`Content-Length` ≤ 4096 B, inaczej 413);
  - nowe kody HTTP 409/410/413/503;
  - `KtVitalsInit{ grant = {...} }` ładuje kt_grant.

### Poprawki po niezależnej recenzji (przed wydaniem)

- Wynik niepotwierdzony to `status: "unconfirmed"`, `ok: false`; czat gracza mówi „NOT confirmed”.
- Przy `allow_unverified` reguły kategorii nie są już pomijane: dostajemy `category_unknown` i
  ostrzeżenie w logu przy starcie.
- `GivePlayerItem` jest wywoływane w `pcall`. Wyjątek daje `give_error`, zapamiętany, więc nigdy
  niepowtarzany.
- Ustawienia są sprawdzane pod kątem typu; `cache_minutes` ma minimum 5.
- Pamięć `request_id` przeżywa `/reload` (`KT_GRANT_MEMORY`).
- Nowe `KtVitalsOnConnect`; `allow_without_uid` (domyślnie `false`, odmowa `no_uid`).
- kt_vitals: przed sparsowaniem nagłówka czyta najwyżej 2048 B; zbyt długi nagłówek daje 400.

## kt_vitals 1.0.0 (2026-12-22)

- `/kt_link`, `GET /kt/v1/vitals`, limit na adres, ochrona przed ponownym użyciem pid (nick + uid),
  `KtVitalsExit` dla hot reload.
