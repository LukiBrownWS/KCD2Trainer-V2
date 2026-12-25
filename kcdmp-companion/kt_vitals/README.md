# kt_vitals 2.4 + kt_grant 1.3 — companion serwerowy KCD2Trainer-V2 dla KCD:MP

Pakiet instaluje **operator serwera KCD:MP** w swoim trybie gry. Daje trenerowi KCD2Trainer-V2
konkretnego gracza trzy rzeczy, wszystkie wyłącznie dla **tego samego** gracza:

1. **kt_vitals:** odczyt jego zdrowia i staminy tak, jak liczy je serwer. Tylko odczyt.
2. **Własny ekwipunek** (od 2.2.0): lista z `GetPlayerInventory` dla karty „Mój ekwipunek”. Tylko odczyt.
3. **kt_grant**: dodawanie przedmiotów ze strony „Przedmioty”. Serwer sam wywołuje udokumentowane
   `GivePlayerItem` dla tego gracza, według zasad ustalonych przez operatora, i potwierdza wynik odczytem
   `GetPlayerInventory`. **Dostarczany `kt_settings.lua` włącza je dla każdego gracza (bez rangi admina)
   i przy powiązaniu po adresie IP, bez `/kt_link`** (decyzja użytkownika D14, 2026-12-24). Bez tych
   kluczy w konfiguracji moduł pozostaje wyłączony (`enabled = false`, `who = "admins"`, powiązanie po
   adresie tylko do odczytu).

Nic tu nie obchodzi zabezpieczeń klienta KCD:MP. Wszystko dzieje się po stronie serwera, przez
oficjalne API (docs.kcd-mp.com), za zgodą operatora.

## Zawartość pakietu

| Plik | Rola |
|---|---|
| `kt_vitals.lua` | powiązanie po adresie IP (opcjonalnie `/kt_link`, `/kt_unlink`), nasłuch TCP, `GET /kt/v1/vitals`, `GET /kt/v1/inventory`, router dla modułów |
| `kt_grant.lua` | `GET /kt/v1/capabilities`, `POST /kt/v1/grant` (polityka, walidacja, `GivePlayerItem`, potwierdzenie) |
| `kt_settings.lua` | **konfiguracja operatora** (port, wygasanie linku, polityka nadawania) |
| `kt_host_example.lua` | kompletny przykład wpięcia w tryb gry (5 linii) |
| `kt_freeroam.lua` | stock tryb `freeroam` serwera 0.54.0 z już wpiętym companionem (do własnego serwera testowego; `freeroam.lua` obok, bez zmian) |
| `README.md`, `CHANGELOG.md`, `SHA256SUMS.txt` | dokumentacja i sumy kontrolne |

## Wymagania — KCD:MP 0.54.x

- Serwer KCD:MP z trybem gry w Lua (tryby Lua serwera są „trusted” i mają luanet, zgodnie
  z dokumentacją) — tego używa nasłuch TCP.
- **Katalog przedmiotów serwera** (eksport tabel: `tools/KcdMp.ExportTables.exe` →
  `data/combat/items.json`, `[combat] tables` w `server.toml`). Bez niego `GetItemInfo` nic nie zna
  i `kt_grant` odmawia (`unknown_item`). Przedmioty z modów serwer zna tylko wtedy, gdy jego eksport
  je obejmuje.
- **Wykorzystane API serwera** (wszystkie z oficjalnej dokumentacji):
  `GivePlayerItem(pid, item, amount, health, quality)`, `GetPlayerInventory(pid)`,
  `GetItemInfo(key)`, `GetPlayers`, `GetPlayerIP` (powiązanie po adresie), `IsPlayerAdmin`,
  `IsPlayerInWorld`, `IsPlayerConnected`, `IsPlayerDead`, `GetPlayerName`, `GetPlayerUid`,
  `GetPlayerHealth`, `GetPlayerMaxHealth`, `GetPlayerStamina`, `GetPlayerMaxStamina`, `SendClientMessage`, `RegisterCommand`, `JsonEncode`, `JsonDecode`, `SetTimer`,
  `KillTimer`, `GetServerTime`, `Log`.
