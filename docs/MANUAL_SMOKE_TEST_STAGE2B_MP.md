# Test manualny — Stage 2B MP (KCD:MP): panel „Multiplayer (KCD:MP)” + poprawka attach

> **Nieaktualne od 2026-12-24 (D14).** Trener nie prosi o `/kt_link` i go nie pokazuje: companion
> (kt_vitals 2.4.0) wiąże go z postacią po adresie IP. Kroki z `/kt_link` poniżej dotyczą tylko starych
> wersji. Aktualna procedura: `docs/MP_REAL_TEST_REPORT.md`, testy 6 i 7.

Status: **procedura, jeszcze NIE uruchomiona w prawdziwym kliencie KCD:MP.** Do czasu testu
użytkownika nic z tego nie jest „real-game verified”.

Logi:
- trener: `%LOCALAPPDATA%\KCD2Trainer-V2\logs\trainer.log` (nadpisywany przy każdym starcie gry);
- loader: `...\logs\loader.log`;
- klient KCD:MP: `%LOCALAPPDATA%\KcdMp\client.log`.

Nie otwieraj `KcdMp\chat.log` (prywatny czat). Nie wklejaj nigdzie adresu serwera ani nicku.

## Część A — dowolny serwer KCD:MP (bez companiona)

Sprawdza: wykrycie trybu, status sesji z `http_status`, uczciwe „Unavailable” dla zdrowia
i staminy, poprawkę attach.

1. Uruchom `build\KCD2Trainer-V2.exe` (tray), a potem grę przez launcher KCD:MP. Kolejność jak
   w teście SP: loader czeka na grę.
2. Po wejściu do świata (~30–60 s) sprawdź `trainer.log`. Muszą być te linie, w tej kolejności
   (czas pomijamy):
   - `KCD2Trainer-V2 attaching`
   - `Dx12Renderer: try_install() succeeded on attempt 1`
   - `session: multiplayer (KCD:MP) (KcdMp_client.dll loaded: yes, version 0.54.0, protocol 138, -KcdMp_connect address: present)`
     (od D16 linia niesie wersję klienta i protokół; aktualna procedura 0.54.0: `MP_REAL_TEST_REPORT.md`)
   - przy pierwszym uruchomieniu: `mp: no mp.ini yet - wrote a commented template (no companion configured)`
   - `mp: companion_port not set; the client's script system is NOT used in KCD:MP sessions ...`
   - `mp: worker started (server status every 10 s, companion every 1 s)`
   - `mp: session ok` **albo** `mp: session unavailable - <powód>` (patrz niżej)
   - `GameEngine: attach attempt 1 not ready - gEnv found by vote but not initialised yet - script system (gEnv+0x28): not set yet; console (gEnv+0xa8): not set yet (retrying every 1 s, up to 180 s)`
     — oczekiwane we wczesnej fazie startu (diagnoza z 2026-12-22)
   - `GameEngine: attach() succeeded on attempt N (~N-1 s after the first try)` — **kluczowy
     wynik poprawki**. Oczekujemy N rzędu 20–40.
   - `GameEngine: multiplayer session - attach kept as a read-only diagnostic; the CharacterManager::Update tick hook and client-side Lua polling are not installed`
   - blok podsumowania z `game mode: multiplayer (KCD:MP)` oraz
     `engine: found (gEnv validated) - diagnostic only in multiplayer: no tick hook, no client Lua`.
3. W grze naciśnij INSERT. Widoczne okna: „KCD2Trainer-V2 - Stage 2A” oraz
   **„KCD2Trainer-V2 - Multiplayer (KCD:MP)”**. Okno „Player State (Single Player)” **nie** może
   się pojawić.
   - Sekcja **Session**: nazwa serwera, Level, Game mode, Server version, Players x / y, Uptime,
     World time i „Your name on the server's player list: listed: yes / no / cannot tell”.
   - Sekcja **Your character**: pomarańczowe `Unavailable` z powodem
     `companion not configured: set companion_port ...` oraz linia `Link command: /kt_link XXXXXXXXXX`.
