# kt_vitals — companion serwerowy KCD2Trainer-V2 dla KCD:MP

`kt_vitals.lua` instaluje **operator serwera KCD:MP** w swoim trybie gry. Pozwala trenerowi
KCD2Trainer-V2 jednego gracza odczytać **wyłącznie zdrowie i staminę tego samego gracza**,
dokładnie tak, jak liczy je serwer. Nic więcej i nikogo innego.

Dlaczego to w ogóle jest potrzebne:
- w KCD:MP zdrowie i stamina są autorytatywne po stronie serwera;
- skrypty klienta działają w piaskownicy, a Lua guard klienta ogranicza każdy skrypt
  (docs.kcd-mp.com);
- trener nie ma więc **żadnej udokumentowanej, autoryzowanej drogi** po te dane po stronie
  klienta. Nie obchodzimy zabezpieczeń klienta: pytamy serwer, za zgodą jego operatora.

## Co robi

- Rejestruje komendę czatu `/kt_link <kod>` (`RegisterCommand`).
- Wystawia jeden endpoint HTTP: `GET /kt/v1/vitals` z nagłówkiem `X-KT-Link: <kod>`. Działa na
  osobnym porcie TCP przez luanet `TcpListener`, odpytywany nieblokująco z `SetTimer`.
- Odpowiada JSON-em: `{"v":1,"linked":true,"inWorld":true,"dead":false,"health":..,"maxHealth":..,"stamina":..,"maxStamina":..}`.
- Nieznany lub wygasły kod daje `403 {"error":"not_linked"}`. Za dużo zapytań z jednego adresu
  daje `429`. Inna ścieżka daje `404`.
- **Tylko odczyt.** Nie zmienia stanu żadnego gracza.
- Używa wyłącznie udokumentowanego API serwera: `RegisterCommand`, `SendClientMessage`,
  `GetPlayerName`, `IsPlayerConnected`, `IsPlayerInWorld`, `IsPlayerDead`, `GetPlayerHealth`,
  `GetPlayerMaxHealth`, `GetPlayerStamina`, `GetPlayerMaxStamina`, `GetPlayerUid`, `GetServerTime`,
  `SetTimer`, `KillTimer`,
  `JsonEncode` i `Log`, plus luanet.

## Instalacja (operator serwera)

1. Skopiuj `kt_vitals.lua` do folderu ze skryptem trybu gry, obok niego (np. `gamemodes/`).
2. W swoim trybie gry:
   ```lua
   require("kt_vitals")                 -- na górze pliku trybu

   function OnGameModeInit()
     -- ... Twój kod ...
     KtVitalsInit({ port = 27880 })     -- port TCP companiona (dowolny wolny)
   end

   function OnPlayerDisconnect(pid, reason)
     KtVitalsOnDisconnect(pid)          -- link wygasa przy wyjściu gracza
     -- ... Twój kod ...
   end

   function OnGameModeExit()
     KtVitalsExit()                     -- zamyka gniazdo TCP przed przeładowaniem/stopem trybu
     -- ... Twój kod ...
   end
   ```
   `KtVitalsInit` nigdy nie rzuca błędu do Twojego `OnGameModeInit`. Jeśli port jest zajęty, log
   serwera zawiera `[kt_vitals] NOT serving: <powód>`, a reszta Twojej inicjalizacji działa dalej.
3. Otwórz lub przekieruj **TCP** na wybranym porcie (np. 27880), jeśli gracze łączą się spoza
   Twojej sieci.
4. Podaj graczom numer portu. Wpisują go w `%LOCALAPPDATA%\KCD2Trainer-V2\mp.ini` jako
   `companion_port = 27880`.

Opcje `KtVitalsInit`:
- `port` (wymagany);
- `bind` (domyślnie `"0.0.0.0"`, dla testu lokalnego `"127.0.0.1"`);
- `rate_per_second` (domyślnie 4) i `burst` (domyślnie 8): limit zapytań na adres;
- `poll_ms` (domyślnie 50).

## Użycie (gracz)

1. Uruchom grę przez KCD:MP z trenerem. Panel „Multiplayer (KCD:MP)” (INSERT) pokazuje komendę
   `/kt_link XXXXXXXXXX` i przycisk **Copy**.
2. Wpisz tę komendę w czacie gry. Serwer odpowiada `[kt_vitals] linked: ...`.
3. Panel pokazuje zdrowie i staminę w ciągu około 1 sekundy.

Każde uruchomienie trenera generuje nowy kod (`BCryptGenRandom`, 50 bitów). Link wygasa po
rozłączeniu. Jeśli numer gracza (pid) dostanie ktoś inny, link jest odrzucany. Sprawdzany jest nick
oraz `GetPlayerUid`, czyli identyfikator instalacji gry, gdy klient go wysłał. Gracz, który wrócił
z nowym pid, może podać ten sam kod ponownie; nieaktualny link zostaje przejęty.

## Bezpieczeństwo i ograniczenia

- Kod jednorazowy działa jak hasło do odczytu **Twojego** zdrowia i staminy. Kto go zna, widzi
  tylko te dwie wartości (plus `inWorld` i `dead`).
- `/kt_link` **nie** jest komendą `secret`. Dokumentacja KCD:MP mówi, że handler komendy `secret`
  „nie może logować ani przechowywać” argumentu, a companion musi kod przechowywać. Wpisany kod
  nie jest hasłem do konta, tylko kodem parowania na jedną sesję.
- Endpoint to zwykły HTTP. Nie przesyła żadnych danych konta.
- Każde połączenie jest obsługiwane w osobnym `pcall` i zawsze zamykane. Uszkodzony klient nie
  zablokuje nasłuchu.
- Limit zapytań jest liczony na adres IP. Gracze za jednym NAT dzielą limit: domyślnie 4 na
  sekundę i 8 w serii. Trener odpytuje raz na sekundę, więc przy więcej niż 4 graczach za jednym
  NAT zwiększ `rate_per_second`.
- Zweryfikowano na prywatnym, lokalnym `KcdMp.Server 0.52.0` (bez listy publicznej):
  - `listening on TCP ...`;
  - odpowiedzi 403, 404 i 429;
  - limit zapytań uzupełnia się z czasem;
  - pełny przebieg z poller-em trenera daje `not_linked` z dokładnym powodem w panelu.
- **Niezweryfikowane:** odpowiedź 200 z wartościami prawdziwego gracza. Lokalny serwer 0.52 nie
  przyjmuje klienta 0.53, więc to wymaga testu na prawdziwym serwerze (procedura:
  `docs/MANUAL_SMOKE_TEST_STAGE2B_MP.md`).

Testy (mockowane API, Lua 5.4): `lua tests/lua/test_kt_vitals.lua` z katalogu głównego repozytorium.
