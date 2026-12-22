# kt_vitals 2.0 + kt_grant 1.0 — companion serwerowy KCD2Trainer-V2 dla KCD:MP

Pakiet instaluje **operator serwera KCD:MP** w swoim trybie gry. Daje trenerowi KCD2Trainer-V2
konkretnego gracza dwie rzeczy, obie wyłącznie dla **tego samego** gracza:

1. **kt_vitals:** odczyt jego zdrowia i staminy tak, jak liczy je serwer. Tylko odczyt.
2. **kt_grant** (opcjonalnie, domyślnie **wyłączony**): „Add to inventory” w przeglądarce
   przedmiotów trenera. Serwer sam wywołuje udokumentowane `GivePlayerItem` dla tego gracza, według
   zasad ustalonych przez operatora.

Nic tu nie obchodzi zabezpieczeń klienta KCD:MP. Wszystko dzieje się po stronie serwera, przez
oficjalne API (docs.kcd-mp.com), za zgodą operatora.

## Zawartość pakietu

| Plik | Rola |
|---|---|
| `kt_vitals.lua` | link `/kt_link`, nasłuch TCP, trasa `GET /kt/v1/vitals`, router dla modułów |
| `kt_grant.lua` | `GET /kt/v1/capabilities`, `POST /kt/v1/grant` (polityka, walidacja, `GivePlayerItem`, potwierdzenie) |
| `kt_host_example.lua` | kompletny przykład wpięcia w tryb gry wraz z ustawieniami |
| `README.md`, `CHANGELOG.md`, `SHA256SUMS.txt` | dokumentacja i sumy kontrolne |

## Wymagania i zgodność

- Lua trybu gry KCD:MP z luanet (tryby Lua serwera są „trusted”, zgodnie z dokumentacją).
- **Katalog przedmiotów serwera** (eksport tabel: `tools/KcdMp.ExportTables.exe` →
  `data/combat/items.json`, `[combat] tables` w `server.toml`). Bez niego `GetItemInfo` nic nie zna,
  a `kt_grant` odmawia (`unknown_item`), chyba że ustawisz `allow_unverified = true`.
- **Wykorzystane API:** `GivePlayerItem`, `GetPlayerInventory`, `GetItemInfo`, `IsPlayerAdmin`,
  `IsPlayerInWorld`, `GetPlayerName`, `GetPlayerUid`, `SendClientMessage`, `RegisterCommand`,
  `JsonEncode`, `JsonDecode`, `SetTimer`, `KillTimer`, `GetServerTime`, `Log`.
  - Przy starcie `kt_grant` sprawdza każdą z nich. Jeśli którejś brakuje, wyłącza nadawanie i podaje
    w logu oraz w odpowiedzi nazwę brakującej funkcji (`server_api_missing`).
- **Sprawdzone:**
  - na prawdziwym procesie `KcdMp.Server` **0.52.0**: wszystkie funkcje obecne; katalog z eksportu
    0.52 rozpoznał 5604/5604 GUID-ów gry bazowej z tymi samymi klasami; `GivePlayerItem` dla
    niepołączonego gracza zwraca `false`;
  - sygnatury w aktualnej dokumentacji online są identyczne.
- **Niesprawdzone:** serwer **0.54.0** i nadanie przedmiotu prawdziwemu, połączonemu graczowi.
  Zgodności nie zakładamy: kontrola API przy starcie powie, jeśli czegoś brak.

## Instalacja (operator)

1. Skopiuj `kt_vitals.lua` i `kt_grant.lua` obok skryptu trybu gry (folder z `[gamemode] script`).
2. Wklej do swojego trybu punkty (1)–(5) z `kt_host_example.lua`: `require`, ustawienia,
   `KtVitalsInit` w `OnGameModeInit`, `KtVitalsOnConnect` w `OnPlayerConnect`, `KtVitalsOnDisconnect`
   w `OnPlayerDisconnect`, `KtVitalsExit` w `OnGameModeExit`.
