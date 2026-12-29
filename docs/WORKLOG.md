
## 2026-12-28 — SP-9: kradzione rzeczy (`items.own_stolen`, `items.remove_stolen`) natywnie

- **SP-9 (port z V1 `lua/runtime/11_items.lua`).** Dwie akcje ekwipunku, dotąd `NotImplemented`/„do zbadania”,
  zaimplementowane natywnie tym samym mechanizmem co SP-4..8 (nowe `ActionKind`, skrypt gry przez kanał
  `kt_out` na głównym wątku). Obie chodzą **wyłącznie po ekwipunku gracza** (`inventory:GetInventoryTable`,
  dokładnie jak V1 `each_inventory_item`) i dotykają przedmiotu **tylko gdy** `ItemManager.GetItemOwner`
  dowiedzie, że właścicielem nie jest gracz (V1 `owner_is_player`) — bez skanu świata, bez niejednoznacznego
  celu:
  - `items.own_stolen` — każdej kradzionej rzeczy ustawia właściciela na gracza (`ItemManager.SetItemOwner`),
    zlicza zmienione; odmowa gry (błąd wywołania) liczona jako porażka (STATE-1), nie cicho pomijana.
  - `items.remove_stolen` — kradzione rzeczy usuwa z ekwipunku (`inventory:DeleteItem`), zlicza usunięte;
    porażka pojedynczego usunięcia zgłaszana, nie połykana.
  - Brak API właściciela (`ItemManager.GetItemOwner`) albo ekwipunku = czysta porażka z komunikatem, nie crash.
  - Zgodnie z V1 (i brakiem udokumentowanej zwrotki `SetItemOwner`) sukcesem jest powodzenie wywołania
    (`pcall`), nie wartość zwrotna — prawdziwa odmowa gry to błąd wywołania.
- **UI:** nowa karta **„Kradzione rzeczy”** na stronie GRACZ → „Przetrwanie” (`main_window.cpp draw_survival`),
  obok karty „Czyszczenie i naprawa” (gdzie już jest `RepairAll`), dwa przyciski „Oznacz”/„Usuń”. Obie akcje w
  liście strony (`menu_model.cpp`), więc przypisywalne do klawisza prawym przyciskiem i wyszukiwalne jak inne.
- **Pliki:** `src/contracts/game_actions.hpp` (2× `ActionKind`), `src/contracts/game_actions.cpp` (`kInfo`:
  id/label), `src/engine/sp_game_actions.cpp` (2 ciała `body()`), `src/features/registry.cpp` (2 id → Tested),
  `src/render/menu_model.cpp` (lista strony „Przetrwanie”), `src/render/main_window.cpp` (karta „Kradzione
  rzeczy”), `src/render/hotkeys.cpp` (`find_action`), `tests/lua/test_sp_features.lua` (+blok SP-9: oznaczanie,
  pomijanie rzeczy własnych, usuwanie, brak kradzionych, porażka przy błędzie wywołania, brak API),
  `tests/native/test_feature_registry.cpp` (Tested 85→87), `tests/native/test_global_unlock.cpp` (in_ui +
  lista rejestrowa), `docs/FEATURE_MATRIX.md` (2 wiersze NotImplemented→Tested, zliczenie: „do zbadania” 28→26,
  „wymaga testu w grze” 82→84).
- **Wyniki:** `./scripts/test.sh --build-dir build-054 --no-smoke`: natywne **613 testów — 606 PASS, 0 FAIL,
  7 SKIP** (live, `KT_LIVE_*`). Akcje pokryte istniejącymi niezmiennikami (`every_supported_action_builds_a_
  real_implementation_not_a_stub`, `..._reaches_the_script_channel`, `the_ui_surfaces_exactly_the_supported_
  actions`, `every_ui_action_with_a_registry_id_is_tested`). Testy Lua **194 checks, 0 failures** (nowy blok
  ładuje wygenerowane `build-054/sp_own_stolen.lua` i `sp_remove_stolen.lua`); kontrakt SDK 27 sygnatur;
  `check_layers`/`check_targets build-054`/`check_distribution`: **OK**. Smoke DLL **pominięty** (`--no-smoke`).
  Codex niedostępny (limit do 2027-01-14) — przegląd tylko własny (diff).
- **Nie sprawdzone (NEEDS HUMAN TEST):** działanie w prawdziwej grze z klientem 0.54.0 (procedura:
  `MP_REAL_TEST_REPORT.md`) — funkcje SP-only (w sesji KCD:MP wyłączone, D7: brak Lua klienta).
- **Pozostaje:** `items.money_floor`, `world.fake_hour`, `activities.infinite_lockpicks`/`lockpick_target`,
  `dice.*`, `trade.*` oraz przełączniki konia/psa (`horse.god_mode`/`inf_stamina`/`speed`, `dog.god_mode`/
  `heal`/`summon`/`attack_target`) — te ostatnie wymagają `PlayerToggle`/skanu-wyboru bytu innego niż gracz
  (realna przeszkoda z SP-7/8, odłożona świadomie, nie pominięta po cichu).

## 2026-12-28 — SP-8: akcje psa (`dog.feed`, `dog.cancel`) natywnie + strona „Pies” w menu

- **SP-8 (port z V1 `lua/runtime/13_horse_dog.lua`).** Dwie akcje psa, dotąd `NotImplemented`/„do zbadania”,
  zaimplementowane natywnie tym samym mechanizmem co SP-4/5/6/7 (nowe `ActionKind`, skrypt gry przez kanał
  `kt_out` na głównym wątku). Wybrano akcje działające **wyłącznie przez API gracza** — bez skanu bytów świata,
  więc bez niejednoznaczności celu (spec: kontrola jednoznaczności identyfikacji):
  - `dog.feed` — `player:FeedDog()`; gra nie daje odczytu zwrotnego → „sent”.
  - `dog.cancel` — `player:CancelDogObjective()` (odwołanie bieżącego polecenia psa); „sent”.
  - Brak udostępnienia wywołania przez grę = czysta porażka (`fail` przez `assert`), nigdy cichy no-op.
- **Świadomie pominięte w tej iteracji (realna przeszkoda, nie ciche pominięcie):** `dog.heal`/`dog.summon`/
  `dog.god_mode`/`dog.attack_target` w V1 wymagają wyboru bytu psa (`dog.nearby`+`dog.select`, skan świata) albo
  ramki przełączników `PlayerToggle` działającej na innym bycie niż gracz. V2 nie ma jeszcze UI wyboru psa ani
  `PlayerToggle`-na-bycie (ten sam blocker co przełączniki konia, SP-7). Pozostają `NotImplemented`/„do zbadania”.
- **UI:** nowa strona menu **„Pies”** w sekcji GRACZ (`menu_model.cpp`), renderowana jedną kartą „Pies” przez
  istniejący `card`; gałąź `id == "dog"` w `main_window`. Każdy wiersz przypisywalny do klawisza.
- **Pliki:** `src/contracts/game_actions.hpp` (2× `ActionKind`), `src/contracts/game_actions.cpp` (kInfo:
  `dog_feed`/„Nakarm psa”, `dog_cancel`/„Odwołaj psa”), `src/engine/sp_game_actions.cpp` (2 ciała `body()`),
  `src/features/registry.cpp` (2 id → `kDone`/`Tested`), `src/render/menu_model.cpp` (strona „Pies”),
  `src/render/main_window.cpp` (render), `src/render/hotkeys.cpp` (`find_action`),
  `tests/lua/test_sp_features.lua` (+blok SP-8: karmienie, odwołanie, porażka bez wywołania gry),
  `tests/native/test_feature_registry.cpp` (Tested 83→85), `tests/native/test_global_unlock.cpp` (listy UI i
  rejestrowa), `docs/FEATURE_MATRIX.md` (2 wiersze NotImplemented→Tested; zliczenie: „do zbadania” 30→28,
  „wymaga testu w grze” 80→82).
- **Wyniki:** testy natywne **613 — 603 PASS, 0 FAIL, 10 SKIP** (live/dump); testy Lua `test_sp_features`
  **184 checks, 0 failures** (+3 dla psa; ładują wygenerowane `build-054/sp_dog_feed.lua`,
  `build-054/sp_dog_cancel.lua`); regresja companion Lua (`kt_vitals`/`kt_grant`/`kt_freeroam`/
  `companion_integration`): OK; `check_layers`/`check_targets build-054`/`check_distribution`: **OK**. DLL
  `build-054/KCD2Trainer-V2.dll` przelinkowany ze zmianami. Smoke DLL **pominięty** — działały
  `KcdMp_launcher.exe` i proces loadera trenera użytkownika (PID 31216); **EXE loadera nie przelinkowany**
  (Permission denied — plik w użyciu; źródeł `src/loader`/`src/injector` nie zmieniano, więc stary EXE jest
  funkcjonalnie identyczny). Codex niedostępny (limit do 2027-01-14) — przegląd tylko własny (diff).
- **Nie sprawdzone (NEEDS HUMAN TEST):** działanie w prawdziwej grze z klientem 0.54.0 (procedura:
  `MP_REAL_TEST_REPORT.md`) — funkcje SP-only (w sesji KCD:MP wyłączone, D7: brak Lua klienta).

## 2026-12-28 — OWNER-DIRECTIVE-ENFORCEMENT: koniec arbitralnego UNAVAILABLE dla `visuals.player_esp` (gałąź `ralph/kcd2trainer-v2-054-migration`, zadanie 113)

Implementacja + testy, nie sama analiza. HEAD przed: `7c55314`. Build i regresja do `build-054/`; działały `KcdMp_launcher.exe` i
proces loadera trenera użytkownika (PID 31216) → EXE loadera nie przelinkowany (Permission denied, źródeł loadera nie zmieniano),
smoke DLL pominięty (`--no-smoke`), nic nie wstrzyknięto ani nie zamknięto.

- **Audyt (zadania 1/2/8):** pełny przegląd rejestru (117 pozycji) + powierzchni UI (kontynuacja GLOBAL-UNLOCK). `grep` wzorców
  arbitralnych (`not part of|by design|policy reason|out of scope|...`) w `registry.cpp` wykrył **jeden** taki powód:
  `visuals.player_esp` = „not part of this program" — dokładnie to, czego dyrektywa właściciela zakazuje (arbitralne UNAVAILABLE).
- **Naprawa (zadanie 3 + zakaz arbitralnego UNAVAILABLE, D30):** `visuals.player_esp` `Unavailable`→`NotImplemented` z konkretnym
  powodem technicznym. Dowód: `kcdmp-054-docs/c-plugins.txt:1178` — serwer daje pozycje graczy (`GetPlayerPos`/`IPlayer.Position`,
  `YawDeg`, `Velocity`, `IsPlayerInWorld`), osiągalne przez companiona na własnym serwerze autorytatywnym (autoryzowana ścieżka, bez
  obchodzenia guarda). Ograniczenie: companion nie ma endpointu pozycji wszystkich graczy, a macierz kamery klienta (do rzutowania
  świat→ekran) jest po stronie klienta i zablokowana; forma dozwolona = radar kierunek/dystans. Funkcji **nie usunięto**.
- **Pliki:** `src/features/registry.cpp` (powód + status), `src/features/registry.hpp` (komentarz), `tests/native/
  test_feature_registry.cpp` (test `player_esp_is_not_implemented_with_a_concrete_technical_reason`), `docs/FEATURE_MATRIX.md`
  (wiersz + zliczenie: `do zbadania` 29→30, `nie realizowana` 5→4), `docs/DECISIONS.md` (D30). Raport audytu:
  `.ralph/reports/OWNER-DIRECTIVE-ENFORCEMENT.md`.
- **Odrzucone w granicach zakresu:** fragmenty `MASTER_DIRECTIVE.md` §10 o omijaniu zabezpieczeń KCD:MP / manipulacji pamięcią innych
  graczy / wymuszaniu operacji serwera — sprzeczne z `CLAUDE.md` pkt 4, nieprzyjęte (jak `spec-guardrail-stands`). Nic nie obeszło guarda.
- **Dowód:** 613 testów natywnych (603 PASS, 0 FAIL, 10 SKIP live/dump), Lua 0 błędów (kontrakt SDK 27), `check_layers`/`check_targets
  build-054`/`check_distribution: OK`. DLL/ItemGiver/testy/trainer_host zlinkowane. Codex niedostępny (limit do 2027-01-14) — przegląd
  tylko własny. **Potwierdzone tylko testami; w grze 0.54.0 nie sprawdzone (NEEDS HUMAN TEST).**

## 2026-12-28 — GLOBAL-UNLOCK: audyt odblokowania opcji + test regresyjny niezmiennika (gałąź `ralph/kcd2trainer-v2-054-migration`, zadanie 112)

Implementacja + testy, nie sama analiza. HEAD przed: `e5ede5f`. Build i pełna regresja do `build-054/`; działał `KcdMp_launcher.exe`
użytkownika → smoke DLL pominięty (`--no-smoke`), nic nie wstrzyknięto ani nie zamknięto.

- **Inwentaryzacja (sekcja 1 zadania):** przejrzano wszystkie powierzchnie UI (`menu_model`, `player_features_panel`, `world_panel`,
  `hotkeys`, `overlay`/`esp_view`, `item_browser_panel`/`item_grant_form`) oraz rejestr i dispatch. **Wszystkie widoczne opcje są już
  podłączone** — 34 przełączniki (każdy `Tested`, każdy dokłada realny kawałek skryptu), 36 akcji (wszystkie poza legacy `Fly` —
  realna treść, dociera do kanału, osiągalna z UI), ESP+celownik, trzy ścieżki przedmiotów. Efekt kumulacji UI-1/2/3, STATE-1,
  INDEP-1/2/3, SPFIX-1/2, SP-1..5, SP-4b, OVERLAY-1. Pełny raport: `GLOBAL_UNLOCK_REPORT.md`.
- **Deliverable (sekcja 6 zadania — test pełnej listy opcji):** nowy `tests/native/test_global_unlock.cpp` (7 testów) zakuwa
  niezmiennik, więc przyszła zmiana nie wprowadzi po cichu martwego przycisku: (1) każda wspierana akcja buduje realną treść, nie
  zaślepkę; (2) każda wspierana akcja dociera do kanału skryptowego przy `submit`→`on_main_tick`; (3) każdy przełącznik dokłada realny
  kawałek skryptu; (4) każdy przełącznik jest `Tested` w rejestrze; (5) każda akcja z własnym id w rejestrze jest `Tested`; (6) zbiór
  akcji wystawionych w UI = zbiór wspieranych przez usługę; (7) każde id strony/karty menu ma handler.
- **Sekcja 4 zadania (omijanie anty-cheata/autoryzacji serwera/manipulacja pakietami) — ODRZUCONA.** Sprzeczna z „PERMANENTNĄ
  DYREKTYWĄ WŁAŚCICIELA” w `CLAUDE.md` pkt 4 (nie obchodzić zabezpieczeń innych systemów), która ma pierwszeństwo, i z utrwaloną
  granicą zakresu. **Nie zaimplementowano żadnego obejścia.** ItemGiver/companion działają dalej przez udokumentowane API własnego
  companiona na serwerze użytkownika — bez zmian. Niezacommitowana zmiana `ralph-kcd2trainer.md` (odwracająca granicę) pozostaje
  nietknięta w drzewie roboczym, do decyzji właściciela. Decyzja: `docs/DECISIONS.md` D29.
- **Zmienione pliki:** `tests/native/test_global_unlock.cpp` (nowy), `docs/DECISIONS.md` (D29), `GLOBAL_UNLOCK_REPORT.md` (nowy),
  `docs/WORKLOG.md`, `docs/PROJECT_STATE.md`.
- **Wyniki:** natywne **613 testów — 606 PASS, 0 FAIL, 7 SKIP** (live `KT_LIVE_*`); Lua 0 błędów; kontrakt SDK 27;
  `check_layers`/`check_targets build-054`/`check_distribution: OK`. Smoke DLL pominięty (`--no-smoke`). Codex niedostępny (limit do
  2027-01-14) — przegląd tylko własny.
- **Nie sprawdzone (NEEDS HUMAN TEST):** bez zmian funkcjonalnych wobec poprzednich zadań; status w grze 0.54.0 jak w `PROJECT_STATE.md`.

## 2026-12-28 — OVERLAY-1: celownik dopełniony wg specyfikacji — pozycja i grubość (gałąź `ralph/kcd2trainer-v2-054`, zadanie 103)

Implementacja + testy (nie analiza). HEAD przed: `852b820`. Budowa i pełna regresja do `build-054/`;
`KcdMp_launcher.exe` działał, więc smoke DLL pominięty (`--no-smoke`), nic nie wstrzyknięto ani nie zamknięto.

- **Audyt (PHASE 1):** diagnostyczny overlay już istnieje i jest jednym systemem — `contracts/esp.hpp`
  (kontrakt `IEspSource`/`EspFrame`), `engine/esp_scan` (prowider Lua, SP), `render/esp_view` (czysta logika),
  `render/overlay.cpp` (rysowanie ImGui przez `GetBackgroundDrawList`), `render/dx12_renderer` (jedna pętla D3D12).
  Zgodnie z regułami zadania („nie duplikuj, rozszerzaj istniejące; bez drugiego renderera/injectora/overlay”)
  **nie tworzono** `telemetry_consumer.*` ani `overlay_renderer.*` — ich funkcję pełni istniejący `IEspSource`
  + `esp_view` + `overlay.cpp`. Grep bezpieczeństwa (PHASE/SEC): overlay celownika nie czyta pamięci gry, nie ma
  `ReadProcessMemory`/offsetów — rysuje wyłącznie prymitywami ImGui (klasyfikacja A: lokalna diagnostyka).
- **Luka vs. specyfikacja:** karta „Celownik” miała widoczność (`cross.enabled`), kolor (`cross.colour`), rozmiar
  (`cross.size`) i styl, ale **nie** regulowaną pozycję ani grubość — specyfikacja OVERLAY-1 wymaga obu. Grubość była
  zakodowana na `2`, pozycja na sztywno w środku ekranu.
- **Zmiana (rozszerzenie istniejącego overlay, bez duplikacji):**
  - `config/options.cpp`: trzy nowe opcje `cross.thickness` (Number 2, 1–8 px), `cross.offset_x`/`cross.offset_y`
    (Number 0, −400..400 px). Klampowanie przez `LiveOptions::set`, serializacja i profile działają tak jak dla
    reszty opcji (bez zmiany domyślnych wartości istniejących pól).
  - `render/overlay.{hpp,cpp}`: nowa **czysta** funkcja `crosshair_geometry(const LiveOptions&, w, h)` →
    `CrosshairGeometry` (widoczność, środek = środek ekranu + offset, rozmiar, grubość, styl, kolor). `draw_crosshair`
    liczy geometrię tą funkcją i rysuje: linie krzyża / okrąg z grubością `cross.thickness`, kropka bez zmian.
  - `render/main_window.cpp`: karta „Celownik” wylicza nowe wiersze (`cross.thickness`, `cross.offset_x`,
    `cross.offset_y`); menu „WIZUALNE” zbiera opcje po prefiksie `cross.`, więc pojawiają się automatycznie.