- **Stan sprawdzenia zgodności (uczciwie):**
  - sprawdzone na prawdziwym procesie `KcdMp.Server` **0.52.0**: wszystkie funkcje obecne; katalog
    rozpoznał 5604/5604 GUID-ów gry bazowej z tymi samymi klasami; `GivePlayerItem` dla
    niepołączonego gracza zwraca `false`;
  - sprawdzone na prawdziwym procesie `KcdMp.Server` **0.54.0** (protocol 138) **bez podłączonego gracza**:
    companion startuje i odpowiada, `GivePlayerItem` dla niepołączonego gracza zwraca `false`, katalog zna
    Jaspis; typy argumentów i wartości zwracanych zgadzają się z oficjalnym `KcdMp.d.lua` 0.54.0;
  - **niesprawdzone: 0.54.0 z prawdziwym klientem gry** (adres IP gracza, jego ekwipunek, skutek nadania).
  - `kt_grant` przy starcie sprawdza obecność każdej potrzebnej funkcji. Jeśli którejś brakuje, w logu
    pojawi się `grants OFF - this server lacks <nazwa>` i nadawanie pozostaje wyłączone. Bez funkcji
    potrzebnych samemu `kt_vitals` port nie jest otwierany: `NOT serving: this server lacks <nazwa>`.

## Instalacja (operator)

1. **Kopia zapasowa:** skopiuj obecny plik trybu gry (np. `gamemodes/twoj_tryb.lua`) jako
   `twoj_tryb.lua.bak`. Będzie potrzebny do rollbacku.
2. Skopiuj `kt_vitals.lua`, `kt_grant.lua` i `kt_settings.lua` obok skryptu trybu gry (folder
   z `[gamemode] script` w `server.toml`).
3. Wklej do swojego trybu 5 oznaczonych linii z `kt_host_example.lua`:
   - `require("kt_vitals")` na górze pliku;
   - `KtVitalsInit(KtVitalsSettings())` w `OnGameModeInit`;
   - `KtVitalsOnConnect(pid)` w `OnPlayerConnect`;
   - `KtVitalsOnDisconnect(pid)` w `OnPlayerDisconnect`;
   - `KtVitalsExit()` w `OnGameModeExit`.
4. Ustaw `kt_settings.lua` (sekcja niżej). Otwórz lub przekieruj **TCP** na `port`, jeśli gracze
   łączą się spoza Twojej sieci.
5. Zrestartuj serwer albo wykonaj `/reload`. Log serwera musi zawierać:
   - `[kt_grant] 1.3.0: grants ON for everyone, max 100 per request` (dostarczany `kt_settings.lua`)
     albo `[kt_grant] 1.3.0: grants OFF - the server operator has not enabled item grants`
     (`enabled = false` albo brak klucza);
   - `[kt_vitals] listening on TCP 0.0.0.0:<port>`.
6. Podaj graczom numer portu, jeśli jest inny niż `27880`. Wpisują go w trenerze: strona „Multiplayer”,
   karta „Companion serwera”, „Zapisz i połącz”.

## Konfiguracja (`kt_settings.lua`)

Plik jest czytany na nowo przy każdym `/reload`. Gdy się nie wczyta (błąd składni albo brak pliku),
companion **nie otwiera portu** i pisze `[kt_vitals] NOT serving: no settings`. Błędna wartość `bind`
zawęża nasłuch do `127.0.0.1`. Zły typ wartości (np. `per_minute = "10"`,
`enabled = "true"`) albo nieznany klucz są zgłaszane w logu i zastępowane wartością domyślną.

„Domyślnie” = wartość, gdy klucza brak. Dostarczany `kt_settings.lua` ustawia inaczej trzy klucze:
`grant.enabled = true`, `grant.who = "everyone"`, `grant.allow_address_link = true`.