4. `client.log` dla tej sesji **nie** powinien zawierać nowych odmów `kt_out` / `SetCVar` od
   trenera. Trener w MP nie wywołuje Lua klienta.

Kryteria PASS dla A:
- wszystkie linie z punktu 2 są obecne;
- `attach() succeeded` pojawia się;
- panel MP wyświetla się zamiast panelu SP;
- Session pokazuje dane albo dokładny powód;
- Your character pokazuje `Unavailable` z powodem i **nie** pokazuje żadnych liczb;
- gra nie ma crasha, a INSERT, ESC i kamera działają jak w Stage 2A.

Kryteria FAIL dla A:
- crash;
- brak linii `session:`;
- tryb `single-player` w sesji KCD:MP;
- jakiekolwiek liczby zdrowia lub staminy bez companiona;
- panel SP w MP;
- `attach() gave up after 180 attempts` (zapisz pełną linię z powodem);
- odmowy `kt_out` w `client.log` z tej sesji.

Możliwe powody w Session (każdy to poprawne, uczciwe zachowanie, nie błąd trenera):
- `status endpoint unreachable: ... (12029)` — serwer ma `http_status = false` albo TCP na porcie
  gry jest zamknięty;
- `the server answered HTTP 503: nobody can join it right now` — udokumentowane znaczenie 503.

## Część B — serwer z companionem `kt_vitals` (wymaga operatora serwera)

1. Operator instaluje `kcdmp-companion/kt_vitals` według jego README, np. na porcie 27880, i
   otwiera TCP 27880. W logu serwera musi być `[kt_vitals] listening on TCP 0.0.0.0:27880`.
2. Gracz wpisuje w `%LOCALAPPDATA%\KCD2Trainer-V2\mp.ini`: `companion_port = 27880`.
   Uruchom grę i trener jak w A.
3. `trainer.log`: `mp: companion_port 27880; ...`, potem
   `mp: vitals unavailable - not linked yet: type  /kt_link XXXXXXXXXX  in the game chat (the companion refused the code)`.
4. W panelu kliknij **Copy** przy `/kt_link ...`. W czacie gry wklej komendę i wyślij. Serwer
   odpowiada `[kt_vitals] linked: ...`.
5. W ciągu około 1 s:
   - `trainer.log` ma `mp: vitals ok`;
   - panel pokazuje `Health:  x / y` i `Stamina: x / y`.
6. Weryfikacja wartości:
   - otrzymaj obrażenia (walka, upadek), a Health spada w ciągu około 1 s;
   - biegnij, a Stamina spada; odpocznij, a Stamina rośnie;
   - porównaj z paskami w HUD. Dokumentacja KCD:MP mówi, że pasek staminy pokazuje dokładnie tę
     liczbę.
7. Śmierć: pojawia się `State: dead`. W trakcie ładowania lub respawnu pojawia się `Unavailable`
   z powodem `... not in the world ...`, bez starych liczb.
8. Wyjdź z serwera i wróć bez restartu trenera. Link wygasł, więc panel ponownie pokazuje
   `not linked yet`. To poprawne: trzeba ponownie wpisać `/kt_link`.

Kryteria PASS dla B:
- link działa;
- wartości zmieniają się zgodnie z HUD w ciągu około 1–2 s;
- przy braku danych zawsze jest powód, a nie liczba;
- nie ma crasha.

Kryteria FAIL dla B:
- liczby rozbieżne z HUD;
- liczby widoczne przy `not linked` lub `not in world`;
- crash;
- `mp: vitals unavailable - companion protocol error ...` (zapisz pełną linię).

## Zamknięcie

Zamknij grę normalnie. Zgodnie z `src/dll/entry.cpp` przy zakończeniu procesu DLL nic nie loguje.
Brak linii „detaching” jest więc oczekiwany. `loader.log`: `game closed (pid ...)`.

Do raportu z testu dołącz:
- linie `session:`, `mp:` i `GameEngine:`;
- blok podsumowania;
- zrzut panelu (bez adresu serwera i nicku).