3. Otwórz lub przekieruj **TCP** na `port` (np. 27880), jeśli gracze łączą się spoza Twojej sieci.
4. Zrestartuj serwer albo wykonaj `/reload`. Log serwera musi zawierać:
   - `[kt_grant] 1.0.0: grants OFF - the server operator has not enabled item grants` albo
     `grants ON for ...`;
   - `[kt_vitals] listening on TCP 0.0.0.0:27880`.
5. Podaj graczom numer portu. Wpisują go w `%LOCALAPPDATA%\KCD2Trainer-V2\mp.ini` jako
   `companion_port = 27880`.

## Ustawienia kt_grant (`grant = { ... }` w `KtVitalsInit`)

| Klucz | Domyślnie | Znaczenie |
|---|---|---|
| `enabled` | `false` | włącza nadawanie przedmiotów |
| `who` | `"admins"` | `"admins"` (`IsPlayerAdmin`) albo `"everyone"`; ranga admina nie jest wymagana, jeśli wybierzesz `"everyone"` |
| `max_amount` | `100` | maksimum na jedno żądanie (serwer: 5000 na wywołanie) |
| `per_minute` | `10` | żądań na gracza na minutę |
| `items_per_minute` | `500` | sztuk na gracza na minutę |
| `allow_quality` | `true` | gracz może wybrać jakość I–IV |
| `allow_health` | `true` | gracz może wybrać stan 0–100 |
| `categories` | `nil` | lista dozwolonych kategorii `GetItemInfo` (np. `{"Food","Herb"}`); `nil` = wszystkie |
| `deny_categories` | `{}` | zakazane kategorie (np. `{"Money"}`) |
| `deny_items` | `{}` | zakazane GUID-y klas |
| `allow_unverified` | `false` | `true` = zleca GUID-y nieznane katalogowi serwera (niezalecane). Taki przedmiot nie ma kategorii, więc przy ustawionych `categories`/`deny_categories` jest odrzucany (`category_unknown`). Serwer dla nieznanego klucza „nic nie robi”, więc wynik zwykle brzmi `unconfirmed` |
| `allow_without_uid` | `false` | `true` = także gracze bez `GetPlayerUid` (wejście bez launchera); tożsamość wtedy tylko po nicku |
| `notify_player` | `true` | linia czatu `[kt] added Nx ...` dla gracza |
| `audit_log` | `true` | linia w logu serwera: kto, co, ile, jakość, stan, potwierdzenie |
| `cache_minutes` | `15` | jak długo pamiętany jest wynik `request_id` (ochrona przed duplikatem); minimum 5. Pamięć przeżywa `/reload` trybu |

Nieznany klucz oraz wartość złego typu (np. `per_minute = "10"`, `enabled = "true"`) są zgłaszane
w logu i zastępowane wartością domyślną. `enabled` musi być dokładnie `true`.

## Przebieg „Add to inventory” (gracz)

1. W panelu „Multiplayer (KCD:MP)” trenera skopiuj `/kt_link KOD` i wpisz w czacie gry.
2. W Item Browser wybierz przedmiot, ilość, opcjonalnie jakość i stan, potem kliknij „Add to
   inventory” i potwierdź w oknie dialogowym.
3. Trener wysyła `POST /kt/v1/grant` z losowym `request_id`. Companion po kolei:
   - sprawdza link (pid, nick, uid), politykę i katalog;
   - wywołuje `GivePlayerItem(pid, class, amount, health, quality)`;
   - liczy ten przedmiot w `GetPlayerInventory` przed i po nadaniu;
   - odpowiada `granted` (rejestr serwera urósł o tę ilość) albo `unconfirmed` (zlecone, ale rejestr
     tego nie pokazuje; czat gracza: „NOT confirmed”). Wyjątek w `GivePlayerItem` daje `give_error`
     (status `unknown`), zapamiętany, więc nigdy niepowtarzany.