| Klucz | Domyślnie | Znaczenie |
|---|---|---|
| `port` | `27880` | port TCP companiona |
| `bind` | `"0.0.0.0"` | interfejs; `"127.0.0.1"` = tylko ta maszyna |
| `link_ttl_minutes` | `720` | po ilu minutach link wygasa (`0` = do rozłączenia / nowego linku / `/kt_unlink`) |
| `rate_per_second`, `burst` | `4`, `8` | limit zapytań HTTP na adres |
| `grant.enabled` | `false` | włącza nadawanie przedmiotów (musi być dokładnie `true`); dostarczany plik: `true` |
| `grant.who` | `"admins"` | `"admins"` (`IsPlayerAdmin`) albo `"everyone"` (każdy gracz, bez rangi); dostarczany plik: `"everyone"` |
| `grant.allow_address_link` | `false` | `true` = trener powiązany automatycznie po adresie IP (bez `/kt_link`) może nadawać przedmioty tej postaci; dostarczany plik: `true` (D14, ryzyko niżej) |
| `grant.max_amount` | `100` | maksimum na jedno żądanie (serwer: 5000 na wywołanie) |
| `grant.per_minute` | `10` | żądań na gracza na minutę |
| `grant.items_per_minute` | `500` | sztuk na gracza na minutę |
| `grant.allow_quality` | `true` | gracz może wybrać jakość I–IV |
| `grant.allow_health` | `true` | gracz może wybrać stan 0–100 |
| `grant.categories` | brak | lista dozwolonych kategorii `GetItemInfo` (np. `{ "Food", "CraftingMaterial" }`) |
| `grant.deny_categories` | `{ "Money" }` | zakazane kategorie |
| `grant.deny_items` | `{}` | zakazane GUID-y klas |
| `grant.allow_unverified` | `false` | `true` = także GUID-y nieznane katalogowi (niezalecane); taki przedmiot nie ma kategorii, więc przy regułach kategorii dostaje `category_unknown` |
| `grant.allow_without_uid` | `false` | `true` = także gracze bez `GetPlayerUid` (wejście bez launchera); tożsamość wtedy tylko po nicku |
| `grant.notify_player` | `true` | linia czatu dla gracza po każdym nadaniu |
| `grant.audit_log` | `true` | linia w logu serwera po każdym nadaniu |
| `grant.cache_minutes` | `15` | jak długo pamiętany jest wynik `request_id` (ochrona przed duplikatem; minimum 5; przeżywa `/reload`) |

## Uprawnienia i linkowanie

- **Bez komendy na czacie (od 2.3.0).** Trener wysyła swój losowy kod (`X-KT-Link`, nowy przy każdym
  uruchomieniu). Przy pierwszym żądaniu z nieznanym kodem companion porównuje adres, z którego przyszło
  żądanie, z `GetPlayerIP(pid)` każdego połączonego gracza (`GetPlayers`). **Serwer sam ustala pid**;
  treść żądania nie zawiera pid, więc trener nie może wskazać innego gracza.
- Odmowy (403, trener pokazuje je jako „funkcja niedostępna” z powodem):
  `no_player_at_address` — z tego adresu nie gra nikt (VPN, przekierowanie, trener na innym komputerze);
  `ambiguous_address` — z tego adresu gra kilku graczy (wspólna sieć): companion nie zgaduje;
  `linked_elsewhere` — postać jest już powiązana z innym, **aktywnym** kodem (pierwszy aktywny trener
  wygrywa, drugi nie przejmuje powiązania). Od 2.4.1 link starszy niż `link_ttl_minutes` nie jest już
  aktywny: nowy kod (np. po ponownym uruchomieniu Item Givera) wiąże się przy najbliższym zapytaniu, a stary
  kod nie odbiera go z powrotem. Przy `link_ttl_minutes = 0` nowy kod czeka na rozłączenie gracza.