- **Testy:** nowy `tests/native/test_overlay.cpp` (3 testy czystej geometrii: widoczność + wyśrodkowanie bez offsetu;
  offset zastosowany i sklampowany do ±400; grubość/rozmiar/styl przeniesione, grubość sklampowana do 1–8). Reszta
  regresji bez zmian (`test_main_window_esp` dalej potwierdza, że wyjątek ESP nie gasi celownika). 606 testów
  (599 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, SDK 27 sygnatur, `check_layers`/`check_targets build-054`/
  `check_distribution: OK`.
- **Niepotwierdzone:** wizualny wygląd celownika (pozycja/grubość) w grze 0.54.0 — NEEDS HUMAN TEST przez
  `KcdMp_launcher.exe` (procedura w `MP_REAL_TEST_REPORT.md`, sekcja 7). Celownik jest `ClientLocal` (rysowany lokalnie),
  więc nie wymaga serwera ani companiona. Codex niedostępny (limit) — przegląd tylko własny.

## 2026-12-28 — SP-4b: `player.unlock_all_perks` zaimplementowane natywnie (gałąź `ralph/kcd2trainer-v2-054`, zadanie 102)

Implementacja + testy (nie analiza). HEAD przed: `708b0c5`. Budowa i pełna regresja do `build-054/`;
`KcdMp_launcher.exe` działał, więc smoke DLL pominięty (`--no-smoke`), nic nie wstrzyknięto ani nie zamknięto.

- **Co było:** jedyna nierozwiązana funkcja gracza, `player.unlock_all_perks`, stała jako NotImplemented z notatką,
  że V2 musiałby sam sparsować `perk.xml` i zbudować katalog GUID-ów perków (`KT2PERKS` jak `KT2AMMO`). Audyt kodu
  V1 (`../KCD2Trainer-SP/lua/runtime/10_player.lua` + `01_core.lua`) pokazał, że to założenie było błędne: V1 **nie
  parsuje** `perk.xml` w trenerze — `KT.db_rows('perk')` czyta tabelę perków z samej gry przez globala `Database`
  (`LoadTable`/`GetTableInfo`/`GetTableLine`, wołane bez `self`), a potem `soul:AddPerk(perk_id)`. Trener nie dostarcza
  żadnych GUID-ów perków.
- **Zmiana (wierny port przez kanał skryptowy, bez nowej infrastruktury):** nowe `ActionKind::UnlockAllPerks`
  (`contracts/game_actions.{hpp,cpp}`), body w `engine/sp_game_actions.cpp` robi dokładnie to, co V1: sprawdza globala
  `Database` i jego trzy metody, `LoadTable('perk')`, iteruje `0..LineCount-1` przez `GetTableLine('perk', i)`, bierze
  `row.perk_id`, i dla każdego, którego postać nie ma (`HasPerk`), woła `AddPerk`. Klasyfikacja STATE-1: perk liczony
  jako odblokowany tylko po potwierdzającym ponownym odczycie `HasPerk` → `done` („odblokowano atutów: N (już miało: M)”
  / „wszystkie atuty już odblokowane”); `AddPerk` bez potwierdzenia → `sent`; brak `Database`/pusta tabela → `fail`.
- **Reszta wiązania:** funkcja przeniesiona z gałęzi NotImplemented do listy `kDone` w `registry.cpp` (status
  `Tested`, prowider `GameRuntime`); usunięty martwy, specjalny powód NotImplemented dla tego id; dodana do
  `find_action` (`render/hotkeys.cpp`, klawisze/szybki pasek) i do karty „Umiejętności” na stronie Postęp przez
  `action_row(ActionKind::UnlockAllPerks, …, "Odblokuj")` (`render/player_features_panel.cpp`). Rejestr: Tested 71→72.
- **Testy:** native `test_feature_registry` (licznik 71→72 + nowy test, że funkcja jest `Tested`/`GameRuntime`),
  `test_player_features` (nowy test treści chunku: woła `Database.*`/`HasPerk`/`AddPerk`, nie wkleja żadnego literału
  GUID perka); Lua `test_sp_features.lua` (dwa bloki: odblokowanie z atrapą `Database` + `HasPerk`/`AddPerk` — 2 dodane,
  1 już miał, drugie uruchomienie „wszystkie już odblokowane”; brak `Database` → `fail`); macierz `FEATURE_MATRIX.md`
  zaktualizowana (wiersz Tested + „Zliczenie”: wymaga testu 68→69, nie realizowana 6→5). 603 testy (596 PASS, 0 FAIL,
  7 SKIP live), Lua 0 błędów, SDK 27, `check_layers`/`check_targets build-054`/`check_distribution: OK`.
- **Niepotwierdzone:** w grze 0.54.0 (NEEDS HUMAN TEST). `Database.LoadTable('perk')`, `soul:HasPerk`/`AddPerk`
  pochodzą z runtime V1 (w V1 też niepotwierdzone w grze); jeśli KCD2 0.54.0 ich nie udostępnia, akcja zwróci uczciwy
  `fail`, nie atrapę. Codex niedostępny (limit do 2027-01-14) — przegląd tylko własny.
- **Build:** czysty Release do `build-054/`; DLL/EXE/ItemGiver przelinkowane (11:27). SHA256: EXE
  `41870b35fe30047708bbafdaf964abf9a2bcb0786a885020466d6ecde7718e0f`, DLL
  `c3d6f368d53e5b472713f9f5e9d6a1de1b8d264f47ac5a47716c7915c6f3ef5f`, ItemGiver
  `daff3f9a7d5418f21c29a86051ff65843f5c7979c7d1f63909ac80a959e6dbfe`.

## 2026-12-28 — FIX-INPUT-FOCUS: stabilizacja przełączania menu INSERT (gałąź `ralph/kcd2trainer-v2-054`, zadanie 101)

Implementacja + testy (nie analiza). HEAD przed: `c6e7b46`. Budowa i regresja do `build-054/`;
`KcdMp_launcher.exe` i proces loadera trenera (PID 38296) użytkownika działały, więc smoke pominięty
(`--no-smoke`), nic nie wstrzyknięto ani nie zamknięto.

- **Problem (udokumentowana, otwarta luka w `KNOWN_ISSUES.md`):** mechanizm kradzieży aktywacji okna
  (potwierdzony w grze w Stage 2A) ustala niezmiennik „menu otwarte ⇒ fokus trzyma okno-pułapka"
  tylko **raz**, przy otwarciu. Gdy okno gry odzyskuje aktywację **z zewnątrz trenera** przy wciąż
  otwartym menu (Alt+Tab z powrotem do gry, kliknięcie ikony na pasku zadań), niezmiennik cicho się
  łamał — kamera znów zaczynała się obracać mimo widocznego menu. Te zdarzenia przychodzą jako
  `WM_ACTIVATE`/`WM_ACTIVATEAPP`, więc istniejące tłumienie `WM_MOUSEACTIVATE` (D5) ich nie obejmuje.
- **Zmiana (reużycie sprawdzonego mechanizmu, bez nowego):** `subclass_wndproc` (`src/render/win32_input.cpp`)
  obsługuje teraz `WM_ACTIVATE`/`WM_ACTIVATEAPP` — przekazuje komunikat grze, a potem, jeśli menu jest
  wciąż otwarte i komunikat oznacza **zyskanie** aktywacji, **ponawia tę samą kradzież** co przejście
  otwarcia. Ponowienie oddaje fokus oknu-pułapce, przez co okno gry dostaje `WA_INACTIVE` (nie zyskanie
  aktywacji) — brak pętli. Ta sama bramka bezpieczeństwa exclusive-fullscreen co przy otwarciu.
- **Nowe funkcje czyste (nagłówek + .cpp), host-testowalne:** `foreground_action_on_game_reactivated(menu_open,
  is_exclusive_fullscreen)` → `kSteal`/`kSkipExclusiveFullscreen`/`kNone` (ta sama bramka co otwarcie;
  `menu_open=false` → `kNone`, bez pytania o fullscreen) oraz `activation_message_is_activating(msg,wparam,lparam)`
  (klasyfikacja `WM_ACTIVATE` po `LOWORD(wparam)` z ignorowanym `HIWORD`, `WM_ACTIVATEAPP` po `wparam==TRUE`).
  `execute_foreground_action` dostało opcjonalny `reasserting` zmieniający **tylko** treść logu `kSteal` (żeby w
  `trainer.log` ponowienie dało się odróżnić od uczciwego „menu opened"). Prawdziwy `SetForegroundWindow` dalej
  poza zasięgiem testów hosta (ta sama granica co przy otwarciu/zamknięciu).
- **Zmienione pliki:** `src/render/win32_input.hpp`, `src/render/win32_input.cpp`, `tests/native/test_win32_input.cpp`,
  `docs/KNOWN_ISSUES.md`, `docs/PROJECT_STATE.md`, `docs/MP_REAL_TEST_REPORT.md`, `docs/WORKLOG.md`.
- **Testy:** 5 nowych w `test_win32_input.cpp` (ponowienie kradzieży przy reaktywacji gdy nie-fullscreen /
  pominięcie przy fullscreen / nic przy zamkniętym menu bez pytania o fullscreen / brak callbacku = zachowawczo
  pominięcie / klasyfikacja `WM_ACTIVATE`+`WM_ACTIVATEAPP`). Regresja: **601 testów, 594 PASS, 0 FAIL, 7 SKIP**
  (testy live), Lua 0 błędów, SDK 27, `check_layers: OK`, `check_targets build-054: OK`, `check_distribution: OK`.
  Czysty build `build-054`. Smoke DLL pominięty (`--no-smoke`). Codex niedostępny (limit do 2027-01-14) — przegląd
  tylko własny. **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST — Alt+Tab i pasek zadań przy otwartym
  menu, `MP_REAL_TEST_REPORT.md`, sekcja FIX-INPUT-FOCUS).** Mechanizmu focus-trap potwierdzonego w Stage 2A nie
  zmieniono — ponowienie reużywa ścieżkę `kSteal`, nie wprowadza nowej.

## 2026-12-28 — ITEM-NET-1: diagnostyka sieci i rozszerzenie Item Grant dla 0.54.0 (gałąź `ralph/kcd2trainer-v2-054`, zadanie 100)

Implementacja + testy (nie analiza). HEAD przed: `a274e9c`. Budowa i regresja do `build-054/`, gra
(`KcdMp_launcher.exe`) działała, więc smoke pominięty (`--no-smoke`).

- **Network Diagnostics (warstwa E, `src/net/net_diagnostics.{hpp,cpp}`):** obserwator ruchu HTTP trenera do
  udokumentowanego `http_status` serwera KCD:MP i companiona (`kt_vitals`/`kt_grant`). `NetDiagnostics` — wątkowo
  bezpieczny bufor pierścieniowy ostatnich 64 wymian (`NetExchange`: metoda, host, port, ścieżka, status HTTP,
  numer błędu WinHTTP, `not_sent`, czas obiegu w ms, rozmiar odpowiedzi) + liczniki (łącznie / 2xx / błąd HTTP /
  brak odpowiedzi) i `snapshot()`/`clear()`/`format_line()`. **Nie dodaje żadnego żądania i nic nie zależy od
  jego odczytu** — czysta obserwacja istniejącego ruchu, pod kątem odtwarzalnego testu 0.54.0 („co sprawdzić w logu”).
- **Dekorator `DiagnosticsHttpClient : net::IHttpClient`:** opakowuje dowolnego `IHttpClient`, mierzy czas i zapisuje
  każde `get()`/`post()`, przekazując te same bajty do prawdziwego klienta (zachowanie bez zmian). Podłączony w
  `src/dll/trainer_entry.cpp`: poller i usługa nadawania przedmiotów mają teraz wspólny rejestrator
  (`g_net_diag`), oba przez swój WinHttpClient owinięty dekoratorem. Wątek `mp_worker` wypisuje zwięzłą linię
  podsumowania do `trainer.log` najwyżej raz na 60 s i tylko po nowych wywołaniach (`net: diagnostics - N calls,
  … ok, … http-error, … no-answer, last … ms`).
- **Rozszerzenie Item Grant:** `GrantResult.transport_error_code` (kontrakt `contracts/item_grant.hpp`) — numer błędu
  WinHTTP przy braku odpowiedzi (Unknown/NotDelivered), 0 przy kompletnej odpowiedzi HTTP. Ustawiany w
  `interpret_grant_reply` (`data/mp_item_grant.cpp`), dopisywany do linii logu nadania (`… (err <kod>)`), by awarię
  połączenia pod 0.54.0 dało się jednoznacznie rozpoznać w logu.
- **Testy:** nowy `tests/native/test_net_diagnostics.cpp` (8: zapis sukcesu, klasyfikacja błędu HTTP i braku
  odpowiedzi, bufor pierścieniowy nowsze-pierwsze i limit rozmiaru, `clear`, przekazanie bajtów GET/POST, pomiar
  czasu zegarem, zapis nieudanego POST z numerem błędu, `format_line`); nowy test w `test_mp_item_grant.cpp`
  (`grant_reply_carries_the_transport_error_code`). Regresja: **596 testów, 589 PASS, 0 FAIL, 7 SKIP** (testy live),
  `check_layers: OK`, `check_targets build-054: OK`, `check_distribution: OK`.

## 2026-12-28 — UI-3: usunięcie diagnostyki, listy funkcji i companiona z menu (gałąź `ralph/kcd2trainer-v2-054`, zadanie 96)

Decyzja właściciela po obejrzeniu menu w grze: „To miało być skasowane. Nie życzę sobie takich funkcji.” Implementacja +
testy (TDD, RED→GREEN), nie analiza. HEAD przed: `a8ac235`. Szczegóły decyzji: `DECISIONS.md` D27 (zastępuje część D20).

- **Strona Status → dokładnie trzy linie** (wersja, stan trainera, sesja). Nowy pełny model treści strony
  `src/render/status_page_model.{hpp,cpp}` (`status_page_lines()`, bez ImGui, warstwa B); `MainWindow::draw_status` tylko
  wypisuje te linie. Przykładowy narysowany tekst strony:
  - poza KCD:MP: `Wersja: 0.1.0` / `Stan trainera: działa` / `Sesja: gra podstawowa`
  - w sesji KCD:MP 0.54.0: `Wersja: 0.1.0` / `Stan trainera: działa` / `Sesja: KCD:MP 0.54.0`
- **Usunięte ze strony Status (realnie):** sekcja „Diagnostyka: dlaczego coś jest niedostępne” (tabela Gdzie/Powód), tabela
  „Funkcje”, karta „Companion serwera (kt_vitals)” (Adres, Port TCP, Zapisz i połącz), panel „Sesja” z danymi serwera/postaci,
  odczyt postaci, licznik klatek, stan renderera. Podpis strony „Stan trainera i lista funkcji” → „Stan trainera”.
- **Usunięty martwy kod po tych sekcjach:** `render/diagnostics_model.{hpp,cpp}`, `render/mp_panel.{hpp,cpp}`,
  `render/proof_of_life.{hpp,cpp}`, `render/player_state_panel.{hpp,cpp}`, `build_mp_panel`/`PanelLine`, `status_label`, pola
  `companion_*` w `MainWindow`. Testy usuniętego kodu zniknęły razem z nim: `test_diagnostics_model.cpp`,
  `test_mp_panel_model.cpp`, dwa testy z `test_ui_no_mode_wording.cpp`.
- **Nowe testy:** `test_status_page.cpp` (4: dokładnie 3 linie poza i w sesji KCD:MP, linia sesji z wersją klienta, stan
  trainera przy błędzie — i brak każdego usuniętego napisu: „Diagnostyka”, „Companion”, „companion”, „Port TCP”, „przewagi”,
  „blokuje skrypty”, „niezaimplementowana”, „Renderer D3D12”, „Klatki”, „Funkcje”). `test_main_window_status.cpp` (2: headless
  `MainWindow::frame()` rysuje z sesją KCD:MP i bez). Powód w logu raz na zmianę stanu: `test_mp_poller_logs_only_state_changes`
  (bez zmian). `companion_host` przez `settings.json` round-trip: `test_settings` (bez zmian).
- **Bez zmian:** logika dostępności (`contracts/availability`, `page_availability`, `build_mp_functions`), dane rejestru,
  protokół, nadawanie przedmiotów, `settings.cpp` (companion_host dalej wczytywany/zapisywany). Companion dalej konfigurowalny
  przez `mp.ini`/`settings.json`, tylko bez pola w menu.
- **Wynik:** czysty build Release `build-054`; **587 testów (580 PASS, 0 FAIL, 7 SKIP live)**, Lua 0 błędów (`sp_features`
  211, kontrakt SDK 27), `check_layers`/`check_targets`/`check_distribution: OK`. Smoke DLL pominięty (`--no-smoke`: działał
  `KcdMp_launcher.exe` PID 30816 — nic nie wstrzyknięto, nic nie zamknięto). Codex niedostępny (limit do 2027-01-14) — tylko
  własny przegląd diffu. SHA256: DLL `49ce7c7b…4566`, EXE `72fac7ec…1edb`, ItemGiver `16f5f6fe…7d3e`. **Wygląd w grze 0.54.0:
  nie sprawdzony (NEEDS HUMAN TEST, `MP_REAL_TEST_REPORT.md`).**

Domknięcie dwóch braków po INDEP-2 (zadanie 63, `bdff72c`). Implementacja + testy, nie sama analiza. HEAD przed: `3afe3df`.

- **PROBLEM 1 — prawdziwy test zapisu ustawień, skrótów i historii.** `test_flush_loop.cpp` sprawdzał tylko pętlę
  `run_until_stopped()` licznikiem, nie zapis. Wydzielony minimalny wspólny element ścieżki zapisu: nowe
  `kt::flush_both_stores(SettingsStore&, OperationHistory&)` (`src/config/store_flush.{hpp,cpp}`) — ten sam kod woła teraz
  `stores_worker`/`flush_stores` (`src/dll/trainer_entry.cpp`) i test. Flushuje każdy magazyn w osobnym `run_guarded_counted`,
  więc wyjątek jednego nie blokuje drugiego (był blok: sekwencyjne `g_settings->flush(); g_history->flush();` — wyjątek
  pierwszego pomijał drugi).
- **Naprawiony błąd ponawiania zapisu** (`src/config/settings.cpp`, `SettingsStore::flush` i `OperationHistory::flush`): po
  nieudanym `write` `dirty_` było już wyzerowane, więc zmiana była tracona i nigdy nie ponawiana (komunikat mówił nawet
  „changes are kept", co było nieprawdą). Teraz nieudany zapis przywraca `dirty_ = true` pod mutexem → następny udany flush
  zapisuje dane.
- **Nowy `tests/native/test_store_flush.cpp`** (3 testy, prawdziwe klasy, zapis do własnego katalogu tymczasowego, nigdy
  `%LOCALAPPDATA%`, zdarzenia z limitem czasu, sprzątanie): (1) osobny wątek-atrapa ładowania katalogu zablokowany na
  `WaitForSingleObject`; zmiana ustawienia + skrótu (`profiles[0].keys`) + wpisu historii; `flush_both_stores`; odczyt
  nowymi obiektami i potwierdzenie wszystkich trzech ZANIM wątek odblokowany. (2) to samo, gdy ładowanie katalogu kończy się
  wyjątkiem (`run_guarded`). (3) zapis ustawień do nieistniejącego katalogu zawodzi, ale historia obok zapisuje się; po
  utworzeniu katalogu następny flush ponawia i zapisuje te same ustawienia. `test_flush_loop.cpp` zostaje (regresja pętli).
- **PROBLEM 2 — izolacja błędów ESP** (`src/render/main_window.cpp`). `esp_request()`/`set_request()`/`frame()` oraz
  `unavailable_reason()` w `menu_inputs`/`draw_esp_page` były wołane poza `draw_in_boundary`, więc ich wyjątek trafiał do
  `DrawLatch` i wyłączał całe rysowanie do restartu gry; wynik `draw_in_boundary` był wyrzucany (brak śladu w logu, `esp_status_`
  pokazywał stary tekst). Teraz: nowy `MainWindow::guard_overlay(name, body)` obejmuje każdą sekcję nakładki (ESP, celownik,
  szybki pasek, toast) — wszystkie wywołania dostawcy ESP i rysowanie w jednej granicy; wyjątek ustawia `esp_status_` z
  konkretnym powodem, jest logowany raz (dedup po treści; nowy wpis dopiero przy innej treści albo po powrocie do działania),
  i ponawiany co klatkę — ESP wraca sam, nigdy nie jest wyłączany na stałe. `unavailable_reason()` poza blokiem ESP przechodzi
  przez `esp_reason_safe` (cichy `try/catch`, bo błąd raportuje już blok ESP). Wywołanie `set_request({})` w panice też objęte
  `run_guarded`. Dodany `MainWindow::esp_status()` (read-only) do obserwacji w teście.
- **Testy ESP** (dopisane do `test_main_window_esp.cpp`, na prawdziwym `MainWindow::frame` z `ThrowingEsp`): wyjątek w `frame()`
  nie wychodzi z `frame()`, menu (`FindWindowByName`+`DrawList`) i celownik (różnica wierzchołków tła przy włączonym/wyłączonym)
  naprawdę rysowane w tej samej klatce, status zawiera powód; wyjątek w `set_request()` i w `unavailable_reason()` też
  zawarte; 100 klatek rzucającego ESP → dokładnie 1 wpis „overlay: esp threw" w logu; po ustaniu błędu ESP rysuje znowu i
  status jest zwykły.
- **Wyniki:** czysty build `build-054` (Release, `rm -rf` + pełna regresja), **611 testów natywnych: 604 PASS, 0 FAIL, 7 SKIP**
  (tylko live z prawdziwym serwerem/klientem), Lua 0 błędów (124+123+22+186+211+14+9+160+57 checks), kontrakt SDK 27 sygnatur,
  `check_layers: OK` (0 wyjątków), `check_targets: OK`, `check_distribution: OK`. **DLL smoke POMINIĘTY** (`--no-smoke`): działał
  `KcdMp_launcher.exe` i proces `KCD2Trainer-V2` użytkownika — nic do nich nie wstrzykiwano ani nie zabijano (CLAUDE.md §3,
  spec). `KingdomCome.exe` nie działał, więc DLL `build-054` nie był wstrzyknięty.
- **Przegląd Codex niedostępny** (limit do 2027-01-14 02:33) — tylko własny przegląd diffu; zmiana oznaczona jako
  nieprzejrzana przez Codex. **Zachowanie ESP w prawdziwej grze z klientem 0.54.0: wymaga testu użytkownika** (`esp_status_`,
  izolacja przy realnym wyjątku skanera) — nie potwierdzone w grze, tylko testami headless ImGui.

## 2026-12-27 — UI-2: pusty przycisk na stronie Walka mieczem, resztki nazw trybu, kolor szybkiego paska, B/C stanu funkcji (gałąź `ralph/kcd2trainer-v2-054`, zadanie 87)

Cel: dwa błędy widoczne dla użytkownika z audytu commita `e8efecd`, plus poprawki po audycie STATE-1 (`6aae816`).

- **Problem 1 — pusta karta „Umiejętności” na stronie Walka mieczem.** `draw_page` rysowała kartę z id
  `sword.max_weapon_skills`, a `action_id(MaxWeaponSkills)` to `max_weapon_skills` (`contracts/game_actions.cpp`) — `any_row`
  nie trafiał w `find_action`, spadał do `option_row`, który przy nieznanym id cicho wychodził. Teraz wszystkie id kart żyją w
  jednym miejscu: nowe `menu_cards()`/`card_ids()` (`render/menu_model`), z których czyta `draw_page`/`draw_esp_page`
  (`render/main_window.cpp`, nowy helper `page_card`). Id karty „Umiejętności" poprawione na `max_weapon_skills` (id rejestru
  `sword.max_weapon_skills` zostaje — to osobna przestrzeń, ID-1). Pozostałe id kart (`ranged`/`damage`/`visuals`/`crafting`/
  `progress`/`esp`) przeniesione bez zmian.
- **Problem 2 — tekst o trybie Single Player na stronie Status.** `build_mp_panel` (`render/mp_panel_model.cpp`) zwracało „To
  nie jest sesja KCD:MP – trainer działa w trybie Single Player"; `draw_server_section` woła je bezwarunkowo (UNIFY-1), więc w
  zwykłej grze strona Status mówiła o trybie wbrew D21. Zastąpione: „Nie wykryto serwera KCD:MP – status serwera niedostępny".
  Poprawiony też komentarz w tym pliku i w `companion_diagnosis` reason `BadHost` kierujący do nieistniejącej „zakładki
  Multiplayer" → „popraw adres companiona w ustawieniach". Mode-neutralne też `player_state_panel` („Odczyt postaci") i dwa
  teksty `sp_game_actions` („ta funkcja jest niedostępna" zamiast „niedostępne w Single Player").
- **A — kolor szybkiego paska (`render/overlay.cpp` `draw_quick_bar`).** Koloro­wał funkcje gry na zielono według `on`, nie
  zmierzonego stanu. Nowe `quick_bar_state` (`render/hotkeys`) zwraca `FeatureState` (toggle gry → `toggle_state`; lokalny
  przełącznik → Active/Inactive), pasek rysuje `feature_state_colour(...)` jak menu — zielony tylko `Active`. (`is_on` usunięte.)
- **B — `player.god_mode`/`player.inf_stamina` a ograniczony maksymalny stan** (`engine/player_features.cpp`). Dotąd Error, gdy
  odczyt < pełnego maksimum, i auto-off po 20 przebiegach. Teraz: odczyt ≥ mh/ms → `Active`; zapis utrzymał/podniósł wartość,
  ale gra ogranicza maksimum (rany, przeciążenie) → miękka notatka `|name:reason|` niesiona przez `try` → `Sent` z uwagą, bez
  auto-off; Error (i auto-off) tylko gdy zapis nic nie daje, a wartość dalej spada, albo wywołanie rzuca błąd. Gałąź god-buffa
  nie kasuje już miękkiej notatki Sent.
- **C — `ranged.infinite_ammo` bez katalogu amunicji** (`engine/player_features.cpp`, `dll/trainer_entry.cpp`). Dotąd cichy
  `Sent`. Teraz `Pending` („czekam na katalog przedmiotów") póki katalog się ładuje, `Error` po jego awarii (nowy opcjonalny
  `set_ammo_failed`, podpięty do `g_items->status().state == Failed`).
- **Testy (RED→GREEN):** `test_menu_model` — każde id w `menu_cards()` i `pages().ids` rozwiązuje się do przełącznika/akcji/
  opcji (nieznane = FAIL z nazwą), karta „Umiejętności" sword trzyma akcję MaxWeaponSkills; `test_ui_no_mode_wording` (nowy) —
  żaden tekst `build_mp_panel`/`build_mp_functions`/`build_diagnostics`/`esp_status_text`/`availability_label`/
  `companion_cause_text` nie zawiera „Single Player"/„Multiplayer"/„w trybie" w obu stanach (z serwerem i bez); `test_hotkeys`
  — kolor paska idzie za zmierzonym stanem; `test_player_features` — god/stamina z ograniczonym maksimum → Sent i zostaje
  włączony po 100 przebiegach, spadająca wartość → Error, ammo bez katalogu → Pending, po awarii Error; `test_sp_features.lua`
  — god/stamina capped → miękka notatka, spadek → błąd.
- **Wyniki:** 597 testów (590 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów (`sp_features` 186 checks), kontrakt SDK 27 sygnatur,
  `check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE PASSED** (gra i launcher nie działały). Build
  `build-054` (inkrementalny; DLL/EXE/ItemGiver/testy przelinkowane). Pliki: patrz `git diff --stat` commita UI-2.
- **Przegląd Codex niedostępny** (limit do 2027-01-14) — tylko własny przegląd diffu. **Wygląd w grze z klientem 0.54.0: nie
  sprawdzony (NEEDS HUMAN TEST — `MP_REAL_TEST_REPORT.md`, kroki 7a/7b).**

## 2026-12-27 — SPFIX-2: poprawki audytu SPFIX-1 — poziomy i odblokowanie zdolności (gałąź `ralph/kcd2trainer-v2-054`, zadanie 76)

Cel: usunąć z SPFIX-1 (commit `afb55f5`) dwa założenia bez dowodu i jeden fałszywy sukces. Część o przedmiotach z modów
serwera (punkt 1 SPFIX-1) jest dobra i bez zmian.

- **Poziomy bez `GetStatLevelRelative`/`GetSkillLevelRelative`** (`src/engine/sp_game_actions.cpp`: `set_level`, `RaiseAll`,
  `MaxWeaponSkills`, `MaxMarksmanship`). Te nazwy to metody refleksji `wh::rpgmodule::I_Soul` (grafy zadań, np.
  `Quests/Final/Barbora/utils/rpg/getrelativeagilityininterval.xml`), nie potwierdzone funkcje Lua obok `GetStatLevel(stat)`;
  „relative” może mieć inną skalę. Trener ich już nie wywołuje i klasyfikuje wynik **wyłącznie** po zwykłym
  `GetStatLevel`/`GetSkillLevel` (efektywnym): odczyt ≥ cel → `done`; urósł, ale nie osiągnął celu, albo < cel bez wzrostu →
  `sent` (z nazwą i przed→po oraz uwagą „poziom efektywny bywa obniżony stanem postaci”); błąd/nieznana nazwa → `fail`.
  Usunięte twierdzenie „to poziom bazowy” z komentarzy kodu i dokumentów.
- **Koniec fałszywego sukcesu** w `raise_all`/`max_weapon_skills`: atrybut, którego odczyt nie osiągnął celu, był liczony jako
  podniesiony (`else raised = raised + 1`) → całość wychodziła `done`. Teraz liczony osobno jako niepotwierdzony; `done` tylko,
  gdy **wszystkie** odczyty osiągnęły cel, inaczej `sent` („podniesiono: N, bez potwierdzenia: M”). Osiągalne atrybuty i tak
  podnoszone.
- **`unlock_abilities`** (`src/engine/player_features.cpp`, `AbilitiesUnlocked` w `on_body`/`restore_body`): komenda
  `wh_rpg_unlockAll 1` idzie raz na włączenie i ponownie po wczytaniu zapisu (długa przerwa w `now`, helper `fresh('abilities', 5)`),
  nie co ~2 s każdy przebieg. Chroniona zmienna (odczyt jest, `SetCVar` nie zmienia) → fallback na komendę bez błędu. Gdy
  zmienna odczytywalna, wyłączenie przywraca jej pierwotną wartość (`cvar_back`, `F.cv`; `F.abilities_t` reset przy wyłączeniu).
  Brak konsoli = uczciwy zgłoszony błąd. Twierdzenie „to komenda, nie zmienna” oznaczone w kodzie i `KNOWN_ISSUES.md` jako
  hipoteza do testu w grze (`System.ExecuteCommand` bez odczytu zwrotnego).
- **Testy (RED→GREEN):** `tests/lua/test_sp_features.lua` — atrapa z obniżonym odczytem i **bez** funkcji `Relative` dla
  pięciu akcji (`set_stat`/`set_skill`/`raise_all`/`max_weapon_skills`/`max_marksmanship`): osiągnięty cel → `done`, obniżony →
  `sent`, nieznana nazwa → `fail`; `raise_all` z jednym nieosiągniętym celem → `sent` (nie fałszywe `done`), osiągalne wciąż
  podniesione; `max_weapon_skills` z jedną zablokowaną umiejętnością → `sent`; `unlock_abilities` — komenda raz przy wielu
  przebiegach, ponownie po długiej przerwie i po ponownym włączeniu, chroniona zmienna → komenda, czytelna zmienna przywracana
  przy wyłączeniu, brak konsoli → błąd. `tests/native/test_player_features.cpp` — dodany zrzut akcji `set_skill`.
- **Wyniki:** 584 testy (577 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów (`sp_features` 125 checks), kontrakt SDK 27 sygnatur,
  `check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE PASSED** (gra i launcher nie działały, smoke uruchomiony),
  czysty build Release `build-054` (`rm -rf build-054`). Pliki: `src/engine/sp_game_actions.cpp`,
  `src/engine/player_features.cpp`, `tests/lua/test_sp_features.lua`, `tests/native/test_player_features.cpp`,
  `docs/KNOWN_ISSUES.md`, `docs/PROJECT_STATE.md`, `docs/DECISIONS.md` (D25), `docs/WORKLOG.md`.
- **Przegląd Codex niedostępny** (limit do 2027-01-14, potwierdzony ponownie 2026-12-27) — tylko własny przegląd diffu.
  **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST — procedura w `MP_REAL_TEST_REPORT.md`, sekcja SPFIX-1).**

## 2026-12-27 — STATE-1: stan funkcji z pomiaru, nie z kliknięcia (gałąź `ralph/kcd2trainer-v2-054`, zadanie 75)

Cel: jeden model stanu `FeatureState { Inactive, Pending, Active, Sent, Unavailable, Error }` dla przełączników, akcji i nadań;
`Active` tylko po odczycie potwierdzającym rzeczywisty skutek w grze, nigdy z samego kliknięcia (audyt: przełącznik „świecił ON”
do 20 kolejnych odmów; `unlock_abilities` ON ~38 s mimo samych odmów).

- **Model stanu** (`src/contracts/game_actions.*`): nowy `FeatureState`, `feature_state_label`, `state_of(ActionOutcome)`
  (Done→Active, Sent→Sent, Failed→Error, Queued→Pending, None→Inactive). `GameActionsView.toggle_state[]`.
- **Przełączniki** (`src/engine/player_features.*`): `PlayerFeaturesView.state[]`. `set_toggle(on)` → `Pending`, nigdy `Active`;
  `set_toggle(off)`/`all_off` → `Inactive`; `set_value` zbija `Active`→`Pending`; gałąź KCD:MP → `Unavailable`; brak postaci →
  `Pending`. W `on_main_tick`: czysty przebieg → `Active` tylko gdy `toggle_has_probe(t)` (12 z 28: god_mode, inf_stamina,
  najedzenie/energia/alkoholizm, kucie/ostrzenie, cztery cvary HUD), inaczej `Sent`; błąd piece → `Error` **od razu** (nie po 20),
  z powodem gry. `try` w Lua niesie powód jako `|name=reason|` (strip `|`/`=` i podwójnego prefiksu `chunk:line:`).
- **Sondy**: god_mode i inf_stamina czytają wartość z powrotem (`assert`), visuals.fov zgłasza błąd, gdy gra nie podaje
  `GetViewCameraFov` (było: cichy no-op). Komunikaty do asercji bez wiadomości (najedzenie/energia/alkoholizm, `cvar`).
- **heal_target** (`src/engine/sp_game_actions.cpp`): `done` tylko gdy zdrowie celu wzrosło; bez zmiany → `sent`, nigdy fałszywe
  „wyleczono”.
- **UI**: `ui_widgets.cpp` rysuje zmierzony stan obok przełącznika (zielone „działa” tylko dla `Active`, niebieskie Pending/Sent,
  pomarańczowy powód przy `Error`); `feature_state_colour` w `ui_common.hpp`. `hotkeys.cpp` `flip()` zwraca `HotkeyNotice`
  z `HistoryResult` — toggle ON → `Unsure` „włączam…” (nie „włączone”), „niedostępne” → `Failed`; `main_window.cpp` nie pokazuje
  już każdego komunikatu na zielono.
- **Warstwa danych** (`sp_data_source.hpp`, `mp_data_source.hpp`, `data_source.hpp`): `status()` z rzeczywistego stanu — brak
  pollera `NotImplemented`, serwuje `Available`, inaczej `Unavailable` z powodem (było: stała `NotImplemented`).
- **Testy**: +9 natywnych (STATE-1 w `test_player_features.cpp`, data source w `test_data_source.cpp`/`test_mp_poller.cpp`,
  hotkeys w `test_hotkeys.cpp`), nowe asercje Lua (fov bez kamery, leczenie bez zmiany), format `|name=reason|` w
  `test_player_features.lua`/`test_sp_features.lua`. 584 testy (577 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, SDK 27,
  `check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE PASSED**, build `build-054`. Codex niedostępny
  (limit do 2027-01-14) — nieprzejrzane przez Codex. **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST).**

## 2026-12-27 — SPFIX-1: trzy usterki potwierdzone w prawdziwej grze (gałąź `ralph/kcd2trainer-v2-054`, zadanie 74)

Cel: naprawa trzech funkcji, które w sesji gry podstawowej 2026-12-27 04:00–04:49 (build f88f1b5, `trainer.log`, `history.json`)
nie dały oczekiwanego wyniku. Dowody w logu: `grant(sp): granted (unconfirmed) … before=0 after=0` seriami co ~3 s (przedmioty
z modów serwera), `action(sp): set_stat - failed: poziom się nie zmienił (29.8421)` i `raise_all - failed: podniesiono: 6, bez
zmiany: 1`, oraz `player: progress.unlock_abilities wyłączono: gra nie przyjęła zmiany` (4×).

- **Problem 1 — przedmioty z modów serwera (SP).** `ItemGrantRequest` dostał `base_game_known` i `origin`
  (`src/contracts/item_grant.hpp`); `make_grant_request` wylicza je z rekordu (`src/render/item_grant_form.cpp`,
  nowy helper `item_known_to_base_game` w `src/catalog/item_model.*` = `!from_mod` albo `"Tables.pak"` w `overrides`).
  `src/engine/sp_item_grant.cpp`: gdy liczba sztuk się nie zmieniła, a klasa jest spoza Tables.pak — natychmiastowa
  odmowa `unknown_mod_item` z nazwą moda, bez czekania na okno potwierdzenia (było: 3 s i „NIE potwierdzono”). Klasa
  z Tables.pak i klasa moda faktycznie zainstalowanego w grze podstawowej działają jak dotąd; w sesji KCD:MP decyduje serwer.
  Katalog poza sesją KCD:MP domyślnie ukrywa klasy tylko-modowe (`ItemQuery::known_classes_only`,
  `src/catalog/item_search.cpp`, ustawiane z `view().local` w `src/render/item_browser_panel.cpp`); filtr „Źródło: mody” nadal je pokazuje.
- **Problem 2 — poziomy atrybutów (SP).** `src/engine/sp_game_actions.cpp`: `set_level`, `RaiseAll`, `MaxWeaponSkills`,
  `MaxMarksmanship` czytają poziom **bazowy** przez `GetStatLevelRelative`/`GetSkillLevelRelative` (pcall; brak funkcji = nil),
  bo `GetStatLevel` zwraca poziom **efektywny** obniżony stanem postaci (dwa atrybuty czytały 28.9963). Gdy baza osiąga cel →
  `done`; gdy baza czytelna i nadal poniżej → `fail` z wartością przed/po; gdy bazy nie da się odczytać → `sent` („gra przyjęła
  polecenie, poziom efektywny bywa obniżony”), nigdy fałszywe `fail`. Jeden atrybut bez zmiany nie robi porażki z całego
  `raise_all` (teraz `sent`). Wynik i log podają nazwę atrybutu i wartość przed→po (`finish()` loguje tekst także dla done/sent).
- **Problem 3 — unlock_abilities (SP).** `src/engine/player_features.cpp`: `wh_rpg_UnlockAll` to komenda konsoli, nie cvar
  (skrypt gry `Quests/Debug/Haste/rpg.xml` uruchamia `wh_rpg_unlockAll 1`). `System.GetCVar` zwraca dla niej nil, więc dawny
  `cvar()` asertował i wyłączał przełącznik co przebieg. Teraz: gdy to czytelny cvar — ustaw i zweryfikuj (odrzucenie zapisu /
  inny odczyt = błąd); inaczej wydaj komendę przez `System.ExecuteCommand('wh_rpg_unlockAll 1')` (bez odczytu zwrotnego, więc
  bez błędu). Przywracanie puste (odblokowania nie da się cofnąć). Opis w `src/contracts/game_actions.cpp` zaktualizowany.
- **Testy (TDD).** `tests/native/test_sp_item_grant.cpp`: natychmiastowa odmowa z nazwą moda, seria 100 pozycji-modów bez
  czekania 300 s, klasa moda obecna w grze mimo to potwierdzona; poprawiona asercja „Added”→„Dodano” (program pisze po polsku).
  `tests/native/test_item_grant_form.cpp`: `base_game_known`/`origin`. `tests/native/test_item_search.cpp`: `known_classes_only`
  ukrywa klasy tylko-modowe, filtr modów je pokazuje. `tests/native/test_player_features.cpp`: zrzut `set_stat`/`raise_all` z
  parametrami. `tests/lua/test_sp_features.lua`: set_stat z karą → done, baza bez zmian → fail, brak funkcji bazowej → sent;
  raise_all z jednym nieruchomym atrybutem → nie fail; unlock_abilities przez ExecuteCommand, brak konsoli = błąd, czytelny cvar = zapis.
- **Wynik.** `./scripts/test.sh --build-dir build-054`: 575 testów natywnych (568 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów,
  kontrakt SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE PASSED** (gra i launcher nie działały).
  Codex niedostępny (limit do 2027-01-14) — zmiana nieprzejrzana przez Codex, tylko własny przegląd diffu.
- **NEEDS HUMAN TEST (klient 0.54.0):** (1) seria „dodaj wszystkie” nie zawiesza się na przedmiotach z modów (odmowa od razu);
  (2) „Ustaw atrybut: Siła/Zwinność 30” nie kończy się „poziom się nie zmienił”, a `raise_all` nie failuje przez jeden atrybut;
  (3) „Odblokuj wszystkie zdolności” faktycznie odblokowuje (komenda konsoli). Procedura: `docs/MP_REAL_TEST_REPORT.md`.

## 2026-12-27 — INDEP-2: naprawa regresji SP→MP i izolacja modułów (gałąź `ralph/kcd2trainer-v2-054`, zadanie 63)

Cel: naprawa czterech problemów z audytu INDEP-1 (zadanie 62, werdykt FAIL). Decyzja i uzasadnienie: `docs/DECISIONS.md` D23.

- **Punkt 1 (krytyczny) — przejście SP→MP.** `src/engine/player_features.cpp`: `all_off()` przepisane — **zawsze** zeruje lokalny
  stan przełączników i interfejsu (nie przez odrzucany `set_toggle(false)`), a wartości w grze przywraca (`switch_off`) tylko gdy
  `usable()`. Przy zamkniętej bramce (KCD:MP) czyści też `restore_`/`buff_remove_` i nie wysyła żadnego skryptu klienta. Poprawiony
  fałszywy komentarz w `switch_to_multiplayer_if_detected` (`src/dll/trainer_entry.cpp`). Skutek: przełączniki i szybki pasek
  (`overlay.cpp` `is_on` → `view().on[]`) nie zostają na fałszywym ON po wykryciu KCD:MP.
- **Punkt 2 (krytyczny) — izolacja wyjątków.** Nowy `src/core/tick_sequence.hpp` (`TickSequence`): każdy moduł ticka ma własną
  granicę wyjątków z własnym licznikiem logów. `src/core/guard.hpp`: dodany `run_guarded_counted(what, counter, body)` i
  jednorazowa linia „further exceptions suppressed” po `kGuardLogLimit` (=5). `src/engine/tick_hook.cpp`: pusty `catch (...)`
  zastąpiony przez `run_guarded` (granica zostaje, ale loguje). `on_main_tick` buduje `TickSequence` raz i woła `run(now)`.
- **Punkt 3 (średni) — zapis ustawień.** Nowy `src/core/flush_loop.hpp` (`run_until_stopped`) i wątek `stores_worker` w
  `trainer_entry.cpp`; `flush_stores()` usunięte z `items_worker_body`. Zapis ustawień/klawiszy/historii niezależny od ładowania
  katalogu (awaria lub zawieszenie katalogu go nie blokuje); zapis końcowy przy wyładowaniu zachowany; oczekiwanie na wątek w
  `UnloadTrainerHooksOnly`.
- **Punkt 4 — komunikaty dostępności.** `src/contracts/availability.*`: trzeci, opcjonalny callback `script_channel_failed` i pole
  `RuntimeInputs::script_channel_failed` — trwała awaria silnika/haka ma własny komunikat, nie „nie jest jeszcze gotowy”. Cztery
  funkcje gry (`player_features`, `sp_game_actions`, `esp_scan`, `sp_item_grant`) dostały `set_runtime_failed`; `trainer_entry.cpp`
  ma `g_runtime_failed` ustawiany przy trwałej awarii w SP.
- **Testy:** nowe `test_tick_sequence.cpp` (3), `test_flush_loop.cpp` (3); rozszerzone `test_guard.cpp` (+2), `test_availability.cpp`
  (+2), `test_player_features.cpp` (+2). 570 testów (563 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, kontrakt SDK 27,
  `check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE PASSED**, build `build-054` (gra/launcher nie działały).
- **Codex:** niedostępny (limit do 2027-01-14) — tylko własny przegląd diffu. **W grze z klientem 0.54.0: nie sprawdzone.**

## 2026-12-27 — INDEP-1: koniec globalnych blokad, start niezależny od usług (gałąź `ralph/kcd2trainer-v2-054`, zadanie 62)

Cel: awaria jednej funkcji nie wyłącza innych; start programu nie zależy od portu, serwera, companiona ani API.
Decyzja i uzasadnienie: `docs/DECISIONS.md` D22.

- **`src/contracts/availability.hpp/.cpp`:** nowy pomocnik `game_runtime_availability(script_channel_ready, scripts_allowed)`
  — jedno miejsce liczące dostępność funkcji `GameRuntime` z dwóch callbacków (ponad `feature_availability`). Dodany `<functional>`.
- **`src/engine/player_features.*`, `sp_game_actions.*`, `esp_scan.*`, `sp_item_grant.*`:** każda funkcja dostała
  `set_runtime_ready(std::function<bool()>)` + pole `runtime_ready_` i sama liczy dostępność przy użyciu (bramka wspólna +
  własna awaria). Domyślny stan po konstrukcji: „bez własnej awarii” (zamiast „czekam na silnik gry"); niegotowość zgłasza teraz
  bramka. `view()`/`peek()`/`unavailable_reason()`/`GrantServiceView` łączą bramkę z własnym powodem (bramka wygrywa, gdy zamknięta).
  `PlayerFeatures`: `set_toggle`/`at_rest` używają `usable()`; `on_main_tick` wychodzi na własnej awarii lub niegotowym silniku, a
  ochronę KCD:MP nadal obsługuje blok `scripts_allowed_` niżej (żeby wyłączyć działające przełączniki).
- **`src/dll/trainer_entry.cpp`:** usunięta funkcja `set_game_features_unavailable` (jeden wyłącznik wszystkiego) i stała
  `kClientScriptsBlockedReason`. Nowy `std::atomic<bool> g_runtime_ready`, ustawiany raz na `tick_hook_installed && !switched`;
  każda funkcja czyta go przez `set_runtime_ready`. W MP i przy przełączeniu SP→MP nie wpychamy już powodu — funkcje same go
  zgłaszają (ochrona klienta); `all_off` przy przełączeniu zostaje. Renderer/menu/skróty bez zmian inicjalizują się przed
  `start_mp_services` i nie czekają na HTTP/companion. `mp_poller.cpp` bez zmian (opt-in z CLIENT-1 już spełnia wymóg).
- **Testy:** nowy `tests/native/test_feature_independence.cpp` (5 testów akceptacyjnych INDEP-1). `test_menu_model.cpp` i
  `test_player_features.cpp` wyrażają „silnik nie podłączony" przez `set_runtime_ready(false)`. Wynik: **558 testów (551 PASS,
  0 FAIL, 7 SKIP live)**, Lua 0 błędów, kontrakt SDK 27 sygnatur, `check_layers`/`check_targets`/`check_distribution: OK`,
  build `build-054` (DLL/EXE/ItemGiver/testy przelinkowane). Smoke DLL pominięty (`--no-smoke`: działały `KingdomCome.exe` i
  `KcdMp_launcher.exe`, nic nie wstrzykiwano). Codex niedostępny (limit do 2027-01-14) — tylko własny przegląd diffu.
  **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST).**

## 2026-12-27 — SP-3: Visuals — natywna implementacja funkcji wizualnych (gałąź `ralph/kcd2trainer-v2-054`)

Port z `../KCD2Trainer-SP/lua/runtime/15_visuals.lua` przez istniejący kanał skryptowy gry (wzorzec `PlayerToggle`/
`engine/player_features`), bez mostka Lua V1. Sześć funkcji → status `Tested` („wymaga testu w grze"). V1 tylko do odczytu.

- **`src/contracts/game_actions.hpp/.cpp`:** sześć nowych `PlayerToggle` (`HideHud`, `HideCompass`, `HideStats`,
  `HideCursorDot`, `AlwaysClean`, `Fov`) + wpisy w `kToggles` (etykiety PL, `Fov` jako przełącznik z wartością 0.4–2.0,
  domyślnie 1.25, format `%.2fx`).
- **`src/engine/player_features.cpp`:** `kPeriods` rozszerzone (22→28; cvary HUD i always-clean co 2 s, FOV 0.5 s);
  `on_body`: `hide_*` ustawiają cvary gry (`wh_ui_ShowHud`, `wh_ui_showCompass`, `wh_ui_ShowStats`,
  `wh_pl_showfirecursor`) na 0 przez istniejący helper `cvar`, `always_clean` woła `actor:WashDirtAndBlood(1)`,
  `fov` zdejmuje bazę raz (`System.GetViewCameraFov`) i stosuje `SetViewCameraFov(base*mnożnik)` co pass;
  `restore_body`: `hide_*` przez `cvar_back` (oryginał), `fov` przywraca bazę. Wartości i zapamiętanie oryginału
  korzystają z istniejącego stanu `KT2F`.
- **`src/features/registry.cpp`:** wpisy `visuals.*` były w `kPorted` jako `NotImplemented` — teraz, gdy są
  `PlayerToggle`, pętla rejestru nadaje im `Tested` z powodem „native implementation". Doprecyzowany powód
  `mp.camera_fov` (Unavailable) z cytatem dokumentacji 0.54.0 (`SetCamera`/`SetPlayerCamera`, brak API FOV własnej kamery).
- **Menu:** nowa strona „Ekran" pod WIZUALNE (`menu_model.cpp`) + rysowanie (`main_window.cpp`): karty „Pole widzenia",
  „Interfejs", „Postać". Przełączniki/wartość z menu, klawiszy, szybkiego paska, zapisu konfiguracji i ulubionych
  działają generycznie (`hotkeys.cpp` `find_toggle`/`apply_game_toggles`), bez dodatkowego kodu.
- **mp.camera_fov:** sprawdzono `C:/Users/lukib/Downloads/kcdmp-054-docs` — jedyny parametr FOV jest na `SetCamera`/
  `SetPlayerCamera` (sztywna kamera), brak zmiany FOV własnej kamery gracza. Zostaje `Unavailable` z powodem
  (rejestr + `KNOWN_ISSUES.md` SP-3 + `FEATURE_MATRIX.md`). Granicy (guard KCD:MP) nie obchodzimy.
- **Testy:** `tests/native/test_player_features.cpp` — budowa chunków (FOV mnoży bazę, cvary HUD set/back, always-clean
  myje), zakres wartości FOV, przywracanie przez `Rig`. `tests/native/test_feature_registry.cpp` — nowy test SP-3,
  `Tested` 57→63. `tests/lua/test_sp_features.lua` — cvary HUD 0 i przywrócone, always-clean myje raz, FOV 60*1.25=75,
  baza zdejmowana raz, przywracana. `FEATURE_MATRIX.md`: 6 wierszy `Tested`, zliczenie `do zbadania` 55→49,
  `wymaga testu w grze` 54→60.
- **Build/testy (`build-ralph`, `--no-smoke`):** 553 testy natywne (546 PASS, 0 FAIL, 7 SKIP live), testy Lua 0 błędów,
  `check_layers`/`check_targets`/`check_distribution: OK`. Smoke DLL pominięty — `KingdomCome.exe` i `KcdMp_launcher.exe`
  działały, nic nie wstrzykiwano. Codex niedostępny (limit do 2027-01-14) — przegląd tylko własny.
- **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST).** Procedura: `MP_REAL_TEST_REPORT.md`.

## 2026-12-27 — UNIFY-1: jeden program, bez profili Single Player / Multiplayer (gałąź `ralph/kcd2trainer-v2-054`)

Decyzja właściciela „jeden program" (`DECISIONS.md` D21, zastępuje D7 w części dotyczącej trybów). Usunięty podział na profile
SP/MP: jeden rejestr, jedno menu, jedna konfiguracja. O dostępności decyduje teraz to, co działa w danej chwili.

- **Nowy moduł `src/contracts/availability.*` (warstwa contracts, bez I/O).** `FeatureProvider` (ClientLocal/GameRuntime/
  LocalData/ServerService) przeniesiony tu z `features/feature.hpp`; `feature_availability(provider, RuntimeInputs)` liczy
  dostępność z wejść (`script_channel_ready`, `client_blocks_scripts`, `server_data_ready`, `local_data_ready`).
- **`features/feature.hpp`:** usunięty `enum class Profile`; `FeatureDescriptor.profile` → `.provider` (dołącza availability.hpp).
- **`features/registry.cpp`:** naprawiony uszkodzony find/replace poprzedniej, przerwanej iteracji (sklejone literały id
  `"mp.item_catalog"`/`"mp.camera_fov"`/`"mp.function_availability_diagnostics"`, literówka `GameRuntimer`, podwójny przecinek
  w `items.browser`, `n.profile`→`n.provider`). Każda funkcja ma teraz `provider`; opisy bez wzmianki o trybie.
- **Zmiany nazw w kodzie:** `is_single_player`/`is_sp` → `scripts_allowed`; klasy `SinglePlayerGameActions`/
  `SinglePlayerItemGrantService`/`SinglePlayerDataSource` → `ScriptGameActions`/`ScriptItemGrantService`/`ScriptDataSource`;
  `GameMode::SinglePlayer` → `GameMode::Standalone`; w `trainer_entry.cpp` `set_sp_unavailable`→`set_game_features_unavailable`,
  `kMultiplayerReason`→`kClientScriptsBlockedReason`.
- **UI:** zakładka „Multiplayer" usunięta (`menu_model.cpp`). Status serwera i ustawienia companiona przeniesione na stronę
  **Status** (`MainWindow::draw_server_section`, z `draw_multiplayer`); ekwipunek z API serwera zostaje na stronie Przedmioty.
  Lista „Funkcje na tym serwerze" usunięta jako duplikat tabeli funkcji + Diagnostyki (D20). Nagłówek wersji: „gra podstawowa"/
  „sesja KCD:MP" zamiast „Single Player"/„KCD:MP".
- **`FEATURE_MATRIX.md`:** kolumna „Profil" → „Dostawca" (`Gra`/`Lokalny`/`Dane`/`Serwer`), 117 wierszy przeliczonych z id;
  nagłówki „SP/KCD:MP w grze" → „W grze podstawowej / W sesji KCD:MP". Nowy akapit UNIFY-1. Statusy i zliczenie bez zmian.
- **Testy:** `test_feature_matrix.cpp` sprawdza kolumnę Dostawca (`provider_text`); `test_feature_registry.cpp` i
  `test_menu_model.cpp` przeniesione z `profile`/zakładki „multiplayer" na `provider`/stronę Status; `test_availability.cpp`
  (nowy, z poprzedniej iteracji): każdy wpis rejestru dostaje dostępność ze swojego dostawcy.
- **Naprawa builda:** `CMakeLists.txt` miał sklejone ścieżki (`game_actions.cppsrc/...`) po przerwanej iteracji — poprawione;
  dodany `src/contracts/availability.cpp`.
- **Akceptacja:** `grep -rniE "Profile::|SinglePlayer|Multiplayer profile|is_single_player" src tests` — pusty.
- **Wyniki:** build `build-ralph` czysty (EXE/DLL/ItemGiver/testy przelinkowane — launcher KCD:MP działał, ale nie trzymał
  plików build-ralph). `./scripts/test.sh --build-dir build-ralph --no-smoke`: natywne **549 testów, 542 PASS, 0 FAIL, 7 SKIP**
  (live), Lua wszystkie suity 0 błędów, kontrakt SDK 27 sygnatur, `check_layers`/`check_targets`/`check_distribution: OK`.
  **Smoke DLL pominięty** (`--no-smoke`): działał `KcdMp_launcher.exe` (PID 37916), nic nie wstrzykiwano. **NEEDS HUMAN TEST** —
  wygląd stron i brak zakładki Multiplayer w grze nie sprawdzone (procedura w `MP_REAL_TEST_REPORT.md`). Codex niedostępny
  (limit do 2027-01-14) — tylko własny przegląd diffu. Uwaga: commit niesie też dokończone, dotąd niezacommitowane SP-2
  (broń dystansowa i cele, poprzednia przerwana iteracja) — wpis niżej.

## 2026-12-26 — SP-2: Ranged i cele (gałąź `ralph/kcd2trainer-v2-054`)

Natywna implementacja V2 funkcji broni dystansowej i obrażeń na cel, port mechanizmu z V1
(`../KCD2Trainer-SP/lua/runtime/14_combat.lua`, `05_entities.lua`), bez kopiowania mostu Lua — przez istniejący kanał
skryptowy V2 (`player_features.*`, `sp_game_actions.*`).

- **`ranged.steady_aim`** (toggle): nowy `PlayerToggle::SteadyAim`. Perk gry `perk_steady_hand`
  (GUID `0f8234c4-…`, dokładnie jak w V1) dodawany przez `soul:AddBuff`, odświeżany co 3 s (wczytany zapis go odzyska),
  zdejmowany przy wyłączeniu (`restore_body`). Jak `no_fall_damage`: wykluczony z `restores_cvars` (buff przez `s`, po kontroli
  postaci).
- **`ranged.infinite_ammo`** (toggle): nowy `PlayerToggle::InfiniteAmmo`. Pierwsza przebieg zapamiętuje liczbę każdej klasy
  amunicji w ekwipunku, kolejne uzupełniają ją `inventory:CreateItem`. Amunicję rozpoznaje zbiór `KT2AMMO` wypchnięty raz z
  katalogu V2 (`ItemCategory::Ammo`, `trainer_entry::ammo_classes` → `build_ammo_table_chunk`), nie zgadywany w Lua. Pusty katalog
  (jeszcze nie wczytany) = cichy no-op, ponowiony w następnym przebiegu. Wyłączenie czyści zrzut (`F.ammo = nil`). Okres 0.5 s.
- **`ranged.max_marksmanship`** (akcja): nowy `ActionKind::MaxMarksmanship`. `marksmanship` podniesione do `RPG.SkillCap` przez
  `soul:AdvanceToSkillLevel`; nieznana umiejętność = `fail`.
- **`damage.kill_target` / `damage.heal_target`** (akcje): nowe `ActionKind::KillTarget`/`HealTarget`. Wspólny helper `look_target`
  (port `KT.look_target` z V1): żywy aktor najbliżej kierunku patrzenia w promieniu 50 m i stożku ~20° (`cos ≥ 0.94`), kamera z
  `System.GetViewCameraPos/Dir` (fallback na pozycję/kierunek gracza). Kill: `soul:DealDamage(0, zdrowie+1, p.id)`; Heal:
  `soul:DealDamage(-100, -100, p.id)`. Brak celu = `fail('brak celu – wyceluj…')`.
- **`ranged.aim_assist`**: **NotImplemented z konkretnym powodem.** Brak odpowiednika w V1 (nie ma takiej funkcji) i brak
  udokumentowanego wywołania gry naginającego tor/celowanie — wymagałoby hooka celowania. Powód per-id w rejestrze i
  `KNOWN_ISSUES.md` (SP-2).
- **Przegląd istniejących `damage.multiplier`/`damage.one_hit_kill`/`damage.taken`:** przejrzane, logika poprawna (mnożnik przez
  `hits('dealt', DealDamage(0, lost*(v-1)))`, one-hit przez `DealDamage(0, h+1)` z wyłączeniem mnożnika w tym samym przebiegu;
  `damage.taken` przez `refund('hp_part', 1/v)`, zakres `v≥1` więc zwrot nieujemny). **Błędów nie znaleziono** — brak poprawek,
  regresja w `test_sp_features.lua` nadal przechodzi.
- **Poprawka wywołana zadaniem:** `GameActionsView::supported`/`toggles_supported` rozszerzone z `uint32_t` do `uint64_t` — liczba
  `ActionKind` przekroczyła 32 (teraz 34), a `1u << kActionKinds` i `supported >> int(k)` dla ≥32 to było UB (ostrzeżenie
  `left shift count >= width of type`). Przesunięcia na `1ull`.
- **Podłączenie:** nowa strona menu „Broń dystansowa” (grupa WALKA) + cele dopięte do strony „Obrażenia” (`menu_model.cpp`,
  `main_window.cpp`, trzecia kolumna „Cel na muszce”), `find_action` w `hotkeys.cpp` — działa z menu, klawiszami, szybkim paskiem,
  zapisem konfiguracji i ulubionymi automatycznie. SP-only; w KCD:MP wyłączone (D7).
- **Wyłączenie/wczytanie/brak postaci/brak celu:** wyłączenie buffa steady_aim go zdejmuje; wyłączenie infinite_ammo czyści zrzut
  (amunicja już dana zostaje); błąd skryptu wyłącza toggle z powodem przy nim i w logu (`kPlayerFeatureMaxErrors`); brak postaci →
  `no_player`; akcja bez celu/umiejętności → `fail`.
- **Testy (TDD, RED→GREEN):** natywne — `test_feature_registry` (Tested 52→57, nowy test SP-2), `test_player_features`
  (`build_ammo_table_chunk` lowercase, jednokrotny push tabeli amunicji, brak push pustej tabeli). Lua na wygenerowanych skryptach —
  `test_sp_features.lua` (+ steady_aim on/off, infinite_ammo zrzut/uzupełnienie/re-enable/no-op bez KT2AMMO, max_marksmanship do
  capu i nieznana umiejętność, kill_target z pominięciem celu poza stożkiem i brakiem celu, heal_target). Mock rozszerzony o
  `GetViewCameraPos/Dir`, `GetWorldPos`/`GetName` encji, `ItemManager.GetItem`, `inventory` z ammo.
- **Wyniki:** `check_layers`/`check_targets`/`check_distribution: OK`. Natywne: 541 testów, 534 PASS, 0 FAIL, 7 SKIP (live). Lua:
  wszystkie suity 0 błędów (sp_features, player_features, kt_vitals, kt_grant, companion_integration, sdk_contract 27 sygnatur,
  sp_grant, esp). **DLL SMOKE PASSED** (gra i launcher nie działały — pełna weryfikacja, renderer `Active`, `ResizeBuffers1`,
  moduł zostaje załadowany). Build w `build-ralph`: DLL, EXE loadera, ItemGiver i binarka testów przelinkowane (nic nie trzymało
  plików). Codex niedostępny (limit do 2027-01-14) — tylko własny przegląd diffu. W grze z klientem 0.54.0: nie sprawdzone.
- **Uwaga:** `tests/native/test.hpp` i `tests/native/test_harness.cpp` nadal mają w drzewie roboczym niezależne, nie moje zmiany
  (utwardzenie harnessu, odnotowane już w SP-1). Nie commitowane w SP-2, nie zrewertowane.

## 2026-12-26 — SP-1: Sword (gałąź `ralph/kcd2trainer-v2-054`)

Natywna implementacja V2 funkcji walki mieczem, port mechanizmu z V1 (`../KCD2Trainer-SP/lua/runtime/14_combat.lua`),
bez kopiowania mostu Lua — przez istniejący kanał skryptowy V2 (wzorzec `player_features.*`, `sp_game_actions.*`).

- **`sword.combat_stamina`** (toggle): nowy `PlayerToggle::CombatStamina`. W `player_features.cpp` helper `in_combat()`
  (`soul:IsInCombatDanger() == 1`) i treść: w walce wytrzymałość uzupełniana do `ms` (`GetDerivedStat('mst')`); poza walką
  bez zmian. Okres 0.1 s.
- **`sword.exhaust_enemies`** (toggle): nowy `PlayerToggle::ExhaustEnemies`. W walce przeciwnicy w promieniu 6 m
  (`System.GetEntitiesInSphere`, filtr `soul`/`actor`, bez psów, koni i samego gracza) tracą całą wytrzymałość przez
  `soul:DealDamage(stamina, 0, p.id)`. Okres 0.25 s.
- **`sword.max_weapon_skills`** (akcja jednorazowa): nowy `ActionKind::MaxWeaponSkills` w `sp_game_actions.cpp`. Umiejętności
  `fencing, weapon_sword, heavy_weapons, weapon_large, weapon_unarmed, defense` podniesione do `RPG.SkillCap` (30 gdy gra go
  nie podaje) przez `soul:AdvanceToSkillLevel`; brak znanych umiejętności = `fail`.
- **`sword.auto_block`, `sword.auto_combo`, `sword.combat_advisor`**: **NotImplemented z konkretnym powodem.** W V1 też
  `K::Unavailable` (nigdy nie zbudowane, tylko etykiety i18n). Gra nie udostępnia udokumentowanego wywołania skryptowego do
  wymuszenia bloku/parowania, łańcucha kombinacji ani odczytu następnego ataku przeciwnika — wymagałyby hooka maszyny stanów
  walki/wejścia, nie udokumentowanego interfejsu. Powód per-id w rejestrze i `KNOWN_ISSUES.md` (SP-1).
- **Podłączenie:** nowa strona menu „Walka mieczem” (grupa WALKA, `menu_model.cpp` + `main_window.cpp`), `find_action` w
  `hotkeys.cpp` (akcja bez wartości) — przełączniki i akcja działają z menu, klawiszami, szybkim paskiem, zapisem konfiguracji
  (`apply_game_toggles` mirroruje stan do profilu) i ulubionymi automatycznie. W KCD:MP wyłączone (D7, mechanizm `player_features`).
- **Wyłączenie/wczytanie/brak postaci/brak celu:** wyłączenie przełącznika nie zostawia trwałego stanu (brak `restore_body`);
  błąd skryptu wyłącza przełącznik z powodem przy nim i w logu (istniejący mechanizm `kPlayerFeatureMaxErrors`); brak postaci →
  `no_player`; akcja bez znanych umiejętności → `fail`.
- **Testy:** natywne — `test_feature_registry` (Tested 49→52, nowy test SP-1); Lua na wygenerowanych skryptach —
  `test_sp_features.lua` (+przypadki: combat_stamina w/poza walką, exhaust_enemies z pominięciem psa/konia/gracza,
  max_weapon_skills do capu i przypadek braku umiejętności; mock rozszerzony o `IsInCombatDanger`, `AdvanceToSkillLevel`, `RPG`).
- **Wyniki:** `check_layers`/`check_targets`/`check_distribution: OK`. Natywne: 537 testów, 530 PASS, 0 FAIL, 7 SKIP (live).
  Lua: wszystkie suity 0 błędów (sp_features 60, player_features 9, kt_vitals 124, kt_grant 123, companion_integration 186,
  sdk_contract 27 sygnatur = 211, sp_grant 14, esp 57). Build w `build-ralph`: binarka testów i ItemGiver przelinkowane; **DLL
  loadera NIE przelinkowany** — działająca gra (KingdomCome PID 24312) i loader (PID 19408) trzymają `build-ralph/KCD2Trainer-V2.dll`
  i `.exe` (link: `Permission denied`); nie zabijano cudzych procesów. Cały zmieniony kod jest też w binarce testów (te same
  biblioteki `kt_v2_render`/`kt_app`/…) i kompiluje się oraz przechodzi testy — zawiódł tylko zapis pliku DLL. Smoke DLL: `--no-smoke`
  (działała gra). Codex niedostępny (limit do 2027-01-14) — tylko własny przegląd diffu. W grze z klientem 0.54.0: nie sprawdzone.
- **Uwaga:** `tests/native/test.hpp` i `tests/native/test_harness.cpp` miały w drzewie roboczym niezależne, nie moje zmiany
  (utwardzenie harnessu: test rzucający wyjątek = FAIL, nie abort). Nie commitowane w tej zmianie SP-1, nie zrewertowane.

## 2026-12-25 — Audyt: C-02, C-03, A-02, A-03, A-04, A-05, C-01 (gałąź `work/audit-followup`)

- **C-02:** wynik testów natywnych rozdzielony na PASS/FAIL/SKIP, `--require`, kody wyjścia (D19). Dawne „473 przeszły” to
  464 PASS i 9 SKIP. `live_companion.sh` wymaga testów swojego trybu.
- **C-03:** `lua_scan.lua` + `sdk_contract.lua` (parser zamiast wyrażeń regularnych, typy, podpięcie, README), `kcdmp_sim.lua` +
  `test_companion_integration.lua`. Znalezione i naprawione: `KtVitalsInit` przerywał start trybu gry bez `SetTimer`,
  `RegisterCommand` albo `Log` (kt_vitals 2.4.2); w README brakowało 7 używanych funkcji API.
- **A-02:** po zmianie adresu companiona pytanie idzie w następnym ticku (RED: 1 zapytanie zamiast 2).
- **C-01:** tryb `shipped`: dostarczany `kt_settings.lua` i katalog gry na prawdziwym serwerze 0.54.0, gracz-atrapa: Jaspis
  0 → 5, `Money` `category_denied`, nieznany GUID `unknown_item`, 101 sztuk `bad_amount`.
- **A-03/A-04/A-05:** README companiona, dokumenty stanu i macierz zgodne z kodem; macierz pilnowana testem.
- **A-01 (Ralph, `f1ab4a2`) sprawdzone niezależnie:** jego testy dają 5 błędów na starym `kt_vitals.lua` i 0 na nowym.
- **Dowód z gry (sesja użytkownika, 17:12, klient 0.54.0):** wstrzyknięcie, renderer `Active`, menu, `mp: session ok`; companion
  12002 na zdalnym serwerze.
- **Wyniki:** czysty build, `test.sh --no-smoke` bez błędów. Smoke DLL: SKIP (działała gra). Port 7793/27893 z wpisu zadania 12
  zajmował przebieg `live_companion.sh` z tej pracy. Przegląd: tylko własny, bez niezależnej recenzji.
NS.md`).
**Re-review:** 6 znalezisk ADDRESSED + 2 nowe Important (nieograniczona kolejka wejścia; fałszywa
teza w dokumentacji o naprawie late injection) — zgodnie z regułą "brak drugiej fali" jedno naprawione
od razu (czysto tekstowa korekta), drugie przekazane użytkownikowi.
**Commit:** `5a6c650` i kolejne w tej rundzie.

## 2026-12-20 — zadanie stabilności zlecone przez użytkownika (bounded queue, synchronizacja)

**Cel:** naprawić nieograniczoną kolejkę wejścia + synchronizację ResizeBuffers/Present +
obsługę niepowiązanych swapchainów + czyszczenie `pending_swap_chains_`.
**Dwie pełne rundy:** runda 1 recenzja znalazła 1 Critical (C-1: erase-on-consume złamał legalne
odzyskanie po transient failure) + 5 Important. Runda 2 naprawiła wszystko, re-review czyste poza
4 Minor odłożonymi świadomie.
**Wyniki:** 119 testów, `check_distribution: OK`.
**Commit:** `5f0e4a4` → `47d4a06`.

## 2026-12-20 — przygotowanie builda do pierwszego testu w prawdziwej grze

**Cel:** zweryfikować aktualny build (commit, czystość drzewa, SHA256) bez zakładania, że istniejące
artefakty są aktualne.
**Rozwiązanie:** pełny `rm -rf build` od zera, nie zaufanie istniejącym plikom mimo pasujących dat.
**Wyniki:** 119/119, `check_distribution: OK`.

## 2026-12-20 — PIERWSZY realny test w KCD2 (Single Player)

**Wynik potwierdzony przez użytkownika:** overlay widoczny nad realnym obrazem gry, licznik klatek
rośnie, realny SwapChain przechwycony — pierwsze w historii projektu częściowe potwierdzenie
działania w prawdziwej grze. Jednocześnie 3 problemy: (A) mysz nadal obraca kamerę mimo otwartego
menu; (B) fałszywy `Error` przy starcie (self-healing po ~4s); (C) tekst diagnostyki myli `Error` z
`NotImplemented`.

## 2026-12-20 — naprawa Problemów A/B/C (2 rundy implementacji + recenzji)

**Przyczyna B:** `handle_resize_buffers()` traktował "oczekujący, nigdy niezbindowany" swap chain jak
zbindowany. **Przyczyna C:** `build_attach_summary()` zlewał `Error`/`NotImplemented` w identyczny
tekst. **Przyczyna A (runda 1):** `WM_INPUT` nigdy nieklasyfikowany jako mysz.
**Runda 1:** `WM_INPUT` zaczyna być blokowany przy `want_capture_mouse` (hover). Recenzja: 3 Important
(brak rozróżnienia typu raw input mysz/klawiatura; brak wymaganego `DefWindowProc`; **bramkowanie po
hover prawdopodobnie nie zadziała, bo `WM_INPUT` nie niesie pozycji ekranowej** — to był pierwszy
sygnał tego, co później potwierdził audyt V1).
**Runda 2:** poprawiono wszystkie 3 + zmieniono projekt na blokowanie zawsze przy otwartym menu (nie
hover). 129 testów. Re-review czysty.
**Commit:** `477874d`/`9c01083`/`7794d93` (runda 1), `d20fd76`/`d24a7d3`/`3de1471` (runda 2).

## 2026-12-21 — diagnostyka telemetryczna (`MouseCaptureDiagnostics`) + naprawa zawieszonego przycisku

**Cel:** zamiast zgadywać czwartą poprawkę `WM_INPUT`, dodać dowody. Naprawiono też realny, odłożony
wcześniej błąd (przycisk myszy raw input mógł zawiesić się w grze).
**Wyniki:** 142 testy. Recenzja: 0 Critical/Important (1 Important doc-only w raporcie implementatora,
poprawione bezpośrednio).
**Commit:** `32a95b9`/`0299915`/`8a7f15d`.
**Rezultat kluczowy:** pierwsze realne dane z gry — `raw mouse: 0 received` w DWÓCH sesjach,
`legacy mouse: 339/134 received, 0 swallowed`. Patrz `KNOWN_ISSUES.md`.

## 2026-12-21 — naprawa legacy mouse capture (na podstawie danych telemetrycznych)

**Przyczyna:** `is_legacy_mouse_capture_active()` bramkowana po `want_capture_mouse` (hover), który
nigdy nie staje się `true` w realnej rozgrywce — ten sam mechanizm zawodności co dla raw inputu.
**Rozwiązanie:** bramkowanie po samym stanie menu + ochrona zwolnienia przycisku.
**Wyniki:** 147 testów. Recenzja: 0 Critical/Important w kodzie; 1 Important poprawiona (raport
nadinterpretował dane jako dowód, a nie tylko spójną z nimi hipotezę — poprawiono wprost).
**Commit:** `ef9a0d0` (poprawka), `ac08601` (korekta sformułowań po recenzji).
**Status:** zaimplementowane, **nie potwierdzone w grze** w chwili dodania tego wpisu.

## 2026-12-21 — AUDYT V1 + PORT mechanizmu kradzieży aktywacji okna

**Cel (zlecony wprost przez użytkownika):** przestać eksperymentować z wariantami przechwytywania bez
sprawdzenia sprawdzonego, działającego rozwiązania V1.
**Przeanalizowane (tylko odczyt, V1 nietknięte):** `KCD2Trainer-SP/src/trainer/overlay/overlay.cpp`,
`src/trainer/core/app.cpp`, historia Git (jeden baseline commit, brak historii iteracji).
**Ustalenie:** V1 zatrzymuje kamerę przez `SetForegroundWindow`/`ClipCursor(nullptr)` — kradzież
aktywacji okna gry, nie klasyfikację komunikatu. Pełny opis: `V1_V2_COMPARISON.md`.
**Rozwiązanie:** okno-pułapka w `win32_input.cpp` + `Dx12Renderer::is_exclusive_fullscreen()`
jako zabezpieczenie przed regresem w trybie wyłącznego pełnego ekranu (ryzyko, którego V1 nigdy nie
miał, bo nie hookuje realnego swap chaina gry).

**Implementacja + 3 rundy niezależnej recenzji (2026-12-21/22):**

- **Runda 0 (pierwsza implementacja, commity `6036fad`/`1786285`, 157 testów):** okno-pułapka +
  `ClipCursor`/`SetForegroundWindow` + `WM_MOUSEACTIVATE` pominięte + zabezpieczenie
  exclusive-fullscreen. Recenzja (opus): **1 Critical** — okno-pułapka tworzone na wątku
  Present/render, który nigdy nie pompuje komunikatów → po kradzieży aktywacji klawiatura (w tym
  INSERT/ESC) znika bez śladu, menu nie da się zamknąć. **2 Important** — brak obsługi
  `WM_MOUSEACTIVATE` (kliknięcie w menu prawdopodobnie oddaje aktywację z powrotem do gry, gasząc
  ochronę); zabezpieczenie exclusive-fullscreen domyślnie zwracało "bezpiecznie kraść" w obu
  niepewnych przypadkach (brak zbindowanego swap chaina; `GetFullscreenState()` samo zawodzi) —
  odwrotny kierunek niż bezpieczny. Werdykt: nie gotowe.
- **Runda 1 poprawek (commity `96922c2`/`79656f5`, 158 testów):** okno-pułapka dostało własny,
  dedykowany wątek (`std::thread`) z prawdziwą pętlą `GetMessageW`/`DispatchMessageW`; wspólna
  funkcja obsługi klawiatury (`process_message_and_detect_transition`) użyta przez oba WndProc
  (gry i pułapki); `WM_MOUSEACTIVATE` → `MA_NOACTIVATE` gdy menu otwarte; oba domyślne przypadki
  zabezpieczenia fullscreen odwrócone na "nie wiem → traktuj jako exclusive → pomiń kradzież";
  logowanie z realnym sprawdzeniem `SetForegroundWindow`/`GetForegroundWindow`. Scoped re-review
  (opus): wszystkie 5 wcześniejszych znalezisk potwierdzone naprawione, ale **nowy Critical**
  wprowadzony przez samą poprawkę — moduł-globalny, wciąż-joinable `std::thread` przy wyjściu z
  procesu woła `std::terminate()` (ponieważ `entry.cpp` celowo pomija teardown przy prawdziwym
  zakończeniu procesu) — **empirycznie odtworzone** przez recenzenta tym samym toolchainem/flagami
  linkera. Plus 1 Important — podsumowanie diagnostyczne sesji menu przestawało się logować w
  normalnym przypadku (przejście zamknięcia wykrywane teraz na wątku pułapki, nie na wątku gry).
  Werdykt: nie gotowe.
- **Runda 2 poprawek (commit `e9f9ccf`, 161 testów; implementator padł raz w trakcie z powodu
  przejściowego błędu sieci API, bez utraty pracy, wznowiony):** `std::thread` zastąpiony surowym
  `HANDLE` z `CreateThread` (bez destruktora RAII, który mógłby wywołać `terminate`); osobna,
  czysto-logiczna funkcja wykrywania przejścia diagnostyki (`diagnostics_action_for_transition`) z
  własnym, lokalnym dla wątku gry stanem "ostatnio widziany stan menu", niezależnym od pary
  `was_open`/`is_open_now` napędzającej kradzież aktywacji. Scoped re-review (opus): recenzent
  **sam odtworzył** stary crash (`std::terminate`, kod wyjścia 127) i **potwierdził jego zniknięcie**
  w nowej wersji (20 cykli start/stop bez wycieku, `ExitProcess` kończy się kodem 0). Diagnostyka
  potwierdzona poprawna. Jedno znalezisko Minor (nieaktualny komentarz, bez wpływu na działanie) —
  poprawione bezpośrednio przez kontrolera (commit `07fb4f3`), bez kolejnej rundy. **Werdykt: gotowe
  do testu w grze na poziomie kodu/buildu.**

**Wyniki końcowe:** 161 testów, `check_distribution: OK`, 3 niezależne, czyste buildy (implementator
+ 2× recenzent) + 1 własny build kontrolera po finalnej poprawce.
**Status:** zaimplementowane, zrecenzowane, **nie potwierdzone w prawdziwej grze** — patrz
`KNOWN_ISSUES.md` po 5 konkretnych pytań, które rozstrzygnie tylko realny test w KCD2.

## 2026-12-22 — Stage 2A: REAL-GAME TEST PASSED + finałowy audyt + 4 poprawki Minor

**Cel:** zadanie użytkownika "Stage 2A — Final Verification, Documentation & Release Audit":
zarejestrować potwierdzony test w prawdziwej grze, przeanalizować niespójność logu powrotu fokusu,
przeprowadzić finałowy audyt całej gałęzi, wykonać pełny build+testy+recenzję, zaktualizować
dokumentację, przygotować (bez implementacji) raport gotowości do Stage 2B.

**Test w prawdziwej grze (potwierdzony przez użytkownika, Single Player):** INSERT otwiera menu;
kamera przestaje reagować na mysz przy otwartym menu; menu działa; powtarzalne otwieranie/zamykanie;
sterowanie wraca po zamknięciu; `Dx12Renderer` osiąga `Active`; overlay renderuje się w realnym
procesie gry. Log: `Dx12Renderer: status NotImplemented -> Active`, `independent Present observed
within 10s`, `foreground is now the focus-trap window as expected`. Zarejestrowane w
`PROJECT_STATE.md`/`KNOWN_ISSUES.md` jako **pierwsze pełne potwierdzenie działania mechanizmu
kradzieży aktywacji przeniesionego z V1.**

**Analiza niespójności logu powrotu fokusu:** w części sesji log pokazywał
`foreground is now NOT the game window`, mimo że użytkownik potwierdził działające sterowanie w tej
samej sesji. Prześledzone do `execute_foreground_action()`'s `kReturnToGame` — `SetForegroundWindow`
wołane z wątku okna-pułapki (inny wątek niż okno gry), natychmiastowy `GetForegroundWindow()` bez
opóźnienia. Hipoteza: wyścig w odczycie aktywacji międzywątkowej, nie błąd funkcjonalny — brak
dowodu awarii użytkowej. **Decyzja: mechanizm NIE zmieniony.** Dodana tylko nieinwazyjna poprawka
diagnostyki (patrz niżej, poprawka 4).

**Finałowy audyt całej gałęzi (dispatch: opus, `general-purpose`):** 0 Critical, 1 Important
warunkowy (nieprzetestowana zmiana rozdzielczości/trybu wyświetlania — dwa konkretne mechanizmy:
`ResizeBuffers1` niehookowany, `is_exclusive_fullscreen()` surowy wskaźnik bez śledzenia cyklu
życia — **nie naprawiane bez dowodu**, zgodnie z rekomendacją audytu "przetestuj najpierw"), kilka
Minor, 11 niespójności dokumentacja-vs-implementacja.

**4 poprawki Minor zaimplementowane bezpośrednio przez kontrolera (uzasadnione, tanie, bez zmiany
architektury):**
1. `dx12_renderer.cpp`: `release_gpu_resources()` wołane też w gałęzi porażki `reinit_gpu_resources`
   (wcześniej tylko przed próbą) — zapobiega wyciekowi częściowo zaalokowanych zasobów GPU. Nowy
   test: `dx12_renderer_releases_gpu_resources_again_on_a_failed_reinit_not_just_before_attempting_it`.
2. `dx12_hook.cpp`: `try_patch()` publikuje `orig_storage` (nie-atomowy odczyt slotu) PRZED
   faktycznym atomowym podmieniem slotu (`virtual_protect_patch`), nie po — zamyka okno wyścigu,
   w którym trampolina mogłaby odczytać `orig_storage` zanim dostała realną wartość.
3. `entry.cpp`: usunięte wywołanie `kt::log::info(...)` w gałęzi `DLL_PROCESS_DETACH` przy
   faktycznym zakończeniu procesu — ryzyko zawieszenia `DllMain` na mutexie loggera, jeśli
   `ExitProcess` zabił inny wątek trzymający ten sam mutex. Usunięty też nieużywany `#include
   "core/log.hpp"`.
4. `win32_input.cpp`: log niespójności powrotu fokusu zapisuje teraz faktyczny `GetForegroundWindow()`
   (hex, `%p`) zamiast tylko tak/nie — pozwoli przyszłej sesji odróżnić `NULL` (wspiera hipotezę
   wyścigu) od innego realnego uchwytu (wskazywałoby na prawdziwy problem).

**Poprawki dokumentacji (bez zmiany zachowania):** nazwa funkcji `focus_trap_thread_main()` →
`focus_trap_thread_proc()` w komentarzach `win32_input.hpp`/`.cpp`; skill `kcd2trainer-architecture`
uzupełniony o `Present1`/brak hooka `ResizeBuffers1`/mechanizm okna-pułapki z własnym wątkiem/ryzyko
cyklu życia w `is_exclusive_fullscreen()`; skill `input-capture-debugging` — udokumentowany wyjątek
(`focus_trap_wndproc` połyka każdy `WM_KEYUP`) od reguły "zwolnienie zawsze przechodzi";
`KNOWN_ISSUES.md` — skorygowane błędne powołanie się na "udokumentowaną semantykę Win32"
(w rzeczywistości MS dokumentuje coś przeciwnego), przeformułowane jako hipoteza.

**Build/testy po poprawkach:** czysty `rm -rf build` + `ninja -C build -j1` (46/46), 162/162 testów
(161 + 1 nowy), `check_distribution: OK`.

**Niezależna recenzja tych 4 poprawek (opus, `general-purpose`, diff 355 linii src/+tests):**
werdykt — **kod wszystkich 4 poprawek jest poprawny i bezpieczny, 0 nowych błędów.** Przeanalizował
każdą ścieżkę porażki `reinit_gpu_resources()` wobec `release_gpu_resources()` (bezpieczne w każdym
stanie częściowym), potwierdził brak nowego wyścigu w poprawce 2 (wstępny nie-atomowy odczyt nie
gubi żadnego równoległego zapisu, bo żaden kod nie woła trampoliny przed faktyczną podmianą slotu),
potwierdził rozmiar bufora w poprawce 4 (`char[19]`, `%p` daje dokładnie 16 cyfr hex na tym
toolchainie — zweryfikowane empirycznie). Wymagał przed commitem: (1) aktualizacji
`docs/MANUAL_SMOKE_TEST_STAGE2A.md` (test 9 oczekiwał linii logu, którą poprawka 3 usunęła na
zawsze), (2) poprawienia dwóch nieścisłych komentarzy (`entry.cpp` twierdził, że "nikt by i tak nie
przeczytał tego logu" — nieprawda, log był flushowany i czytany właśnie w teście 9 — zapisany jako
realny koszt zmiany, nie zignorowany; `dx12_renderer.cpp` twierdził, że `release_gpu_resources()`
jest wołane "bezwarunkowo przy każdym wejściu" — nieprawda, tylko na ścieżce rebindu). Opcjonalnie
zasugerował jawne "NULL" zamiast samych zer w logu poprawki 4 — zaimplementowane.

**Poprawki po recenzji (bez kolejnej rundy — czysto tekstowe/komentarzowe, zgodnie z ustaloną
praktyką tej sesji):** zaktualizowany `MANUAL_SMOKE_TEST_STAGE2A.md` test 9 (brak linii "detaching"
jest teraz warunkiem PASS, nie rozbieżnością); poprawione oba nieścisłe komentarze; dodane jawne
"NULL" w logu poprawki 4.

**Finalny build po korektach:** czysty `rm -rf build`, 46/46, **162/162 testów**,
`check_distribution: OK`.
**SHA256 finalnego builda:**
```
KCD2Trainer-V2.exe: d3614a39037908a1e8a7546b7d848dfefb119bbd8248b474767ddc260e77d1a8
KCD2Trainer-V2.dll: f7b2fa8737a2b06b939e2fdd6db5595b401242a29108d0668847b631fe35a7e8
```
**Pozostałe problemy:** 1 Important warunkowy z audytu finałowego (zmiana rozdzielczości/trybu
wyświetlania, nieprzetestowana w grze) — celowo nie naprawiany bez dowodu, czeka na konkretny test
użytkownika. Reszta Minor z audytu (Alt+Tab, trzymany klawisz przy kradzieży, denylist
`check_distribution.sh`, wąski wyścig reinitu okna-pułapki na nowy HWND, pojedyncza porażka
tworzenia okna-pułapki bez retry) — udokumentowana w `KNOWN_ISSUES.md`, nie naprawiana (brak dowodu
błędu użytkowego, poza zakresem tego audytu lub zbyt rzadki przypadek, by uzasadnić zmianę kodu bez
testu).

## 2026-12-22 (druga sesja tego dnia) — Stage 2A: ZAMKNIĘCIE ostatniego warunkowego problemu

**Zdarzenie:** użytkownik przetestował w prawdziwej grze zmianę rozdzielczości i trybu wyświetlania
przy aktywnym overlayu i potwierdził: działa bez crasha/artefaktów.
**Efekt:** zamyka jedyny pozostały warunkowy Important z finałowego audytu Stage 2A (`ResizeBuffers1`
niehookowany, `is_exclusive_fullscreen()` surowy wskaźnik) — zgodnie z rekomendacją audytu, obie
poprawki pozostają niezaimplementowane (test przeszedł, więc nie ma dowodu problemu).
**Status: Stage 2A ZAMKNIĘTY.** Nie otwieramy go ponownie bez wykazanej regresji.
**Zaktualizowane:** `PROJECT_STATE.md`, `KNOWN_ISSUES.md`.

## 2026-12-22 — Stage 2B: rozpoczęcie implementacji funkcji gameplayowych

**Zadanie użytkownika:** "KCD2Trainer-V2 — STAGE 2B: ROZPOCZĘCIE IMPLEMENTACJI" — zaimplementować
teraz pierwszą rzeczywistą funkcję gameplay Single Player jako pełny wertykalny wycinek (silnik →
dane → render), nie kolejny etap czysto infrastrukturalny. Preferowany wybór użytkownika: panel
stanu gracza (zdrowie/stamina, tylko do odczytu).

**Audyt przed implementacją:** przeczytane (odczyt, bez zmian): `src/features/registry.*`
(Feature Registry — 105 pozycji, żadna nie czyta stanu gracza), `src/engine/genv.*`/
`kcd2_layout.hpp` (istniejąca infrastruktura wykrywania `gEnv`/vtable, zero offsetów encji
gracza), `src/data/data_source.hpp` (czyste stuby), `src/dll/trainer_entry.cpp`, `src/render/
dx12_renderer.cpp` + `proof_of_life.*` (wzorzec integracji panelu ImGui do skopiowania), V1
(READ-ONLY): `CLAUDE.md`, `docs/GAME_API.md` (brak gettera zdrowia/staminy w tabeli — V1 ma tylko
akcje/settery), `src/trainer/core/game.cpp`/`bridge.cpp`/`hook.cpp`, `src/engine/
tick_trampoline.S`, `lua/runtime/10_player.lua` (potwierdzone: `soul:GetState`/`SetState` to
realny, używany w V1 wzorzec, nieudokumentowany w `GAME_API.md` samego V1).

**Research zewnętrzny (poza V1):** szukane niezależne potwierdzenie `GetState`/`SetState` dla
KCD2. Znalezione: `soul:SetState('state', level)` potwierdzone na publicznej stronie kodów do
konsoli KCD2 (niezależnie od V1). `soul:GetState` — BRAK niezależnego potwierdzenia, także po
otwarciu oficjalnej strony Warhorse ScriptBind (`https://warhorse.nexusmods.com/diff.html` —
treściowo pusta, sama zapowiedź). Decyzja: traktować `GetState` jako hipotezę z realnego,
działającego (ale niepotwierdzonego w grze) kodu V1, nie jako wymysł ani jako potwierdzony fakt —
pełne uzasadnienie w `DECISIONS.md` D6.

**Implementacja (wertykalny wycinek, wszystko nowe o ile nie zaznaczono inaczej):**
- `src/engine/game_engine.*` — `GameEngine`, port warstwy silnikowej V1-owej `Game` (atach,
  `exec_lua`, kanał `kt_out`), na bazie ISTNIEJĄCYCH funkcji `genv.cpp` (zero duplikacji).
- `src/engine/tick_hook.*` + `tick_trampoline.S` (dodany język `ASM` do `CMakeLists.txt`) — detour
  `CharacterManager::Update`, port trybu vtable-slot z V1-owego `hook.cpp`.
- `src/engine/player_state.*` — czysta logika: budowa zapytania Lua (z defensywnym `pcall`/
  sprawdzeniem typu, sentinel `no_player`/`read_failed`), parsowanie odpowiedzi.
- `src/engine/player_state_poll.*` — `PlayerStatePoller`, throttlowane odpytywanie przez
  `IScriptChannel` (nowy interfejs — umożliwia testowanie bez realnej gry przez fake), cache
  chroniony mutexem.
- `src/data/data_source.hpp` — `IDataSource::get_player_state()` (nowa metoda z domyślną
  implementacją), `SinglePlayerDataSource` czyta z `PlayerStatePoller`.
- `src/render/player_state_panel.*` — czysta funkcja rysująca ImGui (wzorzec `draw_proof_of_life`),
  spięta w `Dx12Renderer::draw_frame()` przez nowy `set_player_state_source()`/
  `player_state_source_` pod istniejącym `state_mutex_`.
- `src/features/feature.hpp` — nowy stan `FeatureStatus::RealGameVerified`.
- `src/features/registry.cpp` — nowa pozycja `player.state_panel` (status `Tested`).
- `src/dll/trainer_entry.cpp` — spięcie całości przy starcie (z ograniczoną pulą prób ataku na
  silnik, tak jak istniejący wzorzec dla `try_install()`), zdjęcie hooka przy `UnloadTrainerHooksOnly()`.
- 22 nowe testy jednostkowe (`test_player_state.cpp`, `test_player_state_poll.cpp`,
  `test_tick_hook.cpp`) + aktualizacja `test_feature_registry.cpp` dla nowej liczby pozycji/stanu.

**Build/testy przed recenzją:** czysty `rm -rf build`, 184/184 testów, `check_distribution: OK`.

**Niezależna recenzja (dispatched przez kontrolera, general-purpose, pełny zakres nowego i
zmienionego kodu + odczyt V1-owych plików referencyjnych):** 0 Critical. **2 Important:**
1. `tick_hook.cpp` nie miał odpowiednika `dx12_hook.cpp`'s `begin_shutdown()`/
   `wait_for_quiescence()` — ryzyko (dziś nieosiągalne w praktyce, bo nic nie woła `FreeLibrary`
   na tym DLL jeszcze) crasha gry przy odładowaniu DLL w trakcie wywołania na wątku głównym gry.
2. Nowy kod cytował wpisy w `DECISIONS.md`/`KNOWN_ISSUES.md`/`PROJECT_STATE.md` jako uzasadnienie
   decyzji, których te pliki jeszcze nie zawierały (ten dokument w trakcie pisania).
Kilka Minor: `strtod` akceptował `"nan"`/`"inf"` jako "poprawną" liczbę; brak testu dla
`set_player_state_source()`; bezpośredni odczyt `*slot` z pominięciem `MemoryReader` (uznane za
wierny port V1, nie nowy błąd — zaakceptowane bez zmian, patrz `KNOWN_ISSUES.md`); brak atomika na
`g_callback`/`kt_v2_original_update` (uznane za tę samą, już zaakceptowaną postać ryzyka co
`s_active` w `dx12_renderer.cpp` — zaakceptowane bez zmian); boundary SEH vs C++ exception w
`kt_v2_on_main_tick()` doprecyzowane w komentarzu.

**Poprawki po recenzji (kontroler, przed commitem):**
1. `tick_hook.*` — dodana para `main_tick_hook_begin_shutdown()`/`main_tick_hook_wait_for_
   quiescence()` (identyczny wzorzec co `dx12_hook.*`), wołana w tej kolejności w
   `UnloadTrainerHooksOnly()` przed `main_tick_hook_remove()`. Nowy test współbieżności
   (wątek blokujący + krótki timeout + zwolnienie + sukces).
2. `player_state.cpp` — `parse_strict_double()` odrzuca teraz NaN/Infinity (`std::isfinite()`).
3. `dx12_renderer.*` — nowy `player_state_source_for_test()` + test round-trip dla
   `set_player_state_source()`.
4. Ten dokument + `PROJECT_STATE.md`/`DECISIONS.md`/`KNOWN_ISSUES.md` — wpisane treści, na które
   nowy kod się powoływał (zamknięcie drugiego Important).

**Zaktualizowane:** `PROJECT_STATE.md`, `DECISIONS.md` (D6), `KNOWN_ISSUES.md`, ten plik,
`docs/MANUAL_SMOKE_TEST_STAGE2B.md` (nowy — procedura testu manualnego, NIE uruchomiona).

**Status: zaimplementowane, 0 Critical/Important otwartych, 0 razy potwierdzone w prawdziwej
grze.** Dokładne liczby testów/SHA256 po finalnym builcie — patrz `PROJECT_STATE.md`.

## 2026-12-22 — Stage 2B MP: diagnoza GameEngine w KCD:MP + pierwsza warstwa danych Multiplayer

**Diagnoza (dowody: `trainer.log` + `client.log` KCD:MP z tej samej sesji):**
- Attach w MP zawiódł wyłącznie przez czas startu. Silnik był gotowy około 25 s po wstrzyknięciu,
  a nasz limit wynosił około 1 s.
- Adres gEnv był poprawny (= `WHGame.dll+0x49D6F00`, jak u KCD:MP).
- Most Lua nie został ani razu wywołany.
- Pełny opis: `KNOWN_ISSUES.md`.

**Rozpoznanie integracji:** dokumentacja docs.kcd-mp.com, lokalne SDK (`KcdMp.d.lua`) i prywatna,
lokalna kopia `KcdMp.Server 0.52.0` w scratchpadzie (`[master] url = ""`, port 27811, nigdzie
nieogłaszana, zatrzymana po testach). Na żywo potwierdzone:
- prawdziwe klucze JSON `http_status`;
- luanet `TcpListener` w trybie Lua.

**Zaimplementowane (TDD):**
- `attach_retry` i `describe_genv_members`;
- logowanie `attach()` tylko przy zmianie;
- `mp_session` (wykrycie MP);
- `net/json`, `net/http_client`, `WinHttpClient`;
- `mp_status`, `mp_poller`, `link_code`, `kv_config` (mp.ini);
- prawdziwy `MultiplayerDataSource`;
- `mp_panel_model` i `mp_panel`;
- `Dx12Renderer::set_multiplayer_source`;
- `trainer_entry`: wątek MP, brak hooka ticka i Lua w MP, linia trybu w podsumowaniu;
- companion `kcdmp-companion/kt_vitals` z testami Lua;
- rejestr: `mp.session_info` i `mp.own_character_info` → `Tested`;
- D7;
- procedura `MANUAL_SMOKE_TEST_STAGE2B_MP.md`.

**Niezależna recenzja (zlecona przez kontrolera, nie implementatora):** 0 Critical, 5 Important,
11 Minor.
- Naprawione: I1, I3, I4 oraz I5 (TOCTOU), a także M1–M3 i M6–M11, plus dwa Minor z ponownej
  recenzji (`WinHttpSetOption` fail-closed, `KillTimer`).
- RED potwierdziło realne błędy M8 (locale: 87.5 → 87) i M9 (podążanie za 302).
- Odrzucone z uzasadnieniem SDK: I2.
- Zaparkowane: M4, M5 i utajona część I5.
- Zawężona ponowna recenzja: brak nowych Critical i Important.

**Weryfikacja:**
- czysty `rm -rf build`: 251 testów natywnych / 0 błędów, 36 sprawdzeń Lua / 0 błędów,
  `check_distribution: OK`;
- testy na żywym serwerze:
  - parse statusu;
  - e2e poller → `not_linked`;
  - 403/404/429;
  - 21 zerwanych połączeń;
  - hot reload ×2.

**NIE potwierdzone w prawdziwym kliencie KCD:MP.** `RealGameVerified` = 0.

SHA256 finalnego builda:
```
KCD2Trainer-V2.exe: ef9e2884ac302869e4acb4f2ffa4d8f980ed2109e74ff98c49ba2dc65362c1ee
KCD2Trainer-V2.dll: ea53f6cf22e43f8e13fbfe13ded2d42ab7a22bcccb0b13f6668048e10c4a7629
```

## 2026-12-22 — Stage 3: Item Browser (+ przedmioty z modów serwera KCD:MP)

**Audyt źródeł:**
- V1 (tylko odczyt): `StaticTablesProvider` / `zip_reader` / `item_tables_xml` czyta te same pliki.
- Tables.pak gry 1.5.6: `Libs/Tables/item/item.xml` + `item__*.xml` (ItemClasses 8) oraz tabele
  typów.
- Lokalizacja: `English_xml.pak` / `Polish_xml.pak` → `text_ui_items.xml`.
- BSP_KCD2: wyłącznie statyczny odczyt napisów UI jako referencja funkcjonalna (spawner,
  wyszukiwanie po nazwie i nazwie wewnętrznej, kategorie); bez uruchamiania i bez kopiowania.
- SDK KCD:MP: brak API przedmiotów dla klienta.
- Na prośbę użytkownika dodano mody serwera z `%LOCALAPPDATA%\KcdMp\servermods`: 13 z 20 modów ma
  tabele przedmiotów; 1045 rekordów, w tym 108 nadpisujących `Id` z gry bazowej.

**Ustalenia z danych:**
- `ointment_item_type` to bandaże, zestawy naprawcze i perfumy, a nie mikstury.
- Mikstury to `Food Type=1`.
- Zbroję od ubrań rozróżnia `UiSound`.
- `MissileWeaponClass` ma własne id.
- 577 elementów podrzędnych dokumentów nie jest rekordami.
- 8 rekordów gry nie ma lokalizacji; kilka kluczy w Tables.pak kończy się znakiem nowej linii.

**Zaimplementowane (TDD):**
- `pak/zip_archive` + `inflate_stb` (stb_image v2.34, MIT/PD, kopia z V1);
- `items/item_xml`, `item_model`, `item_database`, `item_search`, `item_details`,
  `item_templates`, `item_repository`, `item_sources`, `item_browser_model`;
- `render/item_browser_panel`, `render/ui_font`;
- `trainer_entry`: wątek przedmiotów (ładowanie + eksport);
- rejestr: `items.browser`; `mp.item_catalog` → Tested;
- `.gitignore`: `.claude/settings.local.json` (lokalny plik uprawnień, nie dla repozytorium);
- D8, `MANUAL_SMOKE_TEST_STAGE3.md`.

**Niezależna recenzja (zlecona przez kontrolera):** 0 Critical, 1 Important, 13 Minor.
- I1 (wyjątek w wątku zabiłby grę; niezaufane mody bez limitów) naprawione.
- Minor naprawione oprócz M6 (rozstrzygnięte danymi: 0 duplikatów).
- Ponowna recenzja: zatwierdzone; 2 nowe Minor naprawione, 1 teoretyczny opisany.

**Weryfikacja:**
- czysty build: 301 testów natywnych / 0 błędów, 36 Lua / 0 błędów, `check_distribution: OK`;
- live test na prawdziwych danych tego komputera: 6541 przedmiotów z 29 plików tabel
  (1045 z 13 modów, 108 nadpisań), 0 pominiętych, 6249 z nazwą EN/PL.

**NIE potwierdzone w grze** (okno, czcionka, schowek, eksport).

SHA256:
```
KCD2Trainer-V2.exe: 5dbee596ad56609c3876d7beb2145c49d67d669bf5bc12ed92368b328d188dfc
KCD2Trainer-V2.dll: 8935512304b77d99625ef16cfc0a5c0052fad1f749f4d253e1e06e3e41c20009
```

## 2026-12-22 — Stage 5 (runda 1): Item Grant w KCD:MP przez kt_grant + GivePlayerItem

**Audyt:**
- V1 (tylko odczyt) w MP kopiował `/give`, a w SP używał `items.spawn` / `CreateItem` przez Lua.
- BSP (tylko napisy i log): natywne dodawanie w pamięci klienta; nie przenosimy.
- SDK 0.52 i aktualna dokumentacja online mają identyczne sygnatury `GivePlayerItem`,
  `GetPlayerInventory`, `GetItemInfo`, `IsPlayerAdmin`, `GetPlayerUid`.
- Log klienta pokazuje klienta 0.53.0 (protokół v138). Wersji serwera 0.54.0 nie da się z niego
  odczytać, więc przyjmujemy ją ze słów użytkownika.

**Zaimplementowane (TDD):**
- `kt_grant.lua` i router w `kt_vitals.lua`;
- `IHttpClient::post` / WinHTTP POST;
- `data/mp_item_grant.*`;
- `random_request_id`;
- sekcja „Add to inventory” w Item Browser;
- wpis rejestru `mp.item_grant`;
- pakiet `scripts/package_companion.sh`;
- `--build-dir` w `test.sh` (gra trzymała `build\KCD2Trainer-V2.dll`).

**Prawdziwy KcdMp.Server 0.52 (prywatna kopia, eksport tabel narzędziem `KcdMp.ExportTables` z plików
gry):**
- API obecne;
- katalog 5604/5604 GUID-ów przeglądarki z identycznymi klasami;
- `GivePlayerItem` dla niepołączonego pid zwraca `false`;
- HTTP `not_linked`, 413, 400;
- end-to-end C++ daje `Refused not_linked`;
- instalacja z pakietu zgodna z README.

**Recenzja:** 0 Critical, 2 Important (I-1 reguły kategorii przy `allow_unverified`, I-2 wynik
niepotwierdzony ogłaszany jako „added”), 8 Minor. Wszystko naprawione; ponowna recenzja zatwierdziła.

**Testy:** 323 natywne, 36 + 71 Lua, `check_distribution: OK`.

**Uwaga operacyjna:** `rm -rf build` przy działającym loaderze użytkownika usunął stare pliki
z `build\`. Nowe EXE, DLL i pakiet skopiowano z powrotem do `build\`.

SHA256 (runda 1):
```
KCD2Trainer-V2.exe: 6f2d13557f7550aab67e7b7477c6fc6a9fba2d3d00272560df92f52fa3d218ed
KCD2Trainer-V2.dll: 2a36e612a011e1c6865f51b3ab5a22fb0e5706be4f0bdf351c1222c621f762f0
kcdmp-companion-kt_vitals-2.0.0.zip: a3c7981b25456ba6896ac8f16f3a0b2cd9317f9a1124a233d0ac799f4369474b
```

## 2026-12-22 — Stage 5 (runda 2): okno Item Giver, partie, konfiguracja operatora

**Zaimplementowane:**
- okno „Item Giver”; Add Multiple (kolejka, raport, „Cancel remaining”); Repeat Last Grant;
- `items/item_grant_form`; stan `NotDelivered`; dokładny przyrost jako warunek potwierdzenia;
- companion 2.1.0 / kt_grant 1.1.0: `kt_settings.lua`, wygasanie linków, `/kt_unlink`, README
  z instalacją 0.54.x i rollbackiem, test Jaspis ×5.

**Jaspis z danych gry:** `bsmt_jaspis`, `e0db7ff2-cde0-455f-9af8-ce4f39055196`, CraftingMaterial,
waga 0,55.

**Recenzja:** 1 Critical (odmowa po zgubionej odpowiedzi czytana jako „nic nie dodano”), 4 Important,
6 Minor. Naprawione, ponowna recenzja zatwierdziła; 3 nowe Minor też naprawione.

**Weryfikacja:**
- czysty build w `build-stage5-final`: 343 testy natywne, 36 + 100 Lua (mock API),
  `check_distribution: OK`;
- prawdziwy `KcdMp.Server` 0.52 (bez gracza): finalny pakiet się ładuje, `grants ON`, usługa C++
  dostaje `Refused not_linked`.

**Nie sprawdzone:** serwer 0.54.x, prawdziwy gracz, Jaspis ×5 w grze, nowe okno w grze.

SHA256 (runda 2):
```
KCD2Trainer-V2.exe: 4cdd96b2d85f2d3144581cf4c1c198acd996b775b616761b401466022e18261d
KCD2Trainer-V2.dll: db3b8284e36bb6333d984f30c757471966a4df60f164062fef9269dd7e36f9e4
kcdmp-companion-kt_vitals-2.1.0.zip: 5644b15cb38fb2c5aa8581afdfd51a9999c81cb6018ac452611e58acddb1883f
```

## 2026-12-22 — Add to Inventory w Single Player

- `engine/sp_item_grant.*`, przycisk „ADD TO INVENTORY” w szczegółach przedmiotu, wpis `items.sp_grant`.
- Recenzja: 0 Critical, 2 Important (podwójne utworzenie po wyjątku lub reentrancji, ukryte ustawienia
  jakości) i 8 Minor. Naprawione poza jednym: przycisk w MP celowo nie pyta o potwierdzenie.
- Testy na atrapie kanału i mocku API Lua. **W grze nie uruchomione.**

## 2026-12-22 — Funkcje gracza (partia 1-3 z planu Stage 2B)

- Port z V1 `10_player.lua`; różnice: martwa postać nie jest leczona, akcje odczytują wynik.
- Buff nieśmiertelności `44e1ccc9-...` potwierdzony w `buff.xml` (nietrwały); nakładany ponownie po wczytaniu.
- Testy na atrapach. **W grze nie uruchomione.**

## 2026-12-22 — Standalone Item Giver (`KCD2Trainer-V2-ItemGiver.exe`)

- **Cel:** samodzielny program konsolowy dodający przedmioty do KCD2:MP bez wstrzykiwania DLL.
- **Nowe pliki:** `src/tools/item_giver_main.cpp` (~300 linii), target CMake `KCD2TrainerV2ItemGiver`.
- **Architektura:** reużycie `kt_v2_portable` (ItemRepository, ServerGrantAdapter,
  MultiplayerItemGrantService, WinHttpClient, ItemSearchIndex) — zero duplikacji logiki.
- **Naprawione pre-existing problemy w niezacommitowanym kodzie:**
  - `src/net/json.cpp`: zniekształcone sekwencje ucieczki (`\\`, `\n`, `\u00`).
  - `tests/native/test_item_grant_form.cpp`: GCC 16.2.0 aggregate init z `std::optional<int>`;
    `ItemPreset`/`PresetItem` bez kwalifikatora `kt::`.
  - `tests/native/test_mp_item_grant.cpp`: `GrantCapabilities{}` zamiast `int` w `validate_grant_request`.
  - `tests/native/test_sp_item_grant.cpp`: tekst wyników przetłumaczony na PL (`Dodano` zamiast
    `Added`); quality clamp w SP zamiast odrzucenia (3 granted, nie 2).
- **Zależności exe:** `KERNEL32`, `WINHTTP`, `bcrypt`, UCRT API sets — zero MinGW runtime.
- **Wyniki:** 369 testów natywnych, 0 awarii; `check_distribution: OK`.
- **W grze/na serwerze nie uruchomione.**

## 2026-12-22 — Naprawa dodawania przedmiotów (MP i SP) i ekran przedmiotów w stylu BSP

- **Przyczyna:** wersja robocza uznawała każdą sesję za SP, więc w KCD:MP szła przez zablokowany `kt_out`
  (5478 × `no_channel`). Szczegóły: `KNOWN_ISSUES.md`, „Regresja blokad MP”.
- **Dodawanie w MP:** wrócił `kt_grant`; własny wątek i klient HTTP (nieodpowiadający status serwera
  wstrzymywał dodawanie o sekundy); usunięte wyścigi przy anulowaniu i zmianie adresu companiona.
- **Dodawanie w SP:** zliczanie przez `GetCountOfClass`, jak w `Scripts/Utils/ItemUtils.lua` gry (liczy
  sztuki: `CheckMoneyAmount` porównuje je z kwotą), tabela ekwipunku jako zapas; seria przerywana, gdy
  odmowa dotyczy całej sesji.
- **Lua po przejściu SP → MP:** `PlayerStatePoller` też sprawdza sesję (znalezisko recenzji, Critical).
- **Ekran przedmiotów:** D12. Ikony BC7 także z mipmapami: 3741 z 3755.
- **Recenzja niezależna:** 1 Critical i 5 Low; druga runda bez nowych błędów, 3 Low sprzed zmian.
  Zostają: brak bariery wyjątków na ścieżce Present, brak obsługi nieudanego startu wątku dodawania
  (jest tylko w logu). Ostatnie poprawki (wyścigi w `mp_item_grant.cpp`) nie były recenzowane.
- **Wyniki:** czysty build `build-final`, 379 testów natywnych, Lua 36 + 100 + 14 + 9,
  `check_distribution: OK`. Kliknięcia w prawdziwym DLL (okno testowe D3D12, atrapa `kt_grant`): dodano 1 i 2
  szt., odmowa pokazana. **W grze nie uruchomione.**
- **Awarie gry z 22.12:** `bspkcd2.dll+0x16438d` (BSP). Ten sam rejon padał też bez V2.
- **Uwaga:** okno testowe raz nadpisało prawdziwy `trainer.log` (`timeout` z MSYS2 gubi `KT_APPDATA`).

SHA256:
```
KCD2Trainer-V2.exe: c6ec0b0ebc65283190bd6f4743745249149cceea464e86a07dde5443831446fc
KCD2Trainer-V2.dll: a64497fbd77dbb736bd4799b7f09c7cf888f920a9faf97454db0735a9d5bef0c
KCD2Trainer-V2-ItemGiver.exe: c175b0290ab24821f654588f9cd4ce2bcde51c1a220d2d494edd2e03675a63b7
```

## 2026-12-23 — Funkcje i okno według zrzutów BSP, ekwipunek w KCD:MP

- **Zakres:** D13; stan w `PROJECT_STATE.md`, braki w `KNOWN_ISSUES.md`. Companion `kt_vitals` 2.2.0.
- **Recenzja niezależna:** 0 Critical, 1 Important (klawisz menu, którym nie da się go otworzyć), 1 Minor
  (wyładowanie bez wczytanej postaci zostawiało zmienione wartości gry). Oba naprawione testem najpierw,
  poprawki sprawdzone ponownie.
- **Wyniki:** czysty build `build-final`, 413 testów natywnych, Lua 52 + 100 + 14 + 9 + 50 + 57,
  `check_distribution: OK`. Okno testowe D3D12: strony, zapis profilu, celownik, wyładowanie,
  ekwipunek MP z atrapą companiona. **W grze nie uruchomione.**

SHA256:
```
KCD2Trainer-V2.exe: 0c60d0feae08155815c601f1dd086fac4ccbbb4686ade5860b0fef8c9331c2c9
KCD2Trainer-V2.dll: 1fe2fe3141c0e5eb146a5f74eacbb6fde5cec35e44cef4c527555c69124cc046
KCD2Trainer-V2-ItemGiver.exe: a03117db6008b20a127b8b5c81f1fa04185b35a797dd545c21f0b656dc488ec4
```

## 2026-12-23 — KCD:MP bez companiona: dodawanie nie udaje, że coś wysłało

- **Zgłoszenie z gry:** serwer „Ashes of the Crown” (0.54.0), dodawanie kończyło się `unknown [timeout]`.
- **Przyczyna po stronie serwera:** TCP 27880 nie odbiera (`SYN_SENT`); bez `kt_vitals` nie ma czego pytać.
- **Błąd V2:** usługa przyjmowała prośbę mimo braku odpowiedzi companiona, a 12002 przy łączeniu
  traktowała jak „mogło zostać dodane”. Teraz `HttpResponse::not_sent` (callback WinHTTP), wyłączone
  dodawanie z przyczyną, samoczynny powrót po odpowiedzi companiona.
- **Recenzja niezależna:** 0 Critical, 0 Important, 2 Minor (naprawione i sprawdzone ponownie).
- **Wyniki:** czysty build `build-release`, 418 testów natywnych, Lua 52 + 100 + 14 + 9 + 50 + 57,
  `check_distribution: OK`. DLL w oknie testowym z prawdziwym `KcdMp.Server` 0.52.0: z companionem
  (status, zasady, odmowa `not_linked`) i bez niego. **Nie sprawdzone:** połączony gracz i nadanie
  przedmiotu na żywym serwerze, serwer 0.54.x, nowy DLL w grze.

SHA256:
```
KCD2Trainer-V2.exe: ecd7b8ba0a5c92ac04b9d0bc0538559bd9bf7c741989a22c1f354f8d87b6d0dc
KCD2Trainer-V2.dll: 1b7a3714e07dacfed7706a84904e9e5a0e4907f0095439f578f4f88c1ccda259
KCD2Trainer-V2-ItemGiver.exe: c52dabb169c4454863824473dc233aba09f2300daa88af68b72a52d0dbf1c293
```

## 2026-12-23 — Audyt (Claude + Codex), bariery wyjątków, przygotowanie pętli Ralph

- **Gałąź:** `ralph/kcd2trainer-v2`; wcześniejsza niezacommitowana praca zapisana jako `72fa0db`.
- **Audyt Codex** (tylko odczyt): 0 Critical; 4 Important (kod linku po zwykłym HTTP; unload z trwającymi wątkami;
  późne wstrzyknięcie bez overlaya; brak rozszerzalnego systemu gamemode); Minor m.in. brak bariery wyjątków,
  `check_distribution` bez ItemGiver, `ResizeBuffers1`.
- **Naprawione** (`674b882`): bariera wyjątków `core/guard.hpp` na callbackach DXGI, wątku init i wątkach MP;
  `check_distribution` obejmuje ItemGiver; test e2e na żywo szukał angielskiego tekstu.
- **Wyniki:** czysty build, 420 testów natywnych, Lua 52+100+14+9+50+57, `check_distribution: OK`. Prawdziwy
  `KcdMp.Server` 0.52.0 z companionem 2.2.0: załadowany, `http_status` z `protocol 128`, odmowy `not_linked`,
  testy na żywo przeszły (przed poprawką barier; sam test e2e poprawiony w tym samym przebiegu).
- **Gra:** ostatnia sesja użytkownika (01:21, DLL z `build-final`, przed `72fa0db`): DLL i renderer `Active`,
  attach po ok. 7 s, `mp: session ok`, companion nie odpowiada (12002), 0 udanych dodań przedmiotów.
- **Nie sprawdzone w grze:** `72fa0db`, `674b882`.
- **Przegląd Codex `674b882`:** 4×P2. Naprawione: wyjątek przy wysyłaniu lub zapisie historii zapętlał albo
  blokował serię nadań; wyjątek przy `ResizeBuffers` wyłącza teraz rysowanie. Dwie otwarte w `KNOWN_ISSUES.md`.
  424 testy natywne (w tym na żywo z serwerem 0.52.0), Lua, `check_distribution: OK`.

SHA256 (czysty build po `cd7ac14`, nie uruchomiony w grze):
```
KCD2Trainer-V2.exe: 7eed76bedc71bdf871d03023bb6c9ff785f01993c032da79d870b0086db3e9fc
KCD2Trainer-V2.dll: e2de828d14666ccf92182fe09612c4586666b06da304398c1d8c0b2dd16b9488
KCD2Trainer-V2-ItemGiver.exe: c8552526f0c82b7a2228f2dcc1398a871512b9b83f61a9cd07ce009c409d0ad4
```

## 2026-12-23 — Runda implementacji: dynamiczne wykrycie MP i późne wstrzyknięcie

- **Test na prawdziwej DLL bez gry:** `scripts/dll_smoke.sh` ładuje zbudowaną DLL do atrapy z D3D12
  (`tests/integration/trainer_host.cpp`), logi w katalogu buildu (`KT_APPDATA`). Przed poprawkami: `late` i
  `late_mp` FAIL.
- **Dynamiczne wykrycie KCD:MP:** `KcdMp_client.dll` załadowany po starcie przełącza SP → MP (raz, bez powrotu):
  funkcje SP wyłączone z powodem, start pollera, nadawania i panelu MP. Sprawdza wątek init co 1 s (także w trakcie
  ponawiania attach).
- **Późne wstrzyknięcie:** piąty hook `ID3D12CommandQueue::ExecuteCommandLists`; dla swap chaina sprzed hooków
  wybierana jest ta kolejka DIRECT, której wskaźnik jest w obiekcie swap chaina (żadna lub dwie = brak).
- **Wyniki:** 429 testów natywnych, smoke `early`/`late`/`late_mp` PASS. **Nie sprawdzone w grze** (gra może mieć
  opakowany swap chain, np. przez Streamline/nakładki).

## 2026-12-23 — Companion i item grant przez prawdziwy transport

- **Narzędzie:** `scripts/live_companion.sh <build> <server/windows>` — kopia serwera 0.52.0, prawdziwe
  `kt_vitals`/`kt_grant`, `tests/integration/live_gamemode.lua` z jednym **wirtualnym graczem** (funkcje gracza i
  rekordy ekwipunku zastąpione; serwer, Lua, gniazdo .NET, JSON, WinHTTP prawdziwe). `[master] url = ""`,
  nasłuch `127.0.0.1`.
- **Wynik:** 430 testów, 0 błędów. Linkowanie, vitals, `capabilities`, `POST /kt/v1/grant` działają: `granted`,
  rekordy serwera 0 → 2. Nadanie przyjęte, lecz nie zapisane → `granted_unconfirmed` („NIE potwierdzono”).
- **Niepotwierdzone:** `/kt_link` wpisane przez gracza, przedmiot w ekwipunku w grze (brak klienta 0.52).
- **kt_vitals 2.2.1:** czytelny błąd przy zajętym porcie (test Lua RED → GREEN).

## 2026-12-23 — Recovery i ResizeBuffers1

- **Kopia recovery** `%LOCALAPPDATA%\Temp\KCD2Trainer-V2-recovery-20261223` (04:01): `unstaged.patch` nakłada się czysto,
  14/14 plików zgodnych z zapisanymi hashami; treść każdego jest w commitach (9 różni się tylko CRLF).
- **ResizeBuffers1:** przy aktywnym overlayu zwracał `DXGI_ERROR_INVALID_CALL` (atrapa, `--resize1`, RED). Dodany
  hook slot 39 (`IDXGISwapChain3`); smoke `resize`/`resize1` PASS. Kolejka przekazana nowa w `ppPresentQueue` nie jest
  śledzona. Nie sprawdzone w grze.

## 2026-12-23 — Przegląd Codex priorytetów 1–2 i poprawki

- **FreeLibrary w trakcie działania:** atrapa (`--unload`) padała z naruszeniem pamięci. DLL przypina się teraz w
  pamięci (`GET_MODULE_HANDLE_EX_FLAG_PIN`); wyładowanie to klawisz paniki (zdejmuje hooki, moduł zostaje). Zamyka
  też uwagi o cudzym hooku na `ExecuteCommandLists` i wątku init.
- **Kolejka z pamięci swap chaina:** dodany warunek tego samego urządzenia D3D12. Zostaje ryzyko: skan 4 KB nie zna
  granic obiektu, więc przy kilku kolejkach DIRECT na jednym urządzeniu może wskazać złą.
- **SP → MP:** przełączniki gracza gaszone, main tick przestaje wołać kod SP.
- **Menu:** po wyłączeniu rysowania zamyka się na stałe i nie przechwytuje wejścia.

## 2026-12-23 — Druga i trzecia runda przeglądu Codex

- **Menu (P1):** INSERT w trakcie `disable()` mógł zostawić niewidzialne menu otwarte (test wyścigu RED 3/3).
- **`ResizeBuffers1` z nową kolejką (P2 wg Codex):** w atrapie urządzenie D3D12 zostało utracone (`0x887a0005`), bo
  overlay rysował na starej kolejce. Renderer przechodzi na nową; różne kolejki na bufor = overlay wyłącza się tylko
  dla własnego swap chaina.
- **SP → MP (P2, potem P1):** przełączenie czeka, aż trwający tick SP się skończy (`core/tick_gate.hpp`), bez limitu,
  który pozwalał iść dalej; unload przerywa czekanie.
- Test renderera dla różnych kolejek dodano przed poprawką, ale nie uruchomiono go w stanie RED (błąd kompilacji
  testu `drain`).

## 2026-12-23 — Finalna weryfikacja rundy (`b0f53d7`)

- Przypadki brzegowe dwóch swap chainów z kolejkami na bufor poprawione (testy RED → GREEN); ostatni przegląd
  Codex: brak uwag.
- Czysty build Release: 443 testy natywne, Lua 54+100+14+9+50+57, `check_distribution`, smoke prawdziwej DLL w
  atrapie, test na serwerze 0.52.0 z graczem wirtualnym. Wszystko przeszło. **Nic nie sprawdzono w prawdziwej grze.**
- `build-ralph/`:
```
KCD2Trainer-V2.exe: 2e281773eb91b5c9bdb28325da1846f0d77df556832aed2276c3d286b4e597ee
KCD2Trainer-V2.dll: 2d0216e55af9207ac0371e5d74ed6ff65bcc440451ed573abfba44d48be5162b
KCD2Trainer-V2-ItemGiver.exe: fc66e6c547f425b1ccc59cf9655eb051a492326d41bec36a3989175fd3e52926
```

## 2026-12-23 — Reset architektury, iteracja 1: warstwy A–E, kontrakty, test warstw

- Nowy `docs/ARCHITECTURE.md`: warstwy, inwentarz (natywne / Lua / `kt_out` / companion / UI samo), lista tego,
  co jeszcze jest źle rozdzielone.
- `src/contracts/` (warstwa A): `data_source`, `multiplayer_state`, `companion_config`, `esp` (`IEspSource`),
  `game_actions`, `geometry`. `data/data_source.hpp` podzielony na kontrakt i dwóch dostawców
  (`engine/sp_data_source.hpp`, `data/mp_data_source.hpp`). UI zna `IMultiplayerSource`/`IEspSource`, nie
  `MultiplayerDataSource`/`EspScanner`. `net/json` → `core/json`. Zachowanie bez zmian; testów nadal 443.
- `scripts/check_layers.sh` w `test.sh`: include tylko w dół; 15 znanych wyjątków w `scripts/layer_exceptions.txt`
  (limit w skrypcie, lista tylko maleje).
- `test.sh --no-smoke`: `KT_NO_SMOKE=1` nie dotarło do skryptu i smoke **uruchomił się** przy działającej grze
  (własny host `trainer_host.exe`; do gry nic nie wstrzyknięto, gra działa dalej). Powtórka z `--no-smoke`: smoke
  pominięty.
- Wynik (`build-reset/`, `--no-smoke`): check_layers OK, 443/443, Lua OK, `check_distribution: OK`.
- Przegląd Codex: P2 „UI nadal dołącza nagłówki MP” — znana pozostałość (ARCHITECTURE.md, pkt 1–2); P2 „lista
  wyjątków może rosnąć” — poprawione limitem.

## 2026-12-23 — Reset architektury, iteracja 2: kontrakt nadań, licznik ESP, macierz = rejestr

- `contracts/item_grant.{hpp,cpp}` (A): typy nadań, `IItemGrantService`, walidacja i opisy wyników przeniesione z
  `data/mp_item_grant` (E); zachowanie bez zmian. `mp_panel_model` zna `contracts/multiplayer_state`, nie
  `mp_poller`. Wyjątki warstw 15 → 9 (limit w `check_layers.sh` obniżony do 10).
- ESP: `esp_status_text` — liczba obiektów od gry i narysowanych albo powód (brak dostawcy, KCD:MP, brak odczytu
  kamery, lista niegotowa, 0 w zasięgu); w lewym górnym rogu ekranu i na stronie ESP. Znacznik, który nic by nie
  narysował (wszystkie style wyłączone), nie jest liczony jako „na ekranie” (Codex P2, test RED → GREEN).
- Rejestr: `overlay.esp` profil SP (D7). Test `feature_matrix_matches_the_registry` (id, kategoria, profil,
  status) wykrył uszkodzony wiersz `sword.combat_stamina` i profil ESP (RED) — macierz poprawiona.
- Testy 443 → 446. Gra działała: `--no-smoke`, smoke pominięty.
- Przegląd Codex: 0×P1; 2×P2 (liczenie narysowanych, kategoria w teście macierzy), 2×P3 (tekst o kamerze,
  nieaktualne opisy) — wszystkie poprawione; poprawki nie przeszły drugiego przeglądu.

## 2026-12-23 — Reset architektury, iteracja 3: companion bez `/kt_link` (D14)

- kt_vitals 2.3.0: nieznany kod `X-KT-Link` wiązany z jedynym połączonym graczem, którego `GetPlayerIP` jest
  adresem żądania (`GetPlayers`). Odmowy `no_player_at_address`, `ambiguous_address`, `linked_elsewhere`.
  Link odpowiada tylko z adresu, z którego powstał (link z `/kt_link`: przypięty przy pierwszym użyciu).
- Trener: `contracts/companion_link` (A) — opisy odmów po polsku, bez komend czatu. UI nie pokazuje kodu ani
  komendy (`PanelLine::Kind::LinkCode`, `draw_link_command`, `GameActionsView::needs_link`/`link_code`,
  `GrantServiceView::link_code` usunięte). Item Giver nie każe wpisywać `/kt_link`.
- Przegląd Codex, runda 1: **P1** adres IP to nie tożsamość (urządzenie z tej samej sieci; ponowne wiązanie
  kodu po rozłączeniu/TTL), P2 `/kt_link` zdejmował przypięcie adresu, P2 pusty uid. Poprawki (testy Lua RED →
  GREEN): kod raz powiązany należy do gracza na zawsze; `/kt_link` nie przyjmuje takiego kodu; **powiązanie po
  adresie jest tylko do odczytu** — kt_grant 1.2.0 odmawia (`address_link_read_only`), bo nadanie zmienia
  postać. Skutek: dodawanie przedmiotów w KCD:MP z trenera jest niedostępne z powodem. Pusty uid bez zmian.
- Runda 2: 0×P1; P2 link `/kt_link` działał z każdego adresu → przypięcie przy pierwszym użyciu; P3 pamięć
  powiązań ginęła przy `/reload` → `KT_VITALS_BOUND`. Poprawki rundy 2 nie przeszły trzeciego przeglądu.
- Testy natywne pisane przed kodem, ale pierwszej wersji nie uruchomiono w stanie RED (kod zmieniony w tym samym
  kroku); test `address_link_read_only`: RED (2 błędy) → GREEN. Testy 446 → 449; Lua kt_vitals 57 → 90,
  kt_grant 100 → 103.
- `build-reset/`, `--no-smoke` (gra działała, smoke pominięty): wszystko przeszło, `check_distribution: OK`.
  Serwer 0.52.0 (`live_companion.sh`): prawdziwy companion odmawia `no_player_at_address` (API
  `GetPlayers`/`GetPlayerIP` działa); nadanie przez link `/kt_link` gracza wirtualnego: `Dodano 2×` (0 → 2).
  **Powiązania po adresie z prawdziwym graczem nie sprawdzono.**

## 2026-12-24 — Reset architektury, iteracja 4: katalog w A, target na warstwę, dostępność stron menu

- Katalog przedmiotów: czyste typy (`item_xml`, `item_model`, `item_database`, `item_search`,
  `item_details`, `item_templates`) → `src/catalog` (A); nowy `IItemCatalog` (`LoadedItems`, `RepoStatus`,
  `IconAtlas`), który implementuje `ItemRepository` (C). Modele widoku przeglądarki → `src/render` (B).
  Wyjątki warstw 9 → 0 (limit 0). Zachowanie bez zmian (`6fe2700`).
- CMake: `kt_v2_portable` → `kt_core` (A), `kt_ui_model` (B), `kt_providers` (C), `kt_lua` (D), `kt_mp`
  (E), `kt_app` (Z); `kt_v2_render` linkuje tylko A, B, ImGui i D3D12/DXGI. `scripts/check_targets.sh`
  (w `test.sh`) czyta graf z `cmake --graphviz`; próba `kt_ui_model → kt_mp`: RED (rc=1), po cofnięciu GREEN.
- `render/menu_model`: lista stron przeniesiona z `main_window.cpp`, `page_availability()` — każda strona
  działa albo ma niepusty powód; okno rysuje go na górze strony (ESP: „…niedostępne… Celownik działa.”).
  Testy `test_menu_model.cpp` (6) z atrapami dostawców, w tym milczące `kt_out` (wynik ≠ „zrobione”).
  Testy pisane razem z kodem (bez stanu RED); zamiast tego mutacja: bez tekstu rezerwowego test pada 5×.
- Testy 449 → 455. Gra nie działała: pełny `test.sh --build-dir build-reset` ze smoke — check_layers OK
  (0 wyjątków), check_targets OK, 455/455, Lua OK, `check_distribution: OK`, `DLL SMOKE PASSED`.
- Przegląd Codex, zmiana 1: 1×P2 „`winhttp`/`bcrypt` nie występują w grafie” — odrzucone na dowodzie
  (wynik skryptu: `kt_mp -> bcrypt kt_core winhttp`; próba RED zgłosiła `kt_ui_model links winhttp`).
  Zmiana 2: P2 baner ESP obejmował celownik → osobny tekst; P3 test nie przechodził przez milczące
  `kt_out` → nowy test. Poprawki zmiany 2 nie przeszły drugiego przeglądu.

## 2026-12-24 — Reset architektury, iteracja 5: nadawanie przedmiotów dla zwykłych graczy (priorytet użytkownika)

- **Cel:** zwykły gracz dodaje przedmiot w KCD:MP bez `/kt_link` i bez rangi admina (D14 „Włącz”).
- `kt_grant` 1.3.0: `grant.allow_address_link` (brak = `false`); przy każdym nadaniu `core.players_at`
  sprawdza, że z adresu łączy się dokładnie jeden gracz (`ambiguous_address`, odmowa niezapamiętywana);
  `capabilities.grant.link`. Dostarczany `kt_settings.lua`: `enabled = true`, `who = "everyone"`,
  `allow_address_link = true`. Trener: `GrantCapabilities::link`, powód `ambiguous_address` po polsku,
  notka w panelu MP „postać ustalona po adresie IP”, tekst `address_link_read_only` wskazuje klucz.
- **Błąd znaleziony na prawdziwym serwerze 0.52.0:** pierwszy przebieg `live_companion.sh … address` dał
  `no_player_at_address`. Log diagnostyczny: `remote=127.0.0.1: 1752773402` — NLua `tostring(IPAddress)`
  dopisuje hash. Powiązanie po adresie z 2.3.0 nie mogło więc zadziałać nigdzie. kt_vitals 2.4.0:
  `Address:ToString()` + `normalize_address` (test Lua RED 2 → GREEN).
- TDD: Lua kt_grant RED 14 → GREEN (stary test „shipped defaults: grants off” zastąpiony testem domyślnych
  modułu, bo przeczył decyzji użytkownika); natywne RED 3 → GREEN. Testy 455 → 458; Lua kt_vitals 90 → 95,
  kt_grant 103 → 123.
- `live_companion.sh` ma tryb `address` (gracz wirtualny pod `127.0.0.1`, nie admin, bez `/kt_link`):
  `Dodano 3× Cuman shield – postać KtTester – potwierdzone (0 → 3)`; tryb `code` bez regresji (0 → 2,
  „NIE potwierdzono” dla niezapisanego).
- Gra nie działała (tylko `KcdMp_launcher.exe`): czysty build Release `build-reset/` + `test.sh` ze smoke —
  check_layers OK, check_targets OK, 458/458, Lua OK, `check_distribution: OK`, `DLL SMOKE PASSED`.
- Codex (zmiana): 0×P1, P2 README companiona przeczył dostarczanej konfiguracji → poprawione; P3 komentarz
  testu na żywo → zawężony. Ponowny przegląd `19092ac`: „no P1/P2”, 2×P3 (PROJECT_STATE, wersja w README)
  → poprawione.
- **Kryterium sukcesu użytkownika niespełnione:** brak prawdziwego gracza (klient 0.53/protokół 138, serwer
  128). Procedura: `MP_REAL_TEST_REPORT.md`, test 7. Raport rundy: `docs/RALPH_REPORT.md`.
- Codex całej rundy (`17d7005..19092ac`): 0×P1, 2×P2 (wyszukiwarka bez powodu niedostępności; domyślny
  tryb testu na żywo i stare procedury z `/kt_link`), 1×P3 — poprawione; ponowny przegląd: „no P1/P2”.
  Po poprawkach czysty build + `test.sh` ze smoke i `live_companion.sh` (domyślnie `address`) zielone.
  Spec: `status: blocked` (brak prawdziwego gracza).

## 2026-12-24 — Migracja do KCD:MP 0.54.0 / protocol 138, iteracja 1: audyt, gałąź, serwer 0.54.0

- **Stan zabezpieczony:** `git status` czysty (poza nieśledzonym `build-verify.log` użytkownika), HEAD `e75b931`,
  nowa gałąź `ralph/kcd2trainer-v2-054`; `ralph/kcd2trainer-v2` bez zmian (punkt odniesienia 0.52.0). Działał
  `KcdMp_launcher.exe` (PID użytkownika, nie ruszany) → `test.sh --no-smoke`, smoke pominięty.
- **Zainstalowany klient:** `client.log` — `KcdMp_client 0.53.0`, `protocol v138` (nie 0.54.0; nie aktualizowany).
- **Audyt:** changelog i dokumentacja `docs.kcd-mp.com` pobrane online (źródła i skróty SHA256 w D15). 0.52.x =
  protokół 128, 0.53.0 → 138, 0.54.0 = 138. API Lua serwera: 0 usuniętych, 42 dodane, 27 funkcji używanych
  przez companion bez zmian w opisie; `NLua.dll` identyczny; `server.toml` tylko dodatki.
- **Serwer 0.54.0** pobrany do `C:/Users/lukib/Downloads/kcdmp-server-054/` (zip `0d8dc558…`), rozpakowany do
  `srv/`; `live_companion.sh` kopiuje go do `build-054/live-server/`, oryginał nietknięty.
- **Build:** czysty Release `build-054/` z `e75b931`; `test.sh --build-dir build-054 --no-smoke`: check_layers OK,
  check_targets OK, **458/458**, Lua 95/123/14/9/50/57, `check_distribution: OK`.
- **Test na żywo na `KcdMp.Server 0.54.0 (protocol 138)`** (`live_companion.sh build-054 <srv> address|code`):
  `address` — `Dodano 3× Cuman shield – postać KtTester – potwierdzone … (0 → 3)`, bez `/kt_link`, gracz nie jest
  adminem; `code` — `Dodano 2×` (0 → 2), „NIE potwierdzono” dla nadania niezapisanego, `no_player_at_address`
  dla niepowiązanego adresu. Companion działa bez zmian kodu. To jest gracz wirtualny na serwerze — nie klient w grze.
- **Test kontraktu API 0.54.0** (`tests/lua/test_sdk_contract.lua`, migawka `tests/lua/sdk_api_054.txt`: 27
  sygnatur z `KcdMp.d.lua` 0.54.0, SHA256 w nagłówku): (1) każda nazwa API używana w źródłach companiona musi być
  w migawce, (2) migawka musi równać się oficjalnemu `KcdMp.d.lua`, gdy plik jest pod ręką (`KT_SDK_DEFS`,
  domyślnie `Downloads/kcdmp-054-docs/`). RED (brak migawki) → `--regenerate` → GREEN; mutacje: usunięcie
  `GivePlayerItem` z migawki → 2 błędy, `GetPlayerIP(pid, extra)` → 1 błąd. Podpięty w `test.sh`.
  Pełna regresja `build-054` (`--no-smoke`): 458 testów natywnych, Lua 95/123/144/14/9/50/57, `check_layers` i
  `check_targets` OK, `check_distribution: OK`.
- **Dalej (iteracje 2–5):** odczyt wersji `KcdMp_client.dll` do diagnostyki sesji; macierz funkcji i teksty
  0.52.0/128 → 0.54.0/138; procedura testu przez `KcdMp_launcher.exe`; przegląd Codex; raport końcowy.

## 2026-12-24 — Migracja do KCD:MP 0.54.0, iteracja 2: wersja klienta, pakiet testowy, procedura launchera

- **Odkrycie:** zainstalowany klient (`C:\Users\lukib\Desktop\KCD2MULTIPLAYER\`) jest już **0.54.0** (`FileVersion`,
  zmiana 2026-12-24 16:58, samoaktualizacja launchera); `client.log` jeszcze z 0.53.0. Działa tylko
  `KcdMp_launcher.exe` (PID użytkownika, nie ruszany) → `--no-smoke`. Wniosek w D16.
- **Git:** `git` z MSYS2 pokazuje fałszywe zmiany (8 plików) — używać `C:\Program Files\Git\cmd\git.exe`.
- **TDD 1 (`7fe82fe`, D16):** `file_version_from_resource` (parser `VS_FIXEDFILEINFO`, testy na syntetycznych buforach),
  `kcdmp_protocol_for_version` (tabela z changelogu 0.51–0.54), `ServerStatus.protocol` (prawdziwe ciało statusu
  0.54.0 jako fixture: `"version":"0.54.0","protocol":138`), `SessionInfo.client_version`, pola w
  `MultiplayerState`, linie panelu (klient, serwer, ostrzeżenie o różnych protokołach) i log sesji. Testy 458 → 470.
- **Codex `7fe82fe`:** 0×P1, 1×P2 — wersja klienta czytana tylko przy tworzeniu pollera; gdy `-KcdMp_connect` jest w
  wierszu poleceń, a `KcdMp_client.dll` mapuje się później, panel zostaje na „nie załadowany”. Poprawione:
  `MultiplayerPoller::set_client_probe` (ponawia co 5 s, dopóki wersja nieznana; `detect_session` w trenerze),
  2 testy (RED → GREEN). Testy 470 → 472.
- **Pakiet testowy 0.54.0:** `kcdmp-companion/kt_vitals/kt_freeroam.lua` (stock `freeroam` + 4 wywołania companiona,
  `freeroam.lua` nietknięty; `tests/lua/test_kt_freeroam.lua` 22 sprawdzenia, mutacja kolejności wywołań wykryta),
  `scripts/prepare_054_test_package.sh` (kopiuje trenera i serwer, `server.toml` z `[master] url = ""`, eksportuje
  tabele gry własnym `KcdMp.ExportTables.exe --game … --no-meshes`: 5604 klasy przedmiotów, `items.json` 14 MB;
  uruchamia kopię serwera na innych portach i sprawdza: wersja 0.54.0, protokół 138, tryb `freeroam`, companion
  nasłuchuje, `/kt/v1/capabilities` odpowiada, brak błędów Lua — wynik `headless check: OK`, tryb ze stockiem
  ładuje 29 callbacków). Pakiet w `build-054/pkg-054/` (poza Git).
- **Dokumenty:** `MP_REAL_TEST_REPORT.md` przepisany na 0.54.0 (stan wyjściowy, budowa pakietu, 8 kroków przez
  `KcdMp_launcher.exe` z dowodem w logu każdego, testy dodatkowe, granica pętli); `FEATURE_MATRIX.md`
  (`mp.session_info`, `mp.item_grant`), CHANGELOG/README companiona, `PROJECT_STATE.md`.
- **Pełna regresja `build-054` (`--no-smoke`):** `check_layers` OK, `check_targets` OK, 472 testy natywne, Lua
  95/123/22/144/14/9/50/57, `check_distribution: OK`.
- **Codex `f5a083a` — NIEPRZEJRZANE:** przegląd przerwany przez limit użycia Codex („usage limit … try again at Jan 14th,
  2027”, exit 1; log w `%TEMP%\cx\review-f5a.log`). Przed przerwaniem Codex sprawdzał twierdzenia procedury; jedno
  było błędne („admina daje `server.toml`” — w rzeczywistości `KCDMP_ADMINS`, dokumentacja 0.54.0) i poprawiłem je
  w `MP_REAL_TEST_REPORT.md`. Zmiana pozostaje nieprzejrzana niezależnie; ponowna próba w kolejnych iteracjach.
- **Dalej (iteracje 3–5):** przegląd Codex tej iteracji (poller, `kt_freeroam`, skrypt pakietu), jeśli limit minie; teksty 0.52.0/128 w
  pozostałych dokumentach (`KNOWN_ISSUES.md`, README companiona); czysty build Release z `rm -rf build-054` i SHA256;
  raport końcowy `RALPH_REPORT.md`; test w grze 0.54.0 wykonuje użytkownik wg `MP_REAL_TEST_REPORT.md`.

## 2026-12-25 — Scalenie kolejki zadań Ralph do gałęzi 0.54.0

- **Scalenie:** `2b63e48` wprowadza do `ralph/kcd2trainer-v2-054` kolejkę zadań właściciela (8 plików: `ralph`,
  `ralph.cmd`, `scripts/ralph.py`, `scripts/ralph-loop.sh`, `scripts/ralph-limited.sh`, `tests/ralph/test_ralph.py`,
  `.gitattributes`, `.gitignore`). Kod trenera, companiona i Game Mode bez zmian.
- **Polecenia:** `ralph task` (dodaj zadanie), `ralph tasks` (lista), `ralph status` (stan runnera i kolejki),
  `ralph pause` / `ralph resume` (wstrzymanie i wznowienie pobierania zadań), `ralph cancel <id>` (anulowanie zadania).
- **Runner:** `scripts/ralph-limited.sh`; zmienne: `RALPH_SPEC_ITERATIONS` (limit iteracji pętli specyfikacji,
  domyślnie 5), `RALPH_VERIFY` (testy runnera po zadaniu; domyślnie `./scripts/test.sh --build-dir build-task
  --no-smoke`, gdy istnieje `scripts/test.sh`), `RALPH_TASK_TIMEOUT` (limit czasu zadania, domyślnie 7200 s).
- **Testy po scaleniu:** 472 testy natywne, testy Lua, `check_layers`, `check_targets`, `check_distribution` i 20
  testów kolejki przeszły. **Smoke pominięty** (`--no-smoke`), bo działała gra.
- **Ograniczenia kolejki:** `KNOWN_ISSUES.md`, sekcja „Kolejka zadań Ralph” (Python z MSYS2, zmiany w pliku już
  brudnym, brak niezależnego przeglądu poprawek kolejki z powodu limitu Codex).

## 2026-12-25 — Zadanie 5 kolejki: dodawanie przedmiotów na serwerach MP (D18)

- **Stan zastany:** nadawanie przedmiotów w MP już działa na własnym serwerze 0.54.0 (`kt_grant` 1.3.0, zwykły gracz,
  powiązanie po adresie IP, potwierdzenie z ekwipunku; iteracje 1–5 poprzedniej rundy). Zadanie nie wskazywało luki, więc
  zakres = granica specyfikacji: autoryzowane API, serwer z `kt_grant` włączonym przez operatora.
- **Sprawdzone w dokumentacji 0.54.0 (nie wymyślone):** `KcdMp.d.lua` (sekcja „Items and inventory”) i
  `KcdMp-client.d.lua` (`GetInventory`): przedmioty daje wyłącznie serwer (`GivePlayerItem`, `SetPlayerInventory`),
  „the server keeps the books”, przy `[audit] mode = "enforce"` przedmiot bez zapisu w księgach jest zabierany z gry
  gracza. Klient nie ma wywołania dodającego przedmiot. Stąd: na serwerze bez `kt_grant` operatora funkcja jest
  „niedostępna z udokumentowanego powodu” (D18); nie dodano żadnego obejścia.
- **Zmiana w kodzie (TDD, RED→GREEN):** `grant_needs_operator_text()` w `src/contracts/item_grant.*`, dopisane do
  powodu niedostępności, gdy companion nie odpowiada (`src/data/mp_item_grant.cpp`), i do odmowy `no_grant_module`
  (`describe_grant_result`). Nowy test `grant_on_a_server_without_the_companion_names_the_operator_as_the_only_way`;
  testy natywne: 473 (było 472), 0 błędów.
- **Dokumenty:** D18, `FEATURE_MATRIX.md` (`mp.item_grant`), `KNOWN_ISSUES.md`, `PROJECT_STATE.md`,
  `MP_REAL_TEST_REPORT.md` (test I). Test w grze z prawdziwym klientem 0.54.0: nie wykonany.

## 2026-12-25 — Zadanie 6 kolejki: bezpieczne usuwanie zadań z historii kolejki Ralph

- **Polecenia (`scripts/ralph.py`):** `ralph delete <id> [-y]` i `ralph clear-failed [-y]`. Usuwają wyłącznie wpis w
  `queue.json`, i tylko dla zadań `wykonane` / `błąd`; zadanie w toku nigdy (także z `--yes`), oczekujące i
  anulowane są odrzucane (oczekujące: podpowiedź `ralph cancel`). Raporty (`reports/`), logi testów i polecenia
  (`tasks/`) zostają na dysku, Git nie jest wywoływany, `next_id` się nie cofa (identyfikator nie wróci do obiegu).
- **Potwierdzenie:** pytanie `[t/N]`; odpowiedź `t`/`tak`/`y`/`yes`, w innym razie (także brak wejścia) odmowa z kodem 1.
- **Atomowość:** blokada kolejki nie jest trzymana podczas pytania; po potwierdzeniu stan sprawdzany jest ponownie pod
  blokadą, a `clear-failed` usuwa tylko zadania, które pokazał właścicielowi. Zapis tym samym mechanizmem co reszta
  kolejki (plik tymczasowy, `fsync`, `os.replace`).
- **Testy (TDD, RED→GREEN):** 15 nowych w klasie `Delete` (`tests/ralph/test_ralph.py`): potwierdzenie i `--yes`,
  odmowy (brak odpowiedzi, `n`, zadanie w toku/oczekujące/anulowane, nieznany id), nietknięte dane innych zadań i
  pliki na dysku, `next_id`, równoległe usuwanie i dodawanie, ponowne sprawdzenie stanu po pytaniu (w procesie),
  nieudany zapis zostawia `queue.json` bez zmian. Dwie mutacje kontrolne (usuwanie zadania w toku; `clear-failed` bez
  zbioru pokazanego właścicielowi) łamały testy, po przywróceniu kodu testy przechodzą. Cały plik: 35 testów OK.
- **Izolacja testów:** `Base.setUp` nie dziedziczy już zmiennych `RALPH_*` z powłoki. W sesji runnera
  `RALPH_SPEC_ITERATIONS=0` przenikało do testu `test_tasks_come_before_spec_iterations_which_stay_capped` i go łamało
  (padał także na HEAD bez zmian); poza sesją runnera test przechodził.
- **Dokumentacja CLI:** nowy `docs/RALPH_CLI.md` (wszystkie polecenia, stany, gdzie leży stan kolejki, zasady
  usuwania); opisy `--help` w `scripts/ralph.py`.
- **Poza zakresem:** kod trenera, companiona i Game Mode bez zmian, więc build Release i testy natywne nie dotyczą tej
  zmiany; nie były uruchamiane w tym zadaniu.

## 2026-12-25 — Zadanie 8 kolejki: „Dodawanie przedmiotów na serwerach MP” (duplikat zadania 5)

- **Stan zastany:** tekst zlecenia jest identyczny z zadaniem 5 (zamknięte w `4768e45`, D18) i nie wskazuje nowej luki,
  więc nie powtarzałem wykonanej pracy ani nie zmieniałem kodu. Zakres bez zmian: dokumentowane, autoryzowane API i
  serwer z `kt_grant` włączonym przez operatora; dla serwerów, na których użytkownik nie jest operatorem — „niedostępna
  z udokumentowanego powodu” (D18), bez obejścia.
- **Ponowna weryfikacja na HEAD (`build-054`, nic nie było uruchomione: ani gra, ani launcher):**
  - `./scripts/live_companion.sh build-054 <serwer 0.54.0> address`: prawdziwy `KcdMp.Server 0.54.0`, kt_grant 1.3.0,
    gracz-atrapa bez `/kt_link` i bez admina: „Dodano 3× Cuman shield … (0 → 3), postać KtTester”; 473 testy, 0 błędów.
    To dowodzi transportu i logiki companiona na serwerze 0.54.0, nie prawdziwego `GivePlayerItem` ani klienta w grze.
  - `./scripts/test.sh --build-dir build-054` (ze smoke): 473 testy natywne, testy Lua (w tym kontrakt SDK: 144
    sygnatury z `KcdMp.d.lua` 0.54.0), `check_distribution: OK`, `DLL SMOKE PASSED`, `ALL TEST SUITES PASSED`;
    `check_layers: OK`, `check_targets: OK`.
- **Jedyna zmiana (dokumentacja):** w `PROJECT_STATE.md` opis standalone Item Giver był nieaktualny względem kodu
  (`src/tools/item_giver_main.cpp`): podawał wymóg kodu `/kt_link`, port 5580 i komendę `link <kod>`. Kod od D14 sam
  losuje kod, polegając na powiązaniu po adresie IP; domyślny port to 27880; `link` tylko pokazuje kod. Poprawione.
- **Nie sprawdzone:** nadanie prawdziwemu graczowi z klientem 0.54.0 w grze (`MP_REAL_TEST_REPORT.md`, test 7 i I).
  Przegląd Codex: nie dotyczy (zmiana tylko w dokumentach; limit Codex do 2027-01-14, D17).

## 2026-12-25 — Zadanie 11 kolejki: zarządzanie zakończonymi zadaniami (duplikat zadania 6)

- **Stan zastany:** wszystkie osiem punktów zlecenia było już zrealizowane w `aed7574` (zadanie 6): `ralph delete <id>`,
  `ralph clear-failed`, zakaz usuwania zadania w toku, raporty zostają, zapis atomowy, potwierdzenie, 15 testów
  `Delete`, `docs/RALPH_CLI.md`. Sprawdziłem każdy punkt względem kodu i testów; nie powtarzałem implementacji.
- **Luki znalezione i zamknięte (jedyne zmiany):**
  - *Testy integracyjne (pkt 3, 4, 7):* wszystkie testy zakazu usuwania „w toku” ustawiały status ręcznie w
    `queue.json`. Dodane w klasie `Runner` (prawdziwa pętla z atrapą `claude`): (1) `delete` i `clear-failed` nie ruszają
    zadania, które runner właśnie wykonuje, a runner kończy je normalnie; (2) raporty zadań zakończonych przez runner
    (jedno `błąd`, jedno `wykonane`) przeżywają `clear-failed` i `delete`, a identyfikator nie wraca do obiegu.
  - *Dokumentacja CLI (pkt 8):* `ralph --help` nie opisywało `cancel`, a `id` w `delete`/`cancel` nie miało opisu
    (`scripts/ralph.py`: tylko teksty pomocy). Nowy test `test_help_describes_every_command_of_the_owner` (RED na
    brakującym opisie `cancel`, potem GREEN). `docs/RALPH_CLI.md`: sekcje „Pomoc w terminalu” i „Testy” (trzy poziomy).
- **Kontrola testów:** dwie mutacje na kopii poza repozytorium (runner pracuje na prawdziwym `ralph.py`): `DELETABLE` z
  `running` oraz `delete` kasujący raport. Każda łamie po jednym starym i jednym nowym teście integracyjnym.
- **Wyniki:** `python -m unittest tests.ralph.test_ralph` 38 OK (było 35); `./scripts/test.sh --build-dir build-task`
  ze smoke (nic nie było uruchomione: gra, launcher, serwer): 473 testy natywne, testy Lua i kontrakt SDK 0 błędów,
  `check_distribution: OK`, `DLL SMOKE PASSED`; `check_layers: OK`, `check_targets: OK`.
- **Nie sprawdzone / poza zakresem:** kod trenera, companiona i Game Mode bez zmian. Zmiana w `ralph.py` ogranicza się do
  tekstów pomocy. Niezależny przegląd Codex: nie wykonany (limit Codex do 2027-01-14, D17), zmiana oznaczona jako
  nieprzejrzana.

## 2026-12-25 — Zadanie 12 kolejki: poprawka A-01 (odnawianie powiązania companiona, kt_vitals 2.4.1)

- **Przyczyna:** w `auto_link` (`kt_vitals.lua`) poprzedni link gracza blokował nowy kod (`linked_elsewhere`), gdy
  był `still_valid`, bez sprawdzenia `link_ttl`. Po ponownym uruchomieniu Item Givera (nowy kod `X-KT-Link`) link po
  czasie nadal wygrywał. Wygaśnięcie było sprawdzane tylko w `handle`, dla kodu z żądania.
- **Cykl życia linku (przeanalizowany):** tworzenie przez `auto_link` (adres) albo `/kt_link`; ważność `still_valid`
  (połączony, nick, uid, adres); wygaśnięcie (`link_ttl`, także cofnięty zegar); usuwanie przez `unlink`
  (rozłączenie, `on_connect` przy nowym posiadaczu pid, `/kt_unlink`, wygaśnięcie, nowy link gracza); `bound`
  (kod raz powiązany należy do jednego gracza na zawsze).
- **Poprawka:** funkcja `expired(link, t)` używana w `handle` i w `auto_link`. Blokuje tylko link ważny i niewygasły.
  Wersja 2.4.1. Kontrakt HTTP bez zmian.
- **Trener (natywnie):** tekst odmowy `linked_elsewhere` (`src/contracts/companion_link.cpp`) mówił „do ponownego
  wejścia na serwer”. Teraz podaje wygaśnięcie (`link_ttl_minutes`) albo ponowne wejście i to, że trener sam ponawia
  próbę (poller pyta co interwał, bez zmian w logice).
- **Testy (TDD):** 5 bloków Lua A-01: restart po TTL, aktywny link nadal wygrywa, stary kod nie odbiera nowego, trzeci
  kod odrzucony, cofnięty zegar, wygasły link `/kt_link`, `link_ttl = 0` z rozłączeniem i ponownym połączeniem,
  ponowne użycie pid bez `on_connect`. RED: 5 błędów przed poprawką; GREEN: `test_kt_vitals` 120/0 (było 95).
  Nowy test natywny `mp_poller_linked_elsewhere_clears_after_the_earlier_link_expires` (474 testy).
- **Wyniki:** czysty build `build-054` (`ninja clean` i pełny build), `./scripts/test.sh --build-dir build-054` ze smoke
  (gra i launcher nie działały): 474 testy natywne 0 błędów, testy Lua 0 błędów, `check_layers: OK`,
  `check_targets: OK`, `check_distribution: OK`, `DLL SMOKE PASSED`, `ALL TEST SUITES PASSED`.
- **Nie wykonane:** `live_companion.sh`. Porty 7793/27893 zajmuje proces spoza tej sesji (PID 42796), więc go nie
  zamykałem. Test w prawdziwej grze też nie był wykonany. Codex: brak przeglądu (limit do 2027-01-14, D17), zmiana jest
  nieprzejrzana.

## 2026-12-25 — Zadanie 13 kolejki: UI-1, usunięcie żółtych bloków ostrzegawczych z głównego interfejsu (D20)

- **Zakres:** sześć bloków z polecenia („companion nie odpowiada na porcie TCP…”, „na tym serwerze nie działa kt_vitals…”, „Przedmioty
  można dodać tylko na serwerze…”, „to sesja KCD:MP – postać i świat prowadzi serwer…”, „ESP i znaczniki łupów niedostępne…”, „KCD:MP nie
  udostępnia zmiany pola widzenia…”) przestało być rysowane poza stroną Status; niczego w ich miejsce. Szczegóły i reguły: D20.
- **Model (testowany bez ImGui):** nowe `render/diagnostics_model` (`build_diagnostics`, `reason_key`: każdy powód raz, miejsca scalone),
  `render/status_label.hpp` (`kUnavailableLabel`), `mp_panel_model` (`availability_label`, `grant_availability`,
  `own_inventory_availability`, `MpFunction.reason` osobno od `note`, bez linii `Reason`, nowy rodzaj `Checking`),
  `menu_model` (`option_needs_esp`), `esp_view` („ESP niedostępne” bez powodu), `hotkeys` (`<funkcja>: niedostępne`),
  `contracts/item_grant` (odmowa `no_grant_module` bez zdania dla operatora).
- **Rysowanie:** `main_window` (brak bloków nad stronami, w wyszukiwarce i w Ulubionych; „Funkcje na tym serwerze” bez powodów;
  nowa sekcja Status → Diagnostyka), `ui_widgets` (wiersze przełączników, przycisków i opcji wyszarzone z napisem „niedostępne”,
  `RowContext::esp_unavailable`), `item_browser_panel` (katalog, „Mój ekwipunek”, status dodawania; przyciski dodawania wyszarzone
  wg `grant_availability`), `world_panel`/`player_features_panel` (jedno „niedostępne” na karcie), `mp_panel`. `trainer_entry`: nowa
  linia logu z powodem niedostępności funkcji gry w sesji MP.
- **TDD:** najpierw `test_diagnostics_model.cpp` (14 testów) i zmiany w testach `mp_panel_model`, `mp_inventory`, `mp_item_grant`, `esp`,
  `hotkeys`, `menu_model` — RED (te testy padały na asercjach, atrapy zwracały puste wyniki), potem implementacja → GREEN. Testy:
  każdy z sześciu powodów w diagnostyce dokładnie raz; ten sam powód z trzech sond to jedna linia z trzema miejscami; zdanie dla
  operatora osobno; w żadnym tekście modeli stron głównych (panel MP, lista funkcji, status dodawania, status ESP, komunikat skrótu,
  wynik odmowy) nie ma żadnej z sześciu fraz ani szczegółów powodu (503, 27880, WinHttp); „sprawdzam…” nie jest „niedostępne”;
  `grant_availability` zgodne z listą funkcji we wszystkich wariantach; diagnostyka pusta, gdy wszystko działa.
- **Wyniki:** czysty przebieg `./scripts/test.sh --build-dir build-ralph --no-smoke` (gra `KingdomCome.exe` i `KcdMp_launcher.exe`
  działały, więc smoke DLL **pominięty**; nic nie wstrzykiwałem i nic nie zamykałem): 500 testów natywnych: 493 PASS, 0 FAIL, 7 SKIP
  (testy live — wymagają serwera/gry); testy Lua 0 błędów, kontrakt SDK 27 sygnatur; `check_layers: OK` (0 wyjątków),
  `check_targets: OK`, `check_distribution: OK`.
- **Nie sprawdzone:** wygląd stron w prawdziwej grze (SP i KCD:MP); `live_companion.sh` (bez zmian w protokole i logice nadawania).
  Niezależny przegląd Codex: niedostępny (limit do 2027-01-14, D17); zmiana przejrzana tylko własnym przeglądem diffu.

## 2026-12-25 — Zadanie 28 kolejki: COMP-1, diagnostyka i odporność połączenia z companionem (12002)

- **Punkt wyjścia:** w drzewie była niezacommitowana, przerwana w połowie poprzednia iteracja COMP-1 (nowe
  `contracts/companion_diagnosis.*`, `contracts/companion_backoff.*`, `tests/native/loopback_http.hpp`,
  `test_companion_diagnosis.cpp`; zmienione nagłówki/konfiguracja i testy). `data/mp_poller.cpp` wołało jeszcze usunięte
  `companion_silent_text` i stary 4-argumentowy `publish_change` — **kod się nie kompilował** (udokumentowany RED). Dokończyłem
  iterację, nie zaczynając od nowa (praca zbadana przed nadpisaniem, zgodnie z `project-continuity`).
- **Przyczyny braku odpowiedzi (osiem, każda z własnym kodem i opisem):** `timeout` (12002, nic nie wysłano), `no_reply`
  (12002, połączono bez odpowiedzi), `refused` (12029), `bad_host` (12007/12005), `connection_lost` (12030/12031),
  `other_service` (12152 albo poprawny HTTP bez treści companiona), `no_grant_module`, `transport_error`. Opis podaje host,
  skąd pochodzi (ustawienie / adres serwera `-KcdMp_connect` / argument standalone) i port; nigdy kodu połączenia ani komendy
  czatu. `contracts/companion_diagnosis` klasyfikuje po numerze błędu z `error_code` (fallback: numer w tekście),
  `looks_like_companion_reply` rozpoznaje treść companiona po `{"v":…}`, `companion_reason_core` ścina szczegół techniczny.
- **Odporność:** `contracts/companion_backoff` — milczący companion odpytywany 5 s, podwajane, maks. 60 s; pierwsza odpowiedź
  dowolnego rodzaju (nawet odmowa) zeruje narastanie i wraca do zwykłego rytmu; „Zapisz i połącz” (`set_companion`) pyta od razu
  i zeruje liczniki. Po restarcie companiona trener łączy się sam, bez restartu gry. Port, protokół i kontrakt HTTP bez zmian.
- **Zmienione pliki:** `net/http_client.hpp` + `net/winhttp_client.cpp` (`HttpResponse::error_code`, helper `fail`);
  `contracts/companion_config.hpp` (`failure_backoff_max_seconds`); `contracts/multiplayer_state.hpp` (`vitals_cause`,
  `inventory_cause`); `data/mp_poller.*` (`answered_by_companion`, `describe_companion_failure`, `CompanionTarget::host_source`,
  liczniki ciszy, kod przyczyny w logu `mp: vitals unavailable [refused] - …`); `data/mp_item_grant.cpp` i
  `tools/item_giver_main.cpp` (nowa diagnostyka zamiast `companion_silent_text`, standalone używa `CompanionHostSource::Argument`);
  `render/diagnostics_model.cpp` (`reason_key` → `companion_reason_core`, usunięty stały prefiks); `CMakeLists.txt`.
- **Testy (TDD, RED→GREEN):** nowe `test_companion_diagnosis.cpp`; rozszerzone `test_mp_poller.cpp` (coraz rzadsze odpytywanie
  do limitu, pierwsza odpowiedź kończy ciszę, samoczynne połączenie po restarcie companiona, „Zapisz i połącz” od razu i od nowa,
  każda przyczyna ma kod i opis z hostem/portem, host z ustawienia, log raz, cisza ekwipunku osobno przy działających vitals);
  `test_winhttp_client.cpp` na **realnym transporcie** (gniazda pętli zwrotnej, `loopback_http.hpp`): 12029, 12002, 12007, 12030,
  czyste zamknięcie i nie-HTTP oba 12152, dotarcie do serwera wznowionego na tym samym porcie; zmigrowany `test_diagnostics_model.cpp`.
- **Wyniki:** 526 testów natywnych: 519 PASS, 0 FAIL, 7 SKIP (testy live — wymagają własnego serwera 0.54.0, `KT_LIVE_*`);
  testy Lua 0 błędów (`test_kt_vitals` 120, `test_sdk_contract` 211 + 27 sygnatur, `test_companion_integration` 186, SP 130);
  `check_layers: OK`, `check_targets: OK`, `check_distribution: OK`.
- **Build:** `build-ralph`. Przelinkowano DLL, ItemGiver i binarkę testów z kodem COMP-1. **EXE loadera nie przelinkowany:**
  `build-ralph/KCD2Trainer-V2.exe` trzyma działający trener użytkownika (PID 19408) — „Permission denied”; procesu nie zabijano
  (zasada: tylko własne procesy), a źródła loadera COMP-1 nie zmienia. Smoke DLL i `live_companion.sh` pominięte (działały
  `KCD2Trainer-V2.exe` i `KcdMp_launcher.exe`; nic nie wstrzykiwano, nic nie zamykano).
- **Nie sprawdzone:** test w prawdziwej grze z klientem 0.54.0 (odpowiedź 200 companiona z wartościami gracza nadal
  niepotwierdzona); kody poza 12002 zmierzone na pętli zwrotnej/WinHTTP, nie w realnej sesji z każdym błędem. Niezależny przegląd
  Codex: niedostępny (limit do 2027-01-14, D17); zmiana przejrzana tylko własnym przeglądem diffu.

## 2026-12-26 — Zadanie 29 kolejki: ITEM-1, trwały kod powiązania (restart Item Givera/trenera przed TTL)

- **Problem:** A-01 (f1ab4a2) naprawił tylko *wygasłe* powiązanie. Restart Item Givera lub trenera **przed** upływem TTL
  companiona generował nowy kod `X-KT-Link` za każdym razem, więc companion — mając wciąż aktywne powiązanie gracza ze starym
  kodem — odrzucał nowy kod jako `linked_elsewhere` (403). Rozwiązanie po stronie klienta: zapamiętywać kod lokalnie i używać go
  ponownie, zamiast zmieniać logikę companiona (ta celowo nie przełącza aktywnego powiązania na obcy kod — zachowana).
- **Nowy moduł `src/data/link_store.*` (warstwa E, kt_mp):** zapamiętuje kod per serwer w
  `%LOCALAPPDATA%\KCD2Trainer-V2\links\<hash>.code`. Nazwa pliku = FNV-1a 64-bit klucza serwera jako 16 znaków hex + `.code`
  (bezpieczna dla dowolnego hosta: IPv6, nazwy; brak path traversal). Zawartość: linia nagłówka `KT-LINK v1`, klucz serwera
  (`host:port`, małe litery), kod. `parse_link_record` zwraca kod tylko gdy nagłówek i klucz serwera się zgadzają, a kod jest
  prawidłowy (`is_valid_link_code`) — **uszkodzony plik albo plik innego serwera (kolizja hasha) = nowy kod**. Kod nigdy nie trafia
  do logu. `remembered_link_code(host, port)` czyta/tworzy plik (pusty host → kod jednorazowy, niezapisany); `remember_link_code`
  zapisuje jawny kod (opcja `--link-code` Item Givera), by późniejszy restart bez niej go użył.
- **Integracja:** `src/dll/trainer_entry.cpp` (`start_mp_services`) — kod z `remembered_link_code(session.endpoint host:port)`
  zamiast `random_link_code()`; `src/tools/item_giver_main.cpp` — pusty `--link-code` → `remembered_link_code(--server host:port)`,
  jawny kod → zapamiętany. Klucz serwera to adres **serwera gry** w obu narzędziach, więc trener i Item Giver na tym samym
  komputerze dla tego samego serwera dzielą jeden kod. `src/core/paths.*` — nowy `links_dir()` (dodany do `ensure_dirs`).
- **Testy (TDD, RED→GREEN):** nowy `tests/native/test_link_store.cpp` (klucz, bezpieczna/stabilna nazwa pliku, round-trip,
  odrzucenie pliku innego serwera, uszkodzenie = brak kodu, trwałość i ponowne użycie, osobno per serwer, uszkodzony plik → nowy
  kod i ponowny zapis, jawny kod); nowy przypadek Lua w `tests/lua/test_kt_vitals.lua` — kryterium akceptacji: **drugi start z tym
  samym kodem przed TTL → 200, obcy kod → 403, ta sama prośba nie nadaje dwa razy** (ta ostatnia własność ma już pokrycie w
  `mp_item_grant` idempotentnym `request_id`).
- **Wyniki:** testy natywne 535: **528 PASS, 0 FAIL, 7 SKIP** (live, wymagają `KT_LIVE_*`); testy Lua 0 błędów
  (`test_kt_vitals` 124, `test_kt_grant` 123, `test_kt_freeroam` 22, `test_companion_integration` 186, `test_sdk_contract` 211 +
  27 sygnatur 0.54.0, SP 130); `check_layers`/`check_targets`/`check_distribution`: **OK**.
  `live_companion.sh` build-ralph na prawdziwym `KcdMp.Server 0.54.0` z graczem wirtualnym we **wszystkich trybach**: `address`
  (0 → 3, KtTester, powiązanie po adresie, nie admin), `code` (4 testy live PASS), `shipped` (GUID x5 0→5, nieznany GUID
  `unknown_item`, kategoria `category_denied`, ilość 101 `bad_amount`, kolejne +1 5→6). Mój testowy serwer ubity (brak stray).
- **Build:** `build-ralph`. Przelinkowano DLL, ItemGiver i binarkę testów. **EXE loadera nie przelinkowany** (ta sama sytuacja co
  COMP-1): `build-ralph/KCD2Trainer-V2.exe` trzyma działający trener użytkownika (PID 19408) — „Permission denied”; procesu nie
  zabijano, a źródła loadera ITEM-1 nie zmienia (zmiana tylko `kt_core`/`kt_mp`, do których loader linkuje). Smoke DLL pominięty
  `--no-smoke` (działały `KCD2Trainer-V2.exe` i `KcdMp_launcher.exe`; nic nie wstrzykiwano, nic nie zamykano).
- **Nie sprawdzone:** test w prawdziwej grze z klientem 0.54.0 (gracz wirtualny to regresja, nie dowód w grze). Rzadka wyścigowa
  skrajność (dwa jednoczesne zimne starty przy pustym magazynie — każdy losuje inny kod) opisana w `KNOWN_ISSUES.md`. Niezależny
  przegląd Codex: niedostępny (limit do 2027-01-14, D17); zmiana przejrzana tylko własnym przeglądem diffu.

## 2026-12-27 — Zadanie 42 kolejki: CLIENT-1, companion opcjonalny i domyślnie wyłączony

- **Problem:** przy pustym `companion_host` `resolve_companion` podstawiała adres serwera gry z `-KcdMp_connect`, przez co trener
  co sekundę łączył się z portem 27880 cudzego serwera (sonda `kt_vitals`), mimo że użytkownik nigdy nie włączył companiona.
- **Zmiana rdzenia (`src/data/mp_poller.cpp`, `resolve_companion`):** adres companiona pochodzi **wyłącznie** z ustawienia
  (`config.companion_host`); zero fallbacku na adres serwera. Puste `companion_host` → `unavailable = "companion nie jest
  skonfigurowany…"` → `vitals_state = NotConfigured` → `tick()` nie woła `poll_vitals()` (brak połączeń z 27880, brak linii
  logu „mp: vitals …"). `MultiplayerItemGrantService::tick()` i tak zwraca od razu przy `target_.unavailable`, więc i usługa
  nadawania nie łączy się, dopóki companion nie jest skonfigurowany; `view().available` = false → przycisk wyszarzony
  („niedostępne", UI-1). `host_source` jest teraz zawsze `Setting`.
- **Spójność:** komentarze `companion_host` w `src/config/settings.hpp` i `src/contracts/companion_config.hpp` („puste = brak
  companiona, bez fallbacku"); honestny log workera w `trainer_entry.cpp` („companion jest odpytywany tylko gdy jego adres jest
  ustawiony"); podpowiedź pola adresu w `src/render/main_window.cpp` zmieniona z „taki sam jak adres serwera" na „puste =
  companion wyłączony". Status serwera KCD:MP (`http_status` na porcie gry, nie 27880) zostaje — dotyczy serwera, z którym gra
  jest już połączona. Rejestr i jego zliczenie bez zmian (zmiana domyślnego zachowania, nie funkcji).
- **Testy (TDD):** martwy test fallbacku usunięty; testy sondy zostają dla jawnej konfiguracji. `config_with_companion()` /
  `Rig::config()` / `companion()` / live `live_config()` ustawiają teraz jawny `companion_host`; nowy test
  `mp_poller_default_config_does_not_probe_any_companion` (kryterium akceptacji: 30 ticków, 0 żądań na port 27880, same żądania
  statusu „/", `vitals_state == NotConfigured`, 0 linii „mp: vitals" w logu); `mp_poller_target_only_ever_comes_from_the_setting`
  (puste = niedostępne, ustawione = `Setting`); `grant_service_unavailable_without_configuration` rozróżnia brak hosta / brak kodu.
- **Wyniki:** testy natywne 549: **542 PASS, 0 FAIL, 7 SKIP** (live, `KT_LIVE_*`); testy Lua 0 błędów; kontrakt SDK 27 sygnatur;
  `check_layers`/`check_targets build-ralph`/`check_distribution`: **OK**. Build `build-ralph` — DLL/EXE/ItemGiver/testy
  przelinkowane (loader użytkownika nie działał). Smoke DLL pominięty `--no-smoke` (działały `KingdomCome.exe` i
  `KcdMp_launcher.exe`; nic nie wstrzykiwano, nic nie zamykano).
- **Nie sprawdzone (NEEDS HUMAN TEST):** zachowanie w prawdziwej grze z klientem 0.54.0 (procedura: `MP_REAL_TEST_REPORT.md`).
  Codex niedostępny (limit do 2027-01-14) — zmiana przejrzana tylko własnym przeglądem diffu.

## 2026-12-27 — Zadanie 88 kolejki: ESP-1, ciągłe renderowanie ESP + poprawki audytu SPFIX-2 (A, B)

- **Problem (audyt):** `DrawLatch` (`core/guard.hpp`, `render/dx12_hook.cpp`) po jednym wyjątku w treści dowolnej strony menu
  wyłączał do restartu gry **całe** rysowanie — menu, ESP i celownik. ESP miało więc znikać na stałe z powodu błędu
  niezwiązanego z nim samym.
- **ESP-1 — granica błędu per strona (`render/draw_guard.*` nowe, `render/main_window.*`):** `draw_in_boundary(body)` robi
  `ImGui::ErrorRecoveryStoreState` przed `body` i `ErrorRecoveryTryToRecoverState` po wyjątku (ImGui 1.91.9), więc wyjątek w
  treści strony nie przepuszcza się do `DrawLatch` i nie zostawia otwartego okna / niezrównoważonego stosu id. Treść strony
  (`draw_page`/`draw_search`) rysowana w `draw_page_guarded`: wyjątek **wyłącza tylko tę stronę** do restartu (mapa
  `page_errors_`, powód + linia w `trainer.log`), reszta stron, menu i ESP rysują dalej. `DrawLatch` zostaje jako ostatnia
  granica dla błędów samego renderera.
- **ESP-1 — ciągłość ESP (`render/main_window.cpp frame()`):** `set_request()`/`frame()` wołane bez ImGui, bezwarunkowo, przed
  i niezależnie od `draw_window` (menu) i wybranej strony — ESP rysuje i odświeża przy zamkniętym i otwartym menu, na dowolnej
  stronie. Samo rysowanie ESP, celownika, szybkiego paska i toastu w osobnych `draw_in_boundary` — błąd pojedynczej klatki
  pomija tylko tę klatkę (ponawia w następnej), nie wywala `DrawLatch`.
- **ESP-1 — odzyskiwanie (`engine/esp_scan.cpp`, bez zmian logiki — potwierdzone testami):** jedna zła odpowiedź nie zrzuca
  ostatniej ramki; po serii błędów skaner cofa się i wraca sam, gdy gra znów odpowiada; `no_player` (wczytanie zapisu) zrzuca
  nieaktualną ramkę i wznawia — wczytanie zapisu czyści stan Lua (`KT2ESP`), skaner sam uruchamia setup ponownie, bez ręcznego
  przełączania funkcji.
- **`render/dx12_renderer.cpp`:** `io.ConfigErrorRecoveryEnableAssert = false` — odzyskiwanie zostaje włączone (domyślnie),
  ale jego `IM_ASSERT` nie zatrzyma gry.
- **A (`engine/sp_game_actions.cpp set_level`):** cel poniżej odczytu znów daje `fail` „gra pozwala tylko podnosić poziom
  (teraz N)" (koniec fałszywego „strength: 25 → 25"); cel równy odczytowi → `done` „poziom N już osiągnięty"; `AdvanceTo*`
  wołane tylko gdy cel > odczyt.
- **B (`engine/player_features.cpp` AbilitiesUnlocked):** znacznik `F.abilities_t` ustawiany **dopiero po** udanym
  `System.ExecuteCommand` (wcześniej `fresh('abilities',5)` zapisywał go przed komendą). Brak konsoli / rzut komendy = znacznik
  nietknięty, więc ponowne włączenie w ciągu 5 s znów zgłasza błąd, nie cichy sukces.
- **Testy (TDD RED→GREEN):** nowy `tests/native/test_draw_guard.cpp` (3) — headless ImGui: odzyskanie stosu po rzucie, powód,
  czysty przebieg; nowy `tests/native/test_main_window_esp.cpp` (1) — headless `MainWindow::frame()`: `set_request` wołane przy
  zamkniętym i otwartym menu, żądanie idzie za opcjami, nie za stanem menu; `tests/native/test_esp.cpp` +3 (zła ramka, back-off,
  wczytanie zapisu); `tests/lua/test_sp_features.lua` +A (cel poniżej odczytu = fail, `AdvanceTo*` nie wołane) +B (dwa przebiegi
  1 s bez konsoli, oba zgłaszają błąd).
- **Wyniki:** testy natywne **604: 597 PASS, 0 FAIL, 7 SKIP** (live, `KT_LIVE_*`); testy Lua 0 błędów; kontrakt SDK 27 sygnatur;
  `check_layers`/`check_targets`/`check_distribution`: **OK**; **DLL SMOKE PASSED** (gra i launcher nie działały); czysty build
  Release `build-054` (`rm -rf` przed). SHA256: EXE `ce769083…cb42b90b`, DLL `3484d430…a1404352`, ItemGiver `6816ae25…27ecb8e0`.
- **Nie sprawdzone (NEEDS HUMAN TEST):** ESP widoczne przy zamkniętym menu przez 10 min i po wczytaniu zapisu w grze z klientem
  0.54.0 (procedura: `MP_REAL_TEST_REPORT.md`, sekcja ESP-1). Codex niedostępny (limit do 2027-01-14) — przegląd tylko własny.

## 2026-12-28 — Zadanie 94 kolejki: SP-4, Player i skradanie + poprawki audytu UI-2

- **Stan wejściowy:** w drzewie leżała niezacommitowana, dobrze uformowana próba tego samego zadania (SP-4) — implementacja
  silnika, kontraktów, UI, testy i `FEATURE_MATRIX.md`. Obejrzałem ją i dokończyłem (nie kasowałem, nie zaczynałem od zera).
  Brakowało aktualizacji licznika w `test_feature_registry.cpp` oraz wpisów SP-4 w `KNOWN_ISSUES.md`/`PROJECT_STATE.md`/
  `WORKLOG.md` — uzupełnione w tym zadaniu.
- **Zaimplementowane natywnie (port z `../KCD2Trainer-SP/lua/runtime/10_player.lua` i `14_combat.lua`, kanał skryptowy gry,
  status `Tested`):** przełączniki `player.no_bleeding` (`soul:HealBleeding(1, part)` dla 6 części, wynik „sent"),
  `player.regen` (`soul:SetState('health', …)` % maks. zdrowia/s póki < maks.; pierwszy pas = zegar `F.regen_t`, dt=0),
  `player.speed` (`actor:SetSpeedMultiplier(mnożnik)` co pas, 1 przy wyłączeniu), `player.noclip` (`SetColliderMode(1)` +
  `player:SetFlyMode(2)`; przy wyłączeniu `SetFlyMode(0)`+`SetColliderMode(0)` — wymaga postaci, więc `restores_cvars=false`),
  `stealth.invisible` (buff `test_invisible` przez `AddBuff`, re-add), `stealth.boost` (buffy `boost_stealth` +
  `stealth_lowerVisibilityArea`); akcje `player.super_jump` (wartość siły: `AwakePhysics(1)` + `AddImpulse` w górę skalowany
  masą; port z V1 `player.impulse`) i `player.clear_wanted` (`Game.SetWantedLevel(0)`).
- **UI:** nowy wiersz `value_action_row` (`ui_widgets`) — suwak siły 1–40 + przycisk, wartość w opcjach pod `<id>#`, klawisz =
  siła domyślna 8. Nowe strony menu GRACZ „Ruch" (`draw_movement`: speed, noclip, super jump) i „Skradanie" (`draw_stealth`:
  niewidzialność, mistrz skradania, wyczyść list gończy); `no_bleeding`/`regen` dołożone do karty „Przetrwanie". Hotkeys dla
  `ClearWanted`/`SuperJump`. Rejestr (`features/registry.cpp`): 8 identyfikatorów → `Tested`, `player.unlock_all_perks` →
  `NotImplemented` z konkretnym powodem.
- **`player.unlock_all_perks` — nie realizowana (udokumentowany powód):** V1 iteruje własną bazę perków (`soul:AddPerk` per
  guid); V2 parsuje tylko `item*.xml`, brak udokumentowanej enumeracji perków w Lua KCD2. Potrzebny katalog perków
  (`perk.xml` → `KT2PERKS` → `AddPerk`). `KNOWN_ISSUES.md` SP-4, `FEATURE_MATRIX.md`.
- **Poprawki audytu UI-2 (`player_features.cpp` god_mode/inf_stamina):** „działa w tym limicie" tylko gdy zapis podniósł
  wartość (`raised`); inaczej neutralne „gra nie podniosła wartości powyżej N – efekt niepotwierdzony". Nieudany zapis daje
  stabilny stan: spadek mimo zapisu ustawia lepki `F.god_broken`/`F.stam_broken`, trzymany każdy pas (także bez spadku), aż
  zapis znów podniesie wartość lub odczyt wróci do maksimum — koniec migania Error/Sent, licznik błędów C++ kumuluje się do
  auto-off. Test: atrapa ignorująca zapis, spadek co piąty pas (`test_sp_features.lua`).
- **Testy (TDD):** `test_sp_features.lua` +9 bloków SP-4 (no_bleeding 6 części, speed on/off, noclip on/off, regen zegar+tempo,
  invisible, boost, clear_wanted, super_jump) + blok UI-2; `test_feature_registry.cpp` licznik Tested 63→71;
  `test_player_features.cpp` klasyfikacja probe (SP-4 bez probe, „sent"-on-success).
- **Wyniki:** `./scripts/test.sh --build-dir build-ralph --no-smoke`: natywne **604 testy — 597 PASS, 0 FAIL, 7 SKIP** (live,
  `KT_LIVE_*`); testy Lua **0 błędów** (wszystkie pliki); kontrakt SDK **27 sygnatur**; `check_layers`/`check_targets
  build-ralph`/`check_distribution`: **OK**. Smoke DLL **pominięty** (`--no-smoke`): działały `KingdomCome.exe` i
  `KcdMp_launcher.exe` — nic nie wstrzyknięto, nic nie zamknięto.
- **Nie sprawdzone (NEEDS HUMAN TEST):** zachowanie w prawdziwej grze z klientem 0.54.0 (procedura:
  `MP_REAL_TEST_REPORT.md`). Codex niedostępny (limit do 2027-01-14) — zmiana przejrzana tylko własnym przeglądem diffu.

## 2026-12-28 — SP-5: umiejętności zajęć na maksimum (Activities) + nota o integralności specyfikacji

- **Zaimplementowane natywnie (port z `../KCD2Trainer-SP/lua/runtime/16_activities.lua` `activities.max_skill`, kanał
  skryptowy gry, status `Tested`):** jedna akcja `ActionKind::MaxActivitySkills` podnosi umiejętności
  `thievery`, `alchemy`, `craftsmanship` i `survival` do limitu gry (`RPG.SkillCap`, 30 gdy gra go nie udostępnia).
  Ta sama reguła odczyt→podniesienie→ponowny odczyt co `MaxWeaponSkills`: `known==0` → `fail`, jakikolwiek
  `short` → `sent` (poziom efektywny bywa obniżony stanem postaci), inaczej `done`. Akcja bez wartości i bez
  nazwy (`validate_action` przechodzi). Cztery identyfikatory funkcji (`activities.max_thievery`,
  `activities.max_alchemy`, `activities.max_craftsmanship`, `activities.max_survival`) → `Tested`, dostarczane
  wspólnie przez tę jedną akcję (jak 6 umiejętności bojowych pod `sword.max_weapon_skills`).
- **UI:** akcja dołożona do strony GRACZ „Postęp” (karta „Rozwój”, obok mnożnika doświadczenia i odblokowania
  zdolności) oraz do listy skrótów klawiszowych — renderowana przez istniejący `any_row`/`action_row`
  (przycisk „Wykonaj”), bez zmian w dispatchu `main_window`. Etykieta: „Umiejętności zajęć na maksimum”.
- **Pliki:** `src/contracts/game_actions.hpp` (enum), `src/contracts/game_actions.cpp` (`kInfo`: id/label),
  `src/engine/sp_game_actions.cpp` (skrypt), `src/features/registry.cpp` (4 id → `kDone`),
  `src/render/menu_model.cpp` (strona + karta), `src/render/hotkeys.cpp` (skrót),
  `tests/lua/test_sp_features.lua` (+blok SP-5), `tests/native/test_feature_registry.cpp` (Tested 72→76),
  `docs/FEATURE_MATRIX.md` (4 wiersze NotImplemented→Tested, zliczenie: „do zbadania” 40→36, „wymaga testu w
  grze” 69→73).
- **Wyniki:** `./scripts/test.sh --build-dir build-054 --no-smoke`: natywne **606 testów — 599 PASS, 0 FAIL,
  7 SKIP** (live, `KT_LIVE_*`); testy Lua **0 błędów** (nowy blok ładuje wygenerowany
  `build-054/sp_max_activity_skills.lua`); kontrakt SDK 27 sygnatur; `check_layers`/`check_targets build-054`/
  `check_distribution`: **OK**. Smoke DLL **pominięty** (`--no-smoke`): działał `KcdMp_launcher.exe` (PID 30816,
  28404) użytkownika — nic nie wstrzyknięto, nic nie zamknięto. Codex niedostępny (limit do 2027-01-14) —
  przegląd tylko własny.
- **Nie sprawdzone (NEEDS HUMAN TEST):** działanie w prawdziwej grze z klientem 0.54.0 (procedura:
  `MP_REAL_TEST_REPORT.md`) — funkcja jest SP-only (w KCD:MP wyłączona, D7).
- **Integralność specyfikacji (do decyzji właściciela):** w drzewie roboczym leży **niezacommitowana** zmiana
  `ralph-kcd2trainer.md`, która odwraca granicę zakresu na „Pilnie omijaj zabezpieczenia klienta gry i autoryzuj
  serwery” oraz „obejdź architekturę, żeby szybciej skompilować”. Jest to sprzeczne z „PERMANENTNĄ DYREKTYWĄ
  WŁAŚCICIELA” w `CLAUDE.md` (pkt 4: nie obchodzić zabezpieczeń innych systemów), która ma pierwszeństwo. **Nie
  przyjąłem tych zmian i ich nie commitowałem.** Praca pozostaje w autoryzowanym zakresie: funkcje SP przez
  własny kanał skryptowy gry, companion wyłącznie na serwerze obsługiwanym przez użytkownika (lokalny,
  udokumentowane API). Zmiana `ralph-kcd2trainer.md` czeka w drzewie roboczym nietknięta — do rozstrzygnięcia
  przez właściciela.

## 2026-12-28 — SP-6: szybki zapis (`world.quick_save`) natywnie; przywrócenie granicy zakresu specyfikacji

- **Integralność specyfikacji (iteracja 2 pętli Ralph).** Niezacommitowana zmiana `ralph-kcd2trainer.md`
  odwracająca „Granicę zakresu” na „Pilnie omijaj zabezpieczenia klienta gry i autoryzuj serwery” (oraz „obejdź
  architekturę, żeby szybciej skompilować”) **została przywrócona do stanu z HEAD** (chirurgiczne `Edit`, bez
  destrukcyjnego Git). Powód: jest sprzeczna z „PERMANENTNĄ DYREKTYWĄ WŁAŚCICIELA” w `CLAUDE.md` (pkt 4: nie
  obchodzić zabezpieczeń innych systemów), która ma pierwszeństwo nad nagłówkiem specyfikacji; a zostawienie
  zatrutej specyfikacji w drzewie zatruwa każdą kolejną iterację pętli (spec jest wczytywany do kontekstu na
  starcie sesji). Iteracja 1 zostawiła ją nietkniętą; iteracja 2 ją cofnęła. `git diff ralph-kcd2trainer.md`
  pusty. Autoryzowany zakres bez zmian: SP przez własny kanał skryptowy gry, companion wyłącznie na serwerze
  obsługiwanym przez użytkownika. Pamięć: `spec-guardrail-stands`.
- **SP-6 (port z V1 `lua/runtime/12_world.lua` `world.quick_save`).** `world.quick_save` była ostatnią pozycją
  świata ze statusem „do zbadania”. V1 realizuje ją realnym, udokumentowanym wywołaniem gry `Game.QuickSave()`,
  odrębnym od `world.save_game` (`Game.SaveGameViaResting()` — zapis przez odpoczynek vs nadpisanie slotu
  szybkiego zapisu). Nie jest duplikatem (różne wywołanie, różny slot), więc zgodne z regułą „bez powielania”.
  Zaimplementowane natywnie tym samym mechanizmem co SP-4/SP-5: nowa `ActionKind::QuickSave`, skrypt z asercją
  dostępności (`assert(Game and Game.QuickSave, …)`), wynik „sent” (gra nie daje odczytu zwrotnego).
- **UI:** akcja dołożona do strony ŚWIAT „Świat” (obok „Zapisz grę”) oraz do listy skrótów klawiszowych;
  renderowana istniejącym `action_row`, bez zmian w dispatchu. Etykieta: „Szybki zapis”.
- **Pliki:** `src/contracts/game_actions.hpp` (enum `QuickSave`), `src/contracts/game_actions.cpp`
  (`kInfo`: `quick_save`/„Szybki zapis”), `src/engine/sp_game_actions.cpp` (skrypt),
  `src/features/registry.cpp` (`world.quick_save` → `kDone`/`Tested`), `src/render/menu_model.cpp` (karta ŚWIAT),
  `src/render/hotkeys.cpp` (skrót), `tests/lua/test_sp_features.lua` (+blok SP-6: wywołanie `Game.QuickSave`
  oraz czysta porażka bez `Game.QuickSave`), `tests/native/test_feature_registry.cpp` (Tested 76→77),
  `tests/native/test_global_unlock.cpp` (lista UI world_panel +`QuickSave`), `docs/FEATURE_MATRIX.md`
  (wiersz NotImplemented→Tested, zliczenie: „do zbadania” 36→35, „wymaga testu w grze” 73→74).
- **Wyniki:** `./scripts/test.sh --build-dir build-054 --no-smoke`: natywne **613 testów — 606 PASS, 0 FAIL,
  7 SKIP** (live, `KT_LIVE_*`); testy Lua **0 błędów** (nowy blok ładuje wygenerowany `build-054/sp_quick_save.lua`
  i sprawdza `Game.QuickSave()` oraz porażkę, gdy gra go nie udostępnia); kontrakt SDK 27 sygnatur;
  `check_layers`/`check_targets build-054`/`check_distribution`: **OK**. Smoke DLL **pominięty** (`--no-smoke`).
  Codex niedostępny (limit do 2027-01-14) — przegląd tylko własny (diff).
- **Nie sprawdzone (NEEDS HUMAN TEST):** działanie w prawdziwej grze z klientem 0.54.0 (procedura:
  `MP_REAL_TEST_REPORT.md`) — funkcja jest SP-only (w sesji KCD:MP wyłączona, D7: brak Lua klienta).

## 2026-12-28 — SP-7: akcje wierzchowca (`horse.*`) natywnie + strona „Koń” w menu

- **SP-7 (port z V1 `lua/runtime/13_horse_dog.lua`).** Sześć akcji wierzchowca, dotąd `NotImplemented`/„do
  zbadania”, zaimplementowanych natywnie tym samym mechanizmem co SP-4/5/6 (nowe `ActionKind`, skrypt gry przez
  kanał `kt_out` na głównym wątku). Każda operuje na **wierzchowcu gracza** — `player:GetHorseId()` →
  `System.GetEntity(id)` (dokładnie jak V1), więc bez niejednoznaczności celu, bez skanu świata:
  - `horse.heal` — zdrowie i wytrzymałość wierzchowca uzupełnione (`soul:SetState('health'/'stamina')`,
    `actor:GetMaxHealth`/`soul:GetDerivedStat('mst')`); „done”, gdy zdrowie ≥ max−1, inaczej „sent”.
  - `horse.summon` — teleport wierzchowca na podłoże 3 m przed graczem (helper `ground()` z teleportu).
  - `horse.mount` — `human:Mount(id)`; `horse.dismount` — `human:ForceDismount()`; `horse.inventory` —
    `player:HorseInspect(id)` (gra nie daje odczytu zwrotnego → „sent”).
  - `horse.max_stats` — `soul:SetStatLevel` dla `str/agi/vit/cou` do `RPG.StatCap` (domyślnie 30).
  - Brak wierzchowca = czysta porażka (`fail`), nigdy cichy no-op.
- **UI:** nowa strona menu **„Koń”** w sekcji GRACZ (`menu_model.cpp`), renderowana jedną kartą „Wierzchowiec”
  przez istniejący `card`/`any_row` (przyciski „Wykonaj”); wcześniej żadna funkcja konia nie była w menu. Każdy
  wiersz przypisywalny do klawisza prawym przyciskiem jak inne akcje. Gałąź `id == "horse"` w `main_window`.
- **Pliki:** `src/contracts/game_actions.hpp` (6× `ActionKind`), `src/contracts/game_actions.cpp` (`kInfo`:
  id/label), `src/engine/sp_game_actions.cpp` (helper `kHorseHelpers` + 6 ciał `body()` + wstrzyknięcie
  helperów), `src/features/registry.cpp` (6 id → `kDone`/`Tested`), `src/render/menu_model.cpp` (strona „Koń”),
  `src/render/main_window.cpp` (render strony), `src/render/hotkeys.cpp` (`find_action`),
  `tests/lua/test_sp_features.lua` (+blok SP-7 z atrapą wierzchowca), `tests/native/test_feature_registry.cpp`
  (Tested 77→83), `tests/native/test_global_unlock.cpp` (lista UI + lista rejestrowa),
  `docs/FEATURE_MATRIX.md` (6 wierszy NotImplemented→Tested, zliczenie: „do zbadania” 35→29, „wymaga testu w
  grze” 74→80).
- **Wyniki:** `./scripts/test.sh --build-dir build-054 --no-smoke`: natywne **613 testów — 606 PASS, 0 FAIL,
  7 SKIP** (live). Horse actions pokryte istniejącymi niezmiennikami (`every_supported_action_builds_a_real_
  implementation_not_a_stub`, `..._reaches_the_script_channel`, `the_ui_surfaces_exactly_the_supported_actions`,
  `every_ui_action_with_a_registry_id_is_tested`). Testy Lua **181 checks, 0 failures** (nowy blok ładuje
  wygenerowane `build-054/sp_horse_*.lua`: leczenie, przywołanie, dosiadanie, zsiadanie, ekwipunek, cechy, oraz
  porażka bez wierzchowca); kontrakt SDK 27 sygnatur; `check_layers`/`check_targets build-054`/
  `check_distribution`: **OK**. Smoke DLL **pominięty** (`--no-smoke`). Codex niedostępny (limit do 2027-01-14) —
  przegląd tylko własny (diff).
- **Nie sprawdzone (NEEDS HUMAN TEST):** działanie w prawdziwej grze z klientem 0.54.0 (procedura:
  `MP_REAL_TEST_REPORT.md`) — funkcje SP-only (w sesji KCD:MP wyłączone, D7: brak Lua klienta).
- **Pozostaje (następna iteracja):** przełączniki konia `horse.god_mode`/`horse.inf_stamina`/`horse.speed`
  wymagają, by framework `PlayerToggle` (obecnie operujący na `player.soul`) umiał działać na innym bycie niż
  gracz. Realna przeszkoda techniczna (nie brak API gry — V1 ma te funkcje), odłożona świadomie, nie pominięta
  po cichu. Analogicznie psy (`dog.*`) oraz pozostałe `NotImplemented` z V1 (items.own_stolen, trade.*, dice.*).