4. Panel pokazuje wynik albo dokładny powód odmowy (`not_admin`, `bad_amount`, `unknown_item`,
   `category_denied`, `category_unknown`, `no_uid`, `quota`, `not_in_world`, `disconnected`,
   `grant_disabled`…).

### Ochrona przed podwójnym wykonaniem

- Każde żądanie ma `request_id`. Ten sam `request_id` od tego samego gracza (uid, a bez uid nick)
  dostaje **ten sam** wynik ponownie (`replayed: true`), bez drugiego nadania. Działa też po
  rozłączeniu i ponownym `/kt_link`.
- Trener ponawia zgubione odpowiedzi wyłącznie z tym samym `request_id` (do 6 prób).
- Odmowy przejściowe (`not_in_world`, `quota`, `disconnected`) nie są zapamiętywane, więc to samo
  żądanie może się udać później. Nadanie zapamiętywane jest zawsze, nawet gdy budowanie odpowiedzi
  się nie powiedzie.
- Jedno żądanie naraz na trenera, minimum 1,5 s odstępu. Po stronie serwera działa limit na adres
  oraz limity na gracza.

## Protokół (dla integratorów)

- `GET /kt/v1/capabilities` (nagłówek `X-KT-Link`) →
  `{"v":1,"companion":"kt_vitals","version":"1.0.0","grant":{"enabled":..,"code":..,"message":..,"who":..,"admin":..,"max_amount":..,"per_minute":..,"items_per_minute":..,"quality":..,"health":..,"unverified":..,"categories":[..]}}`
- `POST /kt/v1/grant` (nagłówek `X-KT-Link`, treść ≤ 4096 B) →
  `{"v":1,"request_id":"<16-32 hex>","item":"<GUID klasy>","amount":N,"quality":1..4|null,"health":0..100|null}`
- Odpowiedź:
  `{"v":1,"ok":..,"status":"granted"|"unconfirmed"|"refused"|"unknown","code":..,"message":..,"request_id":..,"item":..,"class":..,"name":..,"display":..,"category":..,"amount":..,"quality":..,"health":..,"character":..,"confirmed":..,"before":..,"after":..,"replayed":..}`
- **Kody HTTP:** 200 nadane lub `unconfirmed`; 400 zła treść lub wartości (nagłówek > 2048 B: 400 i zamknięcie
  połączenia; klient, który wysłał więcej, może zobaczyć reset TCP); 403 `not_linked` / `not_admin` / `no_uid` / `*_denied` / `category_unknown`;
  404 przedmiot nieznany katalogowi; 409 `not_in_world`; 410 `disconnected`; 413 treść za duża;
  429 limity; 500 `give_error`; 503 `grant_disabled` / `server_api_missing`.

## Bezpieczeństwo

- Kod linku (50 bitów, nowy przy każdym uruchomieniu trenera) wiąże żądania z **jednym** graczem.
  `/kt_link` nie jest komendą `secret`, bo SDK zabrania przechowywania jej argumentu.
- Gracz może dodać przedmiot tylko **sobie**, tylko gdy operator na to pozwolił i tylko w ramach
  limitów. Każde nadanie trafia do logu serwera (`audit_log`).
- `KtVitalsOnConnect` i `KtVitalsOnDisconnect` kasują link danego pid. Bez nich nowy gracz z tym
  samym pid i tym samym nickiem (bez uid) mógłby przejąć link. Domyślne `allow_without_uid = false`
  zamyka tę lukę także po stronie nadawania.
- Endpoint to zwykły HTTP. Jeśli nadawanie jest włączone, wystaw port tylko tam, gdzie to konieczne.

## Testy

- `lua tests/lua/test_kt_vitals.lua` i `lua tests/lua/test_kt_grant.lua` z katalogu głównego
  repozytorium. To testy na **mockowanym** API serwera (Lua 5.4).
- Test na prawdziwym serwerze z graczem opisuje `docs/MANUAL_SMOKE_TEST_STAGE5_GRANT.md` w repozytorium
  trenera.