- Link z adresu odpowiada tylko na żądania z tego samego adresu i tylko póki gracz ma ten adres, nick
  i `GetPlayerUid`. Po `link_ttl_minutes` jest sprawdzany na nowo (bez udziału gracza). Znika przy
  rozłączeniu i ponownym połączeniu na tym pid. Kod raz powiązany należy do tego gracza na zawsze: po
  rozłączeniu albo wygaśnięciu nie zostanie powiązany z kimś innym z tego adresu.
- **Nadawanie przy powiązaniu po adresie decyduje `grant.allow_address_link`.** Adres IP nie jest
  tożsamością (wspólna sieć, CGNAT): ktoś z tego samego publicznego adresu, kto sam nie gra, mógłby wysłać
  żądanie przed trenerem gracza (trener gracza dostaje wtedy `linked_elsewhere`) i odczytać jego zdrowie i
  ekwipunek, a przy `allow_address_link = true` także **dodać przedmioty jego postaci**. Operator świadomie
  przyjmuje to ryzyko (D14); dostarczany `kt_settings.lua` je włącza. Przy `false` (albo braku klucza)
  `kt_grant` odmawia (`address_link_read_only`).
- Przy włączonym `allow_address_link` zostają: dokładnie jeden połączony gracz z tego adresu —
  sprawdzane **przy każdym nadaniu**, nie tylko przy powiązaniu (drugi gracz z tego adresu → odmowa
  `ambiguous_address`, nic nie zostaje nadane, ta sama prośba może przejść, gdy znowu jest jeden);
  przypięcie do gracza (pid, nick, `GetPlayerUid`) i adresu; polityka `kt_grant`; potwierdzenie z
  `GetPlayerInventory`. `GET /kt/v1/capabilities` podaje `"link": "address"`, a trener pokazuje, że
  postać ustalono po adresie.
- `/kt_link KOD` i `/kt_unlink` nadal działają (zgodność ze starszymi trenerami), ale trener ich nie
  wymaga i nie pokazuje. `/kt_link` nie przyjmie kodu, który był już powiązany po adresie. Link z
  `/kt_link` odpowiada tylko z adresu, z którego został użyty pierwszy raz (kod idzie zwykłym HTTP).
  Pamięć „kod → gracz” (`KT_VITALS_BOUND`) przeżywa `/reload` trybu gry.
- Kto może nadawać przedmioty, decyduje wyłącznie operator (`grant.who`). Trener nie wymusza rangi
  admina.

## Przebieg nadania

1. Trener wysyła `POST /kt/v1/grant` z losowym `request_id` (128 bitów).
2. Companion sprawdza: link, `request_id` w pamięci (powtórzenie → ten sam wynik, bez drugiego
   nadania), politykę operatora, katalog (`GetItemInfo`), obecność postaci w świecie, limity.
3. Liczy sztuki tej klasy w `GetPlayerInventory` przed nadaniem, wywołuje
   `GivePlayerItem(pid, klasa, ilość, stan, jakość)` i liczy po nadaniu.
4. Odpowiada:
   - `granted` — rejestr serwera urósł o dokładnie zleconą ilość (np. Jaspis `0 -> 5`);
   - `unconfirmed` — zlecone, ale rejestr tego nie pokazuje (czat: „NOT confirmed”);
   - odmowa z kodem (`not_admin`, `bad_amount`, `bad_item`, `unknown_item`, `category_denied`,
     `category_unknown`, `item_denied`, `no_uid`, `quota`, `not_in_world`, `disconnected`,
     `grant_disabled`, `server_api_missing`, `address_link_read_only`, `ambiguous_address`);
   - `give_error` (status `unknown`) — `GivePlayerItem` zgłosiło błąd; wynik zapamiętany, nigdy
     niepowtarzany.
5. Trener ponawia zgubione odpowiedzi wyłącznie z tym samym `request_id` (do 6 prób). Brak
   odpowiedzi nigdy nie jest pokazywany jako dodanie przedmiotu.

**Add Multiple i limity:** partia to osobne nadania po kolei. Po przekroczeniu `per_minute` trener
czeka na serwer (do ok. 80 s na pozycję), więc przy domyślnych `10` na minutę duża partia trwa kilka
minut; można ją przerwać („Cancel remaining”). Partia zatrzymuje się sama przy braku połączenia,
wyniku nieznanym, braku lub wygaśnięciu linku i przy wyłączonym nadawaniu.

## Logowanie

- **Log serwera:**
  - start: `[kt_grant] 1.3.0: grants ON/OFF ...`, `[kt_vitals] listening on TCP ...`;
  - każde nadanie (`audit_log`): `[kt_grant] <postać> (pid N) <- 5x bsmt_jaspis <GUID> q=nil h=100 confirmed=true`;
  - błędy konfiguracji i błędy API (`GivePlayerItem raised: ...`).
- Kody linków nie trafiają do logu serwera ani do logu trenera. Log trenera nie zawiera adresu
  serwera ani nicku.

## Odinstalowanie i rollback

**Szybkie wyłączenie samego nadawania** (bez zmian w trybie gry): w `kt_settings.lua` ustaw
`grant = { enabled = false }`, potem `/reload`. Log pokaże `grants OFF`.

**Pełne usunięcie:**
1. Przywróć kopię zapasową trybu gry (`twoj_tryb.lua.bak` → `twoj_tryb.lua`) albo usuń z niego
   5 wklejonych linii.
2. Usuń `kt_vitals.lua`, `kt_grant.lua`, `kt_settings.lua` z folderu trybu gry.
3. Zrestartuj serwer (pełny restart zamyka też nasłuch TCP; samo `/reload` z usuniętym
   `KtVitalsExit` mógłby zostawić port otwarty do restartu).
4. Zamknij przekierowanie portu TCP, jeśli było otwarte.

**Powrót do poprzedniej wersji pakietu:** podmień trzy pliki Lua na te z poprzedniego ZIP-a
i zrestartuj serwer. Pakiet nie zapisuje nic na dysku ani w bazie danych serwera, więc nie ma
danych do migracji. Pamięć `request_id` żyje tylko w pamięci procesu.

## Test akceptacyjny: Jaspis ×5

1. Operator: dostarczany `kt_settings.lua` (`enabled = true`, `who = "everyone"`,
   `allow_address_link = true`), `/reload`. Gracz: zwykły (bez rangi), jedyny z tego adresu IP, bez
   `/kt_link`.
2. Strona „Przedmioty” → wyszukaj „Jaspis”.
   Sprawdź: ID `e0db7ff2-cde0-455f-9af8-ce4f39055196`, kategoria „Crafting material”, waga 0,55.
3. Amount 5, zaznacz „Health / condition” = 100, jakość „item's own” → „Add to Inventory” → „Add”.
4. Oczekiwane:
   - trener: `Added 5x Jasper to <postać> - confirmed by the server's inventory records (a -> a+5); weight +5 x 0.55 = 2.75`;
   - czat: `[kt] added 5x Jasper`;
   - log serwera: `[kt_grant] <postać> (pid N) <- 5x bsmt_jaspis e0db7ff2-... q=nil h=100 confirmed=true`;
   - w grze: Jaspis 5 sztuk, stan 100%, ciężar postaci +2,75.

## Bezpieczeństwo

- Endpoint to zwykły HTTP. Jeśli nadawanie jest włączone, wystaw port tylko tam, gdzie to konieczne.
- Kod linku (50 bitów, nowy przy każdym uruchomieniu trenera) wiąże żądania z jednym graczem; powiązanie
  powstaje po adresie IP (wyżej: „Uprawnienia i linkowanie”).
  `/kt_link` (opcjonalny) nie jest komendą `secret`, bo SDK zabrania przechowywania jej argumentu, a companion musi
  go przechować.

## Testy

`lua tests/lua/test_kt_vitals.lua` i `lua tests/lua/test_kt_grant.lua` z katalogu głównego
repozytorium trenera (Lua 5.4). To testy na **mockowanym** API serwera, a nie testy na prawdziwym
serwerze.
