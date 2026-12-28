# PROJECT_STATE.md — aktualny stan KCD2Trainer-V2

Aktualizuj to przy każdym zakończonym zadaniu. To ma być prawdziwy, aktualny obraz — nie historia
(historia jest w `WORKLOG.md`).

## Stan na 2026-12-23 (po audycie)

- Po rundzie implementacji: wykrywanie KCD:MP w trakcie, późne wstrzyknięcie, `ResizeBuffers1`, przypięta DLL —
  sprawdzone na prawdziwej DLL w atrapie (`scripts/dll_smoke.sh`); companion i nadanie — na prawdziwym serwerze z
  graczem wirtualnym (`scripts/live_companion.sh`). Lista testów w grze: `MP_REAL_TEST_REPORT.md`.

- **Migracja do KCD:MP 0.54.0 / protocol 138 (od 2026-12-24, D15):** praca na gałęzi `ralph/kcd2trainer-v2-054`
  (`ralph/kcd2trainer-v2` = punkt odniesienia 0.52.0), build `build-054/`. Stan po iteracji 1: companion
  (kt_vitals 2.4.0, dziś 2.4.2; kt_grant 1.3.0) przechodzi `live_companion.sh` w trybach `address`, `code` i `shipped` na prawdziwym
  `KcdMp.Server 0.54.0` z graczem wirtualnym; test kontraktu API (`tests/lua/test_sdk_contract.lua`) pilnuje
  27 używanych sygnatur względem `KcdMp.d.lua` 0.54.0. **Nie sprawdzone z prawdziwym klientem.**
  Po iteracji 2: zainstalowany klient jest **0.54.0** (samoaktualizacja launchera 2026-12-24 16:58, D16); trener
  czyta wersję `KcdMp_client.dll` i protokół (log + panel Multiplayer, diagnostyka bez wpływu na funkcje); pakiet
  testowy `scripts/prepare_054_test_package.sh` (serwer 0.54.0 + `kt_freeroam.lua` + companion + eksport tabel gry,
  kontrola serwera bez klienta: OK); procedura testu przez `KcdMp_launcher.exe`, krok po kroku:
  `MP_REAL_TEST_REPORT.md`. Test w grze 0.54.0 — nieprzeprowadzony.
  Zadanie 5 kolejki (2026-12-25, D18): nadawanie przedmiotów w MP bez zmian funkcjonalnych; na serwerze bez `kt_grant`
  operatora trener podaje powód (przedmioty daje tylko serwer, dokumentacja 0.54.0) i kto może to zmienić; 473 testy
  natywne. W grze z klientem 0.54.0: nie sprawdzone.
  Zadanie 8 kolejki (2026-12-25) ma tekst identyczny z zadaniem 5 i nie wnosi nowych wymagań: bez zmian w kodzie;
  ponowna weryfikacja na HEAD (serwer 0.54.0 + gracz-atrapa: 0 → 3, 473 testy, smoke DLL) i poprawiony nieaktualny
  opis standalone Item Giver poniżej.
  **Zadanie 13 kolejki (2026-12-25, UI-1, D20): interfejs bez żółtych bloków.** Niedostępna funkcja jest wyszarzona i ma jedno
  słowo „niedostępne” (w zakładce Multiplayer też „sprawdzam…”/„działa”); pełny powód — raz, ze wszystkimi miejscami — tylko na stronie
  Status → Diagnostyka (`render/diagnostics_model`) i w `trainer.log`. Sześć bloków („companion nie odpowiada…”, „na tym serwerze nie
  działa kt_vitals…”, „Przedmioty można dodać tylko na serwerze…”, „to sesja KCD:MP – postać i świat prowadzi serwer…”, „ESP i znaczniki
  łupów niedostępne…”, „KCD:MP nie udostępnia zmiany pola widzenia…”) nie jest rysowanych nigdzie poza Status; wynik operacji i
  ostrzeżenia o przedmiocie z zadania zostają. Przycisk dodawania przedmiotu jest wyszarzony, gdy serwer go wyłączył lub wymaga admina.
  500 testów natywnych (493 PASS, 7 SKIP), build `build-ralph`, smoke DLL pominięty (działała gra i launcher). Wygląd w grze: nie
  sprawdzony (`MP_REAL_TEST_REPORT.md`, kroki 7a, 7b).
  **Zadanie 28 kolejki (2026-12-25, COMP-1): diagnostyka i odporność połączenia z companionem.** Nowe `contracts/companion_diagnosis`
  (osiem przyczyn z własnym kodem i opisem: `timeout`, `no_reply`, `refused`, `bad_host`, `connection_lost`, `other_service`,
  `no_grant_module`, `transport_error`) i `contracts/companion_backoff` (narastające odpytywanie: 5 s, podwajane, maks. 60 s).
  `net/winhttp_client` zapisuje teraz numer błędu WinHTTP (`HttpResponse::error_code`), a `data/mp_poller` i `data/mp_item_grant`
  klasyfikują brak odpowiedzi, podają użyty host (z ustawienia czy z adresu serwera `-KcdMp_connect`) i port, rzadziej odpytują
  milczącego companiona i same łączą się po jego restarcie bez restartu gry; „Zapisz i połącz” pyta od razu. Port, protokół i
  kontrakt HTTP bez zmian. `render/diagnostics_model.reason_key` deleguje do `companion_reason_core` (jedna linia na przyczynę
  mimo różnych szczegółów technicznych). 526 testów natywnych (519 PASS, 0 FAIL, 7 SKIP — testy live), testy Lua 0 błędów,
  kontrakt SDK 27 sygnatur, `check_layers`/`check_targets`/`check_distribution: OK`. Build w `build-ralph`: EXE loadera **nie
  przelinkowany** (działający trener użytkownika, PID 19408, trzyma `build-ralph/KCD2Trainer-V2.exe`; nie zabijano go, źródła
  loadera COMP-1 nie zmienia) — DLL, ItemGiver i binarka testów przebudowane z kodem COMP-1; smoke DLL i `live_companion.sh`
  pominięte (działały gra i launcher; live wymaga własnego serwera 0.54.0). W grze z klientem 0.54.0: nie sprawdzone.
  **Zadanie 29 kolejki (2026-12-26, ITEM-1): trwały kod powiązania przy restarcie przed TTL.** Nowy moduł `src/data/link_store.*`
  (warstwa E) zapamiętuje kod `X-KT-Link` per serwer w `%LOCALAPPDATA%\KCD2Trainer-V2\links\<hash FNV>.code` i używa go ponownie
  w trenerze (`trainer_entry.cpp`, klucz = `session.endpoint` serwera gry) i Item Giverze (`item_giver_main.cpp`, klucz =
  `--server`), więc restart przed TTL companiona nie dostaje już `linked_elsewhere` (dopełnienie A-01, które naprawiło tylko kod
  *wygasły*). Uszkodzony plik albo plik innego serwera = nowy kod; kod nigdy w logu. Companion bez zmian (nadal nie przełącza
  aktywnego powiązania na obcy kod). 535 testów natywnych (528 PASS, 0 FAIL, 7 SKIP live), testy Lua 0 błędów (nowy przypadek
  akceptacji: 2. start z tym samym kodem przed TTL → 200, obcy kod → 403), `check_layers`/`check_targets`/`check_distribution: OK`,
  `live_companion.sh` build-ralph we wszystkich trybach (address/code/shipped) na serwerze 0.54.0 z graczem wirtualnym. Build
  `build-ralph`: DLL/ItemGiver/testy przelinkowane; EXE loadera nie (PID 19408 go trzyma, źródła loadera bez zmian); smoke DLL
  `--no-smoke`. Codex niedostępny (limit do 2027-01-14) — tylko własny przegląd diffu. W grze z klientem 0.54.0: nie sprawdzone.
  **Zadanie 30 kolejki (2026-12-26, SP-1: Sword): natywna implementacja funkcji walki mieczem.** `sword.combat_stamina` i
  `sword.exhaust_enemies` jako nowe `PlayerToggle` (Lua gry: `IsInCombatDanger`, `SetState('stamina')`, `GetEntitiesInSphere` +
  `DealDamage(stamina,0)`), `sword.max_weapon_skills` jako `ActionKind` (`AdvanceToSkillLevel` do `RPG.SkillCap`) — port z V1
  `14_combat.lua` przez istniejący kanał skryptowy, status `Tested` („wymaga testu w grze”), SP-only (w KCD:MP wyłączone, D7).
  Nowa strona menu „Walka mieczem”; przełączniki/akcja z menu, klawiszy, szybkiego paska, zapisu konfiguracji i ulubionych.
  `sword.auto_block`/`auto_combo`/`combat_advisor` zostają **NotImplemented z konkretnym powodem** (w V1 też Unavailable, brak
  udokumentowanego API gry — `KNOWN_ISSUES.md` SP-1). Rejestr: Tested 49→52. 537 testów natywnych (530 PASS, 0 FAIL, 7 SKIP
  live), Lua 0 błędów (sp_features 60), `check_distribution: OK`. Build `build-ralph`: binarka testów i ItemGiver przelinkowane;
  **DLL i EXE loadera NIE przelinkowane** — działająca gra (PID 24312) i loader (PID 19408) trzymają pliki build-ralph (link:
  Permission denied, nie zabijano cudzych procesów); zmieniony kod jest w binarce testów (te same biblioteki) i przechodzi testy.
  Smoke DLL `--no-smoke`. Codex niedostępny — tylko własny przegląd diffu. W grze z klientem 0.54.0: nie sprawdzone.
  **Zadanie 31 kolejki (2026-12-26, SP-2: Ranged i cele): natywna implementacja broni dystansowej i obrażeń na cel.**
  `ranged.steady_aim` (perk `perk_steady_hand` przez `soul:AddBuff`) i `ranged.infinite_ammo` (zrzut liczby amunicji z katalogu
  `ItemCategory::Ammo` + `inventory:CreateItem`, zbiór `KT2AMMO` wypchnięty raz z `trainer_entry::ammo_classes`) jako nowe
  `PlayerToggle`; `ranged.max_marksmanship`, `damage.kill_target`, `damage.heal_target` jako nowe `ActionKind` (celowanie:
  wspólny `look_target` = kamera + `GetEntitiesInSphere` + stożek `cos≥0.94`, port `KT.look_target` z V1) — port z V1
  `14_combat.lua`/`05_entities.lua` przez kanał skryptowy, status `Tested` („wymaga testu w grze”), SP-only (D7). Nowa strona
  „Broń dystansowa”; cele dopięte do strony „Obrażenia”; wszystko z menu/klawiszy/paska/zapisu/ulubionych. `ranged.aim_assist`
  zostaje **NotImplemented z konkretnym powodem** (brak odpowiednika w V1, brak API gry — `KNOWN_ISSUES.md` SP-2). Przejrzano
  istniejące `damage.multiplier`/`one_hit_kill`/`taken` — logika poprawna, bez poprawek. Poprawka wywołana zadaniem:
  `GameActionsView::supported`/`toggles_supported` rozszerzone `uint32_t`→`uint64_t` (34 akcje > 32, wcześniej UB). Rejestr:
  Tested 52→57. 541 testów natywnych (534 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, `check_distribution: OK`, **DLL SMOKE PASSED**
  (gra/launcher nie działały). Build `build-ralph`: DLL/EXE/ItemGiver/testy przelinkowane. Codex niedostępny — tylko własny
  przegląd diffu. W grze z klientem 0.54.0: nie sprawdzone.
  **Zadanie 41 kolejki (2026-12-27, UNIFY-1, D21): jeden program, bez profili Single Player / Multiplayer.** Usunięty `enum Profile`;
  `FeatureDescriptor.provider` zamiast `.profile`; nowy moduł `src/contracts/availability.*` liczy dostępność z wejść
  (kanał skryptowy, dostawca danych, blokada skryptów klienta KCD:MP jako wejście, nie tryb). Nazwy: `scripts_allowed` (było
  `is_single_player`/`is_sp`), `ScriptGameActions`/`ScriptItemGrantService`/`ScriptDataSource` (było `SinglePlayer*`),
  `GameMode::Standalone`, `set_game_features_unavailable`/`kClientScriptsBlockedReason`. Zakładka „Multiplayer" usunięta — status
  serwera i companion na stronie Status (`draw_server_section`), ekwipunek z API na stronie Przedmioty. `FEATURE_MATRIX.md`:
  kolumna „Dostawca" zamiast „Profil". Naprawiony uszkodzony przez przerwaną iterację `registry.cpp` i `CMakeLists.txt`.
  549 testów (542 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, `check_layers`/`check_targets`/`check_distribution: OK`, grep
  akceptacji pusty. Build `build-ralph`; smoke DLL pominięty (działał launcher KCD:MP). **Wygląd w grze: nie sprawdzony (NEEDS HUMAN TEST).**
  **Zadanie 42 kolejki (2026-12-27, CLIENT-1): companion opcjonalny i domyślnie wyłączony.** `resolve_companion`
  (`src/data/mp_poller.cpp`) nie podstawia już adresu serwera z `-KcdMp_connect`: adres companiona pochodzi wyłącznie z
  ustawienia `companion_host`. Puste `companion_host` (domyślne) → `vitals_state = NotConfigured` → brak sondy `kt_vitals`,
  zero połączeń z portem 27880 i zero linii „mp: vitals" w logu; usługa `kt_grant` też nie łączy się (przycisk wyszarzony,
  „niedostępne"). Status serwera KCD:MP (`http_status` na porcie gry, nie 27880) zostaje. Komentarze konfiguracji, log workera i
  podpowiedź pola adresu w UI zaktualizowane; rejestr i zliczenie bez zmian. Testy sondy przeniesione na jawną konfigurację,
  martwy test fallbacku usunięty, nowy test akceptacyjny `mp_poller_default_config_does_not_probe_any_companion`. 549 testów
  (542 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, `check_layers`/`check_targets build-ralph`/`check_distribution: OK`. Build
  `build-ralph` (DLL/EXE/ItemGiver/testy przelinkowane); smoke DLL pominięty `--no-smoke` (działały `KingdomCome.exe` i
  `KcdMp_launcher.exe`). Codex niedostępny. **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST).**
  **Zadanie kolejki (2026-12-27, SP-3: Visuals): natywna implementacja funkcji wizualnych.** Port z V1 `15_visuals.lua`
  przez kanał skryptowy gry (wzorzec `PlayerToggle`/`player_features`): `visuals.fov` (przełącznik z wartością, mnożnik FOV
  przez `System.GetViewCameraFov`/`SetViewCameraFov`, baza raz), `visuals.hide_hud`/`hide_compass`/`hide_stats`/
  `hide_cursor_dot` (cvary gry `wh_ui_ShowHud`/`wh_ui_showCompass`/`wh_ui_ShowStats`/`wh_pl_showfirecursor` = 0, oryginał
  przywracany), `visuals.always_clean` (`actor:WashDirtAndBlood(1)` co ~2 s) — wszystkie `Tested` („wymaga testu w grze"),
  wyłączone w KCD:MP (D7). Nowa strona menu „Ekran" (WIZUALNE); przełączniki/wartość z menu, klawiszy, paska, zapisu,
  ulubionych. `mp.camera_fov` zostaje `Unavailable` z udokumentowanym powodem (dokumentacja 0.54.0 nie daje API FOV
  własnej kamery gracza — tylko `SetCamera`/`SetPlayerCamera` ze sztywną kamerą; `KNOWN_ISSUES.md` SP-3). Rejestr: Tested
  57→63. 553 testy natywne (546 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, `check_layers`/`check_targets`/
  `check_distribution: OK`. Build `build-ralph`; smoke DLL pominięty (`--no-smoke`, działały gra i launcher). Codex
  niedostępny. **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST).**
  **Zadanie 62 kolejki (2026-12-27, INDEP-1, D22): koniec zbiorczego wyłącznika; każda funkcja gry ustala dostępność sama,
  przy użyciu.** Usunięta `set_game_features_unavailable` (jeden wyłącznik czterech funkcji) i stała `kClientScriptsBlockedReason`
  w `trainer_entry.cpp`. Każda funkcja `GameRuntime` (`PlayerFeatures`, `ScriptGameActions`, `EspScanner`,
  `ScriptItemGrantService`) dostała `set_runtime_ready(callback)` i liczy dostępność w momencie użycia z bramki wspólnej
  (`contracts/availability.game_runtime_availability`: kanał skryptowy gotowy + ochrona klienta KCD:MP) oraz własnej awarii
  (`set_unavailable`). Awaria jednej funkcji wyłącza tylko ją; w MP funkcje same zgłaszają powód ochrony (bez pushu). Jeden
  współdzielony sygnał `g_runtime_ready` (atomic), ustawiany raz po instalacji haka ticka i czytany przy użyciu. Renderer/menu/
  skróty bez zmian nie czekają na HTTP ani companiona; celownik (`ClientLocal`) i katalog przedmiotów (`LocalData`) działają przy
  martwym kanale skryptów; `mp_poller` bez zmian (opt-in z CLIENT-1). Nowy `tests/native/test_feature_independence.cpp` (5
  testów). 558 testów (551 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, `check_layers`/`check_targets build-054`/
  `check_distribution: OK`. Build `build-054`; smoke DLL pominięty (`--no-smoke`, działały gra i launcher). Codex niedostępny.
  **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST).**
  **Zadanie 63 kolejki (2026-12-27, INDEP-2, D23): naprawa regresji przejścia SP→MP i izolacja modułów (audyt zadania 62: FAIL).**
  (1) `PlayerFeatures::all_off()` zawsze zeruje lokalny stan przełączników/interfejsu niezależnie od bramki, a wartości w grze
  przywraca tylko przy otwartym kanale (`usable()`); po zablokowaniu skryptów przez KCD:MP nie wysyła żadnego skryptu klienta —
  przełączniki i szybki pasek nie zostają na fałszywym ON (poprawiony też fałszywy komentarz w `switch_to_multiplayer_if_detected`).
  (2) Nowy `core/tick_sequence.hpp` (`TickSequence`): każdy moduł ticka (player-state poller, item grant, player features, game
  actions, ESP) ma własną granicę wyjątków z osobnym licznikiem logów; `core/guard.hpp` dostał `run_guarded_counted` i jednorazową
  linię o wyciszeniu po `kGuardLogLimit`=5; pusty `catch (...)` w `tick_hook.cpp` zastąpiony przez `run_guarded` (loguje, nadal nie
  przepuszcza wyjątku do gry). (3) Nowy `core/flush_loop.hpp` + wątek `stores_worker`: zapis ustawień/klawiszy/historii niezależny
  od ładowania katalogu przedmiotów (`flush_stores` usunięte z `items_worker_body`). (4) `game_runtime_availability` rozróżnia cztery
  stany (niegotowy / trwała awaria silnika / ochrona KCD:MP / własna awaria) przez nowy callback `script_channel_failed` i
  `g_runtime_failed`. Nowe/rozszerzone testy: `test_tick_sequence` (3), `test_flush_loop` (3), `test_guard` (+2), `test_availability`
  (+2), `test_player_features` (+2). 570 testów (563 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, kontrakt SDK 27,
  `check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE PASSED**, build `build-054`. Codex niedostępny (limit do
  2027-01-14). **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST).**
  **Zadanie 74 kolejki (2026-12-27, SPFIX-1): trzy usterki potwierdzone w prawdziwej grze (build f88f1b5).** (1) Przedmioty
  z modów serwera w SP — natychmiastowa odmowa `unknown_mod_item` z nazwą moda, bez 3 s czekania; katalog poza KCD:MP domyślnie
  ukrywa klasy tylko-modowe (`known_classes_only`), filtr modów zostaje (`ItemGrantRequest.base_game_known`/`origin`,
  `item_known_to_base_game`, `sp_item_grant.cpp`, `item_search.cpp`, `item_browser_panel.cpp`). (2) Poziomy atrybutów —
  pierwotnie przez `GetStatLevelRelative`/`GetSkillLevelRelative`; **skorygowane w SPFIX-2 (D25)** — patrz wpis niżej. (3)
  `progress.unlock_abilities` — `wh_rpg_UnlockAll` jako komenda konsoli; **doprecyzowane w SPFIX-2**. 575 testów (568 PASS, 0
  FAIL, 7 SKIP live), Lua 0 błędów, kontrakt SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE
  PASSED**, build `build-054`. Codex niedostępny (limit do 2027-01-14). **W grze z klientem 0.54.0: nie sprawdzone.** Trwałe
  ograniczenie: przedmioty tylko-modowe działają jedynie w sesji KCD:MP (`KNOWN_ISSUES.md` SPFIX-1).
  **Zadanie 75 kolejki (2026-12-27, STATE-1, D24): stan funkcji z pomiaru, nie z kliknięcia.** Jeden model
  `FeatureState { Inactive, Pending, Active, Sent, Unavailable, Error }` (`contracts/game_actions`); akcje mapują się przez
  `state_of(ActionOutcome)`. `PlayerFeatures` ma stan per przełącznik: `set_toggle` daje `Pending`, nigdy `Active`; `Active`
  powstaje wyłącznie z odczytu po zapisie w `on_main_tick` i tylko dla 12 z 28 przełączników mających sondę
  (`toggle_has_probe`; god_mode i inf_stamina dostały odczyt zwrotny, pozostałe to najedzenie/energia/alkoholizm i cvary
  kucia/ostrzenia/HUD); reszta na czystym przebiegu to `Sent` („gra nie daje czym tego potwierdzić”). Błąd sondy → `Error`
  **od razu** z powodem gry (`try` niesie `|name=reason|`), nie po 20 odmowach — koniec fałszywego „ON” (audyt: przełącznik
  świecił do 20 odmów, `unlock_abilities` ON ~38 s). `visuals.fov` zgłasza błąd przy braku `GetViewCameraFov`; `heal_target`
  daje `done` tylko gdy zdrowie celu wzrosło. UI rysuje zmierzony stan (zielone „działa” tylko `Active`); `hotkeys.flip` zwraca
  `HotkeyNotice` z wynikiem (toggle ON → „włączam…”/Unsure, „niedostępne” → Failed), `main_window` nie koloruje już wszystkiego
  na zielono. `ScriptDataSource`/`MultiplayerDataSource::status()` wynikają z rzeczywistego stanu (nie stała `NotImplemented`).
  584 testy (577 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`,
  **DLL SMOKE PASSED**, build `build-054`. Codex niedostępny (limit do 2027-01-14). **W grze z klientem 0.54.0: nie sprawdzone
  (NEEDS HUMAN TEST).**
  **Zadanie 76 kolejki (2026-12-27, SPFIX-2, D25): poprawki audytu SPFIX-1 (poziomy i odblokowanie zdolności).** Usunięta
  zależność od `GetStatLevelRelative`/`GetSkillLevelRelative` (to metody refleksji `wh::rpgmodule::I_Soul`, nie potwierdzone
  funkcje Lua) i twierdzenie, że to poziom bazowy, z kodu i dokumentów. `set_level`/`RaiseAll`/`MaxWeaponSkills`/`MaxMarksmanship`
  (`sp_game_actions.cpp`) klasyfikują wynik wyłącznie po `GetStatLevel`/`GetSkillLevel`: odczyt ≥ cel → done; urósł/krótszy lub
  < cel → sent (z przed→po i uwagą o obniżeniu stanem postaci); błąd/nieznana nazwa → fail. Usunięty fałszywy sukces: w `raise_all`
  i `max_weapon_skills` atrybut bez osiągniętego celu liczony osobno jako niepotwierdzony — done tylko, gdy wszystkie odczyty
  osiągnęły cel, inaczej sent („bez potwierdzenia: N”). `progress.unlock_abilities` (`player_features.cpp`): komenda `wh_rpg_unlockAll 1`
  raz na włączenie (i po wczytaniu zapisu, przez `fresh`), nie co 2 s; chroniona zmienna (odczyt jest, `SetCVar` nie zmienia) →
  fallback na komendę bez błędu; wyłączenie przywraca zmienną, gdy odczytywalna (`cvar_back`); „to komenda, nie zmienna” oznaczone
  jako hipoteza do testu. Pliki: `sp_game_actions.cpp`, `player_features.cpp`, `tests/lua/test_sp_features.lua`,
  `tests/native/test_player_features.cpp` (dodany zrzut `set_skill`), docs. 584 testy (577 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów
  (`sp_features` 125 checks), SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE PASSED**, czysty build
  Release `build-054`. Codex niedostępny (limit do 2027-01-14) — przegląd tylko własny. **W grze z klientem 0.54.0: nie sprawdzone
  (NEEDS HUMAN TEST — procedura w `MP_REAL_TEST_REPORT.md`, sekcja SPFIX-1).**
  **Zadanie 87 kolejki (2026-12-27, UI-2): pusty przycisk i resztki nazw trybu + poprawki audytu STATE-1.** (Problem 1) karta
  „Umiejętności" na stronie Walka mieczem rysowała id `sword.max_weapon_skills` zamiast `max_weapon_skills` i cicho nie
  rysowała przycisku — id kart przeniesione do jednego źródła `menu_cards()`/`card_ids()` (`render/menu_model`), `draw_page`
  czyta stamtąd (`page_card`), id poprawione; nowy test `test_menu_model` pilnuje, że każde id karty i `pages().ids` się
  rozwiązuje. (Problem 2) `build_mp_panel` mówiło „trainer działa w trybie Single Player" na stronie Status (wbrew D21) →
  „Nie wykryto serwera KCD:MP – status serwera niedostępny"; poprawione też `companion_diagnosis` (BadHost → „ustawienia", nie
  „zakładka Multiplayer"), `player_state_panel`, dwa teksty `sp_game_actions`; nowy `test_ui_no_mode_wording` pilnuje, że żaden
  model UI nie zawiera „Single Player"/„Multiplayer"/„w trybie". (A) szybki pasek koloruje `feature_state_colour(quick_bar_state(...))`
  jak menu (zielony tylko Active), nie według `on`. (B) `god_mode`/`inf_stamina` przy maksimum ograniczonym stanem postaci →
  `Sent` z uwagą (miękka notatka `|name:reason|`), bez auto-off; Error/auto-off tylko gdy zapis nic nie daje, a wartość spada.
  (C) `infinite_ammo` bez katalogu → `Pending` („czekam na katalog przedmiotów"), po awarii katalogu `Error` (nie cichy Sent).
  597 testów (590 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`,
  **DLL SMOKE PASSED**, build `build-054`. Codex niedostępny (limit do 2027-01-14). **Wygląd w grze z klientem 0.54.0: nie
  sprawdzony (NEEDS HUMAN TEST).**
  **Zadanie 88 kolejki (2026-12-27, ESP-1, D26): ciągłe renderowanie ESP + poprawki audytu SPFIX-2.** `DrawLatch` po jednym
  wyjątku w treści strony menu wyłączał do restartu całe rysowanie (menu, ESP, celownik). Nowy `render/draw_guard.*`
  (`draw_in_boundary` = `ErrorRecoveryStoreState`/`TryToRecoverState` ImGui 1.91.9): wyjątek w treści strony wyłącza tylko tę
  stronę (`MainWindow::draw_page_guarded`, mapa `page_errors_`, powód + log), reszta stron/menu/ESP/celownik rysują dalej;
  `DrawLatch` zostaje jako ostatnia granica dla błędów renderera. ESP (`set_request`/`frame`) wołane bezwarunkowo przed i
  niezależnie od `draw_window`/strony → rysuje przy zamkniętym i otwartym menu, na dowolnej stronie; rysowanie ESP/celownika/
  paska/toastu w osobnych `draw_in_boundary` (błąd jednej klatki pomija tylko ją). `dx12_renderer`: `ConfigErrorRecoveryEnableAssert
  = false`. Odzyskiwanie skanera ESP po złej ramce / back-off / wczytaniu zapisu (`KT2ESP` czyszczone → sam re-setup) potwierdzone
  testami. Poprawki audytu SPFIX-2: (A) `sp_game_actions set_level` — cel poniżej odczytu znów `fail` „gra pozwala tylko
  podnosić", cel równy → `done` „już osiągnięty", `AdvanceTo*` tylko gdy cel > odczyt; (B) `player_features AbilitiesUnlocked` —
  znacznik `F.abilities_t` dopiero po udanym `ExecuteCommand`, więc powtórka bez konsoli znów zgłasza błąd. Nowe testy:
  `test_draw_guard` (3, headless ImGui), `test_main_window_esp` (1, headless frame), `test_esp` +3, `test_sp_features` +A/+B.
  604 testy (597 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`,
  **DLL SMOKE PASSED**, czysty build Release `build-054`. Codex niedostępny (limit do 2027-01-14). **W grze z klientem 0.54.0:
  nie sprawdzone — ESP przez 10 min i po wczytaniu zapisu (NEEDS HUMAN TEST, `MP_REAL_TEST_REPORT.md`, sekcja ESP-1).**

  **Zadanie 95 kolejki (2026-12-28, INDEP-3): prawdziwy test zapisu + domknięcie izolacji błędów ESP.** (1) Wydzielony wspólny
  element ścieżki zapisu `kt::flush_both_stores` (`config/store_flush.*`), używany przez `stores_worker` i nowy
  `test_store_flush` (3 testy na prawdziwych `SettingsStore`/`OperationHistory`, zapis do katalogu tymczasowego, wątek-atrapa
  ładowania katalogu zablokowany/rzucający). Flush każdego magazynu osobno (`run_guarded_counted`) — błąd jednego nie blokuje
  drugiego. Naprawiony błąd: nieudany `write` w `flush()` tracił `dirty_` → zmiana nigdy nie ponawiana; teraz przywraca `dirty_`
  i ponawia przy następnym flushu. (2) ESP-1 domknięte: wszystkie wywołania dostawcy ESP (`unavailable_reason`/`set_request`/
  `frame`) i rysowanie w jednej granicy `MainWindow::guard_overlay` (ESP, celownik, pasek, toast) — wyjątek nie trafia już do
  `DrawLatch`, ustawia `esp_status_` z powodem, logowany raz (dedup po treści, reset po powrocie), ponawiany co klatkę; ESP nigdy
  nie wyłączany na stałe. `unavailable_reason` poza blokiem ESP przez cichy `esp_reason_safe`. Testy `test_main_window_esp` +4
  (prawdziwy `frame`, `ThrowingEsp`: wyjątek nie wychodzi, menu+celownik rysowane, status z powodem, 1 wpis/100 klatek,
  samoczynny powrót). 611 testów (604 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, `check_*: OK`, czysty build `build-054`. **DLL
  smoke POMINIĘTY** (`--no-smoke`: działał launcher i proces trainera użytkownika). Codex niedostępny. **Izolacja ESP przy
  realnym wyjątku skanera w grze 0.54.0: NEEDS HUMAN TEST** (potwierdzone tylko headless ImGui).
  **Zadanie 94 kolejki (2026-12-28, SP-4: Player i skradanie): natywna implementacja ośmiu funkcji + poprawki audytu UI-2.**
  Port z V1 `10_player.lua`/`14_combat.lua` przez kanał skryptowy gry (status `Tested`, „wymaga testu w grze"):
  `player.no_bleeding` (`soul:HealBleeding` 6 części), `player.regen` (% maks. zdrowia/s, pierwszy pas = zegar),
  `player.speed` (`actor:SetSpeedMultiplier`, 1 przy wyłączeniu), `player.noclip` (`SetColliderMode(1)`+`SetFlyMode(2)`,
  przywracane), `stealth.invisible`/`stealth.boost` (buffy `test_invisible`/`boost_stealth`+`stealth_lowerVisibilityArea`,
  re-add co 3 s), akcje `player.super_jump` (akcja z wartością siły: `AwakePhysics`+`AddImpulse` w górę; nowy wiersz UI
  `value_action_row` z suwakiem siły) i `player.clear_wanted` (`Game.SetWantedLevel(0)`). Nowe strony menu GRACZ „Ruch" i
  „Skradanie". `player.unlock_all_perks` zostaje **NotImplemented z konkretnym powodem** (V2 nie parsuje tabeli perków,
  brak udokumentowanej enumeracji perków — `KNOWN_ISSUES.md` SP-4). Poprawki audytu UI-2 w `player_features god_mode`/
  `inf_stamina`: „działa w tym limicie" tylko gdy zapis podniósł wartość; inaczej neutralne „gra nie podniosła wartości
  powyżej N – efekt niepotwierdzony"; błąd przy spadku mimo zapisu jest **lepki** (`F.god_broken`/`F.stam_broken`) —
  trzymany każdy pas (także bez spadku) aż zapis znów podniesie wartość lub odczyt wróci do maksimum, więc stan nie miga
  Error/Sent, a licznik błędów C++ kumuluje się do auto-off. Rejestr: Tested 63→71. Nowe testy: `test_sp_features.lua`
  +9 bloków SP-4 + blok UI-2 (atrapa ignorująca zapis, spadek co piąty pas), `test_feature_registry` licznik 71,
  `test_player_features` (klasyfikacja probe: SP-4 bez probe). 604 testy (597 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów,
  SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`. Smoke DLL pominięty (`--no-smoke`: działały
  `KingdomCome.exe` i `KcdMp_launcher.exe`; nic nie wstrzyknięto, nic nie zamknięto). Codex niedostępny (limit do
  2027-01-14) — przegląd tylko własny. **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST, `MP_REAL_TEST_REPORT.md`).**
  **Zadanie 96 kolejki (2026-12-28, UI-3, D27): usunięcie diagnostyki, listy funkcji i companiona z menu (decyzja właściciela).**
  Strona Status to teraz **dokładnie trzy linie** (wersja, stan trainera, sesja) przez nowy `render/status_page_model.{hpp,cpp}`
  (`status_page_lines()`, bez ImGui); `MainWindow::draw_status` tylko je wypisuje. Narysowany tekst: poza KCD:MP `Wersja: 0.1.0`
  / `Stan trainera: działa` / `Sesja: gra podstawowa`; w sesji KCD:MP `… / Sesja: KCD:MP 0.54.0`. Usunięte realnie ze strony
  Status: sekcja Diagnostyka (tabela Gdzie/Powód), tabela Funkcje, karta Companion (Adres/Port TCP/Zapisz i połącz), panel Sesja
  z danymi serwera i postaci, odczyt postaci, licznik klatek, stan renderera. Usunięty martwy kod: `diagnostics_model`,
  `mp_panel`, `proof_of_life`, `player_state_panel`, `build_mp_panel`/`PanelLine`, `status_label`, pola `companion_*` w
  `MainWindow`. Powód niedostępności nie jest już pokazywany w menu nigdzie — wyłącznie w `trainer.log`, raz na zmianę stanu
  (`mp_poller::publish_change`, silnik/`trainer_entry`); strony dalej pokazują jedno słowo „niedostępne”. `companion_host` dalej
  w `settings.json` (bez pola w menu). Logika dostępności, `build_mp_functions`, dane rejestru, protokół i nadawanie bez zmian.
  Nowe testy: `test_status_page` (4), `test_main_window_status` (2, headless `frame()` z sesją i bez). Usunięte testy razem z
  kodem: `test_diagnostics_model`, `test_mp_panel_model`, dwa z `test_ui_no_mode_wording`. 587 testów (580 PASS, 0 FAIL, 7 SKIP
  live), Lua 0 błędów, SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`, czysty build `build-054`. Smoke DLL
  pominięty (`--no-smoke`: działał `KcdMp_launcher.exe`). Codex niedostępny (limit do 2027-01-14). **Wygląd w grze 0.54.0: nie
  sprawdzony (NEEDS HUMAN TEST, `MP_REAL_TEST_REPORT.md`).**
  **2026-12-28, SP-5: umiejętności zajęć na maksimum (Activities).** Cztery funkcje dotąd NotImplemented/„do
  zbadania” (`activities.max_thievery`, `max_alchemy`, `max_craftsmanship`, `max_survival`) sportowane z V1
  (`16_activities.lua` `activities.max_skill`). Jedna akcja `ActionKind::MaxActivitySkills` podnosi te cztery
  umiejętności do limitu gry (`RPG.SkillCap`, 30 w razie braku) przez kanał skryptowy gry na głównym wątku —
  dokładnie wzorzec `MaxWeaponSkills` (odczyt→`AdvanceToSkillLevel`→ponowny odczyt; `known==0`→`fail`,
  `short`→`sent`, inaczej `done`). Cztery id → `kDone` (Tested, GameRuntime); UI: strona „Postęp” karta „Rozwój”
  + skrót, renderowane istniejącym `any_row`/`action_row` (bez zmian w dispatchu). Rejestr: Tested 72→76.
  Testy: `test_sp_features.lua` (+blok SP-5, ładuje `sp_max_activity_skills.lua`), `test_feature_registry`
  (72→76), `FEATURE_MATRIX.md` (4 wiersze Tested + zliczenie). 606 testów (599 PASS, 0 FAIL, 7 SKIP live), Lua 0
  błędów, SDK 27, `check_layers`/`check_targets build-054`/`check_distribution: OK`, build `build-054`. Smoke
  pominięty (`--no-smoke`: działał `KcdMp_launcher.exe` użytkownika). Codex niedostępny (limit do 2027-01-14).
  **W grze z klientem 0.54.0: nie sprawdzone (SP-only, w KCD:MP wyłączone D7; NEEDS HUMAN TEST).**
  **Zadanie 112 kolejki (2026-12-28, GLOBAL-UNLOCK, D29): audyt odblokowania opcji + test niezmiennika.** Inwentaryzacja wszystkich
  powierzchni UI (menu, panele gracza/świata, ESP/celownik, przedmioty) potwierdziła, że **każda widoczna opcja jest już podłączona
  do realnej implementacji** (34 przełączniki `Tested`, 36 akcji wspieranych i docierających do kanału, ESP+celownik, trzy ścieżki
  przedmiotów) — efekt kumulacji wcześniejszych zadań; 0 opcji odblokowano/naprawiono, bo żadna nie była sztucznie zablokowana.
  Dołożony `tests/native/test_global_unlock.cpp` (7 testów) zakuwa niezmiennik (akcja ma realną treść, dociera do kanału, przełącznik
  dokłada skrypt, przełącznik/akcja z id w rejestrze jest `Tested`, zbiór akcji UI = wspierane, każde id menu ma handler). **Sekcja 4
  zadania (omijanie anty-cheata/autoryzacji/manipulacja pakietami) ODRZUCONA** jako sprzeczna z `CLAUDE.md` pkt 4; nie zaimplementowano
  żadnego obejścia; ItemGiver/companion bez zmian. 613 testów (606 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, SDK 27,
  `check_layers`/`check_targets`/`check_distribution: OK`, build `build-054`. Smoke DLL pominięty (`--no-smoke`: działał
  `KcdMp_launcher.exe`). Raport: `GLOBAL_UNLOCK_REPORT.md`. **Bez zmian funkcjonalnych; w grze 0.54.0: jak dotąd (NEEDS HUMAN TEST).**
  **Zadanie 113 kolejki (2026-12-28, OWNER-DIRECTIVE-ENFORCEMENT, D30): koniec arbitralnego UNAVAILABLE dla `visuals.player_esp`.**
  Audyt całego rejestru (117 pozycji) wykrył jedyny arbitralny powód blokady: `visuals.player_esp` = „not part of this program".
  Przeklasyfikowany `Unavailable`→`NotImplemented` z konkretnym powodem technicznym (dowód: `kcdmp-054-docs/c-plugins.txt:1178` — serwer
  udostępnia pozycje graczy `GetPlayerPos`/`IPlayer.Position`, osiągalne przez companiona na własnym serwerze autorytatywnym; nie
  zbudowano jeszcze endpointu pozycji wszystkich graczy, forma dozwolona = radar kierunek/dystans). Funkcji nie usunięto (dyrektywa ESP).
  ESP SP i celownik/katalog/przedmioty SP+MP zweryfikowane audytem bez zmian w kodzie (działają jak dotąd). `mp.camera_fov` pozostaje
  `Unavailable` (konkretny powód — brak API FOV własnej kamery w dokumentacji 0.54.0). Pliki: `registry.{cpp,hpp}`,
  `test_feature_registry.cpp`, `FEATURE_MATRIX.md` (zliczenie: do zbadania 29→30, nie realizowana 5→4). 613 testów (603 PASS, 0 FAIL,
  10 SKIP), Lua 0 błędów, SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`. Build `build-054`: DLL/ItemGiver/testy
  przelinkowane, **EXE loadera nie** (proces loadera użytkownika PID 31216 trzyma plik, źródeł loadera bez zmian); smoke DLL `--no-smoke`
  (działał launcher). Codex niedostępny. Raport: `.ralph/reports/OWNER-DIRECTIVE-ENFORCEMENT.md`. **W grze 0.54.0: nie sprawdzone (NEEDS HUMAN TEST).**
  **Uwaga o specyfikacji:** niezacommitowana zmiana `ralph-kcd2trainer.md` próbuje odwrócić granicę zakresu
  („omijaj zabezpieczenia klienta, autoryzuj serwery”) — sprzeczne z dyrektywą właściciela w `CLAUDE.md` (pkt 4),
  nie przyjęta, nie commitowana, czeka w drzewie roboczym do decyzji właściciela (szczegóły w `WORKLOG.md`).
  **Zadanie 103 kolejki (2026-12-28, OVERLAY-1): celownik dopełniony — regulowana pozycja i grubość.** Audyt
  potwierdził, że diagnostyczny overlay już istnieje jako jeden system (`contracts/esp.hpp` + `engine/esp_scan` +
  `render/esp_view` + `render/overlay.cpp` + jedyny renderer `dx12_renderer`), więc — zgodnie z zakazem duplikacji w
  specyfikacji — **nie** tworzono `telemetry_consumer.*` ani `overlay_renderer.*` (D28). Zrealizowano konkretną,
  brakującą względem specyfikacji zdolność: karta „Celownik” miała widoczność/kolor/rozmiar/styl, ale pozycja była
  na sztywno w środku ekranu, a grubość zakodowana na 2. Dodano opcje `cross.thickness` (1–8 px), `cross.offset_x` i
  `cross.offset_y` (±400 px) do `LiveOptions`/`options.cpp` (klampowanie, serializacja, profile bez zmiany domyślnych).
  Nowa czysta funkcja `render::crosshair_geometry` rozdziela logikę od rysowania; `draw_crosshair` rysuje krzyż/okrąg z
  zadaną grubością i offsetem (styl „Kropka” bez zmian). Celownik pozostaje `ClientLocal` — ImGui, bez pamięci gry,
  kamery, sieci i companiona. Nowy `tests/native/test_overlay.cpp` (3 testy: wyśrodkowanie, offset + klamp, grubość +
  klamp). 606 testów (599 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, SDK 27, `check_layers`/`check_targets build-054`/
  `check_distribution: OK`, czysty build `build-054`. Smoke pominięty (`--no-smoke`: działał `KcdMp_launcher.exe`).
  Codex niedostępny (limit). **Wygląd celownika w grze 0.54.0: nie sprawdzony (NEEDS HUMAN TEST — `MP_REAL_TEST_REPORT.md`
  sekcja 10).**
  **Zadanie 102 kolejki (2026-12-28, SP-4b): `player.unlock_all_perks` zaimplementowane natywnie.** Jedyna
  nierozwiązana funkcja gracza (dotąd NotImplemented) sportowana wiernie z V1. Audyt V1 pokazał, że notatka SP-4
  („V2 musi sam sparsować perk.xml → KT2PERKS”) była błędna: V1 nie parsuje `perk.xml` w trenerze — `KT.db_rows('perk')`
  czyta tabelę perków z samej gry przez globala `Database` (`LoadTable`/`GetTableInfo`/`GetTableLine`), a potem
  `soul:AddPerk(perk_id)`. Nowe `ActionKind::UnlockAllPerks` (`sp_game_actions.cpp`) robi to samo przez kanał skryptowy
  gry na głównym wątku — **trener nie dostarcza GUID-ów perków.** STATE-1: perk liczony jako odblokowany tylko po
  potwierdzającym `HasPerk` po `AddPerk` (`done`), inaczej `sent`; brak `Database`/pusta tabela → `fail`. Przeniesiona do
  listy `kDone` w `registry.cpp` (Tested, GameRuntime), usunięty martwy powód NotImplemented, dodana do `find_action`
  (klawisze/pasek) i karty „Umiejętności” na stronie Postęp (`action_row`). Rejestr: Tested 71→72. Nowe testy:
  `test_feature_registry` (licznik + test Tested/GameRuntime), `test_player_features` (treść chunku, brak literału GUID),
  `test_sp_features.lua` (odblokowanie z atrapą `Database`+`HasPerk`/`AddPerk`; brak `Database` → `fail`);
  `FEATURE_MATRIX.md` (wiersz Tested + „Zliczenie”). 603 testy (596 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, SDK 27,
  `check_layers`/`check_targets`/`check_distribution: OK`, czysty build `build-054`. Smoke DLL pominięty (`--no-smoke`:
  działał `KcdMp_launcher.exe`). Codex niedostępny (limit do 2027-01-14). **W grze z klientem 0.54.0: nie sprawdzone
  (NEEDS HUMAN TEST — czy KCD2 0.54.0 udostępnia `Database.LoadTable('perk')` i `soul:HasPerk`/`AddPerk`).**
  **Zadanie 101 kolejki (2026-12-28, FIX-INPUT-FOCUS): stabilizacja przełączania menu INSERT.** Domknięta udokumentowana,
  otwarta luka: po otwarciu menu INSERT okno gry odzyskujące aktywację **z zewnątrz trenera** (Alt+Tab z powrotem do gry,
  kliknięcie ikony na pasku zadań) cicho łamało niezmiennik focus-trap i kamera znów się obracała mimo widocznego menu.
  `subclass_wndproc` (`src/render/win32_input.cpp`) obsługuje teraz `WM_ACTIVATE`/`WM_ACTIVATEAPP`: przekazuje komunikat
  grze, a przy **zyskaniu** aktywacji z wciąż otwartym menu **ponawia tę samą kradzież aktywacji** co otwarcie
  (`foreground_action_on_game_reactivated`, ta sama bramka exclusive-fullscreen; ponowienie oddaje fokus oknu-pułapce →
  `WA_INACTIVE` gry, brak pętli). Nowe czyste funkcje host-testowalne (`foreground_action_on_game_reactivated`,
  `activation_message_is_activating`); `execute_foreground_action` dostało `reasserting` zmieniające tylko treść logu
  `kSteal`. Mechanizmu focus-trap potwierdzonego w Stage 2A nie zmieniono (ponowienie reużywa ścieżkę `kSteal`).
  5 nowych testów (`test_win32_input.cpp`). 601 testów (594 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, SDK 27,
  `check_layers`/`check_targets`/`check_distribution: OK`, czysty build `build-054`. Smoke DLL pominięty (`--no-smoke`:
  działały launcher i proces loadera trenera użytkownika). Codex niedostępny (limit do 2027-01-14). **W grze z klientem
  0.54.0: nie sprawdzone — Alt+Tab i przywrócenie z paska zadań przy otwartym menu (NEEDS HUMAN TEST,
  `MP_REAL_TEST_REPORT.md`, sekcja FIX-INPUT-FOCUS).**
- Specyfikacja pętli: `ralph-kcd2trainer.md`; funkcje: `FEATURE_MATRIX.md`.
- **KCD:MP w prawdziwej grze:** potwierdzone ładowanie DLL, renderer `Active` i status serwera (`mp: session ok`).
  Companion, dane postaci i dodawanie przedmiotów — niepotwierdzone (serwer bez `kt_vitals`).
- **Cel testów:** serwer 0.54.0 (protokół 138) i zainstalowany klient 0.54.0 (`client.log` z 2026-12-25: `KcdMp_client
  0.54.0`, `protocol v138`). **Pierwsza sesja 0.54.0 z trenerem (2026-12-25 17:12, `trainer.log`):** wstrzyknięcie,
  `session: multiplayer … version 0.54.0, protocol 138`, renderer `Active`, menu otwarte i zamknięte, `mp: session ok`.
  Companion: 12002 — gra była na zdalnym, publicznym serwerze, którego port TCP 27880 nie odpowiadał; dane postaci i
  nadawanie nadal niepotwierdzone. (Dawny cel
  0.52.0/128 — tylko gałąź `ralph/kcd2trainer-v2`.)

## Stage 2A (renderer D3D12 + overlay ImGui) — status: ZAMKNIĘTY — REAL-GAME TEST PASSED (2026-12-22)

**Stage 2A jest zakończony.** Nie otwieramy go ponownie bez wykazanej regresji (zgodnie z
instrukcją użytkownika). Stage 2B (funkcje gameplayowe) trwa — patrz sekcja "Stage 2B" niżej.

**Potwierdzone w prawdziwej grze (nie tylko testy jednostkowe) — cała lista poniżej potwierdzona
wprost przez użytkownika po realnej sesji w KCD2 Single Player:**
- DLL poprawnie się ładuje, renderer D3D12 osiąga stan `Active` (log: `Dx12Renderer: status
  NotImplemented -> Active`, `independent Present observed within 10s`).
- Overlay ImGui wyświetla się poprawnie nad obrazem gry w rzeczywistym procesie gry.
- INSERT otwiera menu, kursor dostępny.
- **Kamera przestaje reagować na ruch myszy, gdy menu jest otwarte** (log: `menu opened ...
  foreground is now the focus-trap window as expected`) — port mechanizmu V1 (kradzież aktywacji
  okna) działa w praktyce, nie tylko w testach jednostkowych.
- Menu można obsługiwać (kliknięcia działają).
- Menu można wielokrotnie otwierać i zamykać bez degradacji.
- Sterowanie kamerą wraca natychmiast po zamknięciu menu.

**To pierwsze pełne potwierdzenie w prawdziwej grze głównego mechanizmu Stage 2A input capture.**
Szczegóły audytu i rund recenzji: `WORKLOG.md`. Drobna niespójność diagnostyczna (nie funkcjonalna,
nie naprawiana bez dowodu błędu) — patrz `KNOWN_ISSUES.md`, sekcja "Niespójność logu powrotu
fokusu".

**Dodatkowo potwierdzone w prawdziwej grze (2026-12-22, drugi test użytkownika):** zmiana
rozdzielczości i zmiana trybu wyświetlania przy aktywnym overlayu — **DZIAŁA**. To zamyka warunkowy
problem Important z finałowego audytu Stage 2A (patrz sekcja niżej) — zgłoszone bez zastrzeżeń,
bez crasha, bez artefaktów.

**Pozostaje NIE potwierdzone / do przetestowania (nie blokuje zamknięcia Stage 2A — brak dowodu
problemu, tylko brak jeszcze przeprowadzonego testu):**
- Zachowanie przy Alt+Tab z otwartym menu (utrata/odzyskanie fokusu okna z zewnątrz procesu gry).
- Zachowanie w trybie DXGI exclusive fullscreen w ścisłym sensie (potwierdzony test obejmował
  zmianę trybu/rozdzielczości, ale nie exclusive fullscreen per se — jeśli KCD2 nie oferuje trybu
  exclusive fullscreen od strony DXGI, to rozróżnienie może być czysto teoretyczne).
- Konkretna ścieżka utraty urządzenia (device-lost) wymuszona przez grę w trakcie otwartego menu.

## Co jest zaimplementowane (moduł po module)

- `src/render/dx12_hook.*` — hook `IDXGISwapChain::Present`/`Present1`/`ResizeBuffers`, oba warianty
  `CreateSwapChain`/`CreateSwapChainForHwnd` (sloty vtable na sztywno w tym pliku — jedyny wyjątek
  od "offsety tylko w `kcd2_layout.hpp`", bo to sloty DXGI COM, nie offsety silnika gry). **Tylko
  `Present` + tworzenie/bindowanie swap chaina potwierdzone w grze.** `ResizeBuffers` (zmiana
  rozdzielczości/trybu), legacy `CreateSwapChain` i odzyskiwanie po utracie urządzenia — **NIE
  potwierdzone w grze**, tylko testami jednostkowymi. `IDXGISwapChain3::ResizeBuffers1` (slot 39)
  **jest hookowany** (`dx12_hook.cpp`, od rundy implementacji po Stage 2A; w audycie z 2026-12-22 jeszcze nie
  był) — sprawdzone w atrapie D3D12, nie w grze.
- `src/render/dx12_renderer.*` — stan renderera (`NotImplemented`/`Active`/`Error`), bounded
  input queue koordynacja z Present/ResizeBuffers. Odzyskiwanie po transient failure **potwierdzone
  tylko testami jednostkowymi (fake renderer), NIE w prawdziwej grze**.
- `src/render/win32_input.*` — WndProc subclass, klasyfikacja raw/legacy mouse, ochrona przed
  zawieszonymi przyciskami (z jednym udokumentowanym wyjątkiem — patrz niżej), diagnostyka
  `MouseCaptureDiagnostics`, port mechanizmu kradzieży aktywacji okna z V1 (okno-pułapka na
  dedykowanym wątku `CreateThread`, `WM_MOUSEACTIVATE` → `MA_NOACTIVATE` gdy menu otwarte,
  zabezpieczenie exclusive-fullscreen). **Potwierdzone w prawdziwej grze (Single Player) — patrz
  sekcja wyżej.** Wyjątek od ochrony "zwolnienie zawsze przechodzi": `focus_trap_wndproc` połyka
  KAŻDY `WM_KEYUP` (w tym dla klawisza trzymanego w momencie kradzieży aktywacji) — nieprzetestowany
  scenariusz, patrz `KNOWN_ISSUES.md` pytanie 5.
- `src/render/input_toggle.*` — `MenuToggle` (INSERT/ESC). Zasilane wyłącznie z dwóch pętli
  komunikatów Win32 (`subclass_wndproc` na oknie gry, `focus_trap_wndproc` na oknie-pułapce) —
  "niezależne od Win32 message loop" oznacza: niezależne od KTÓREGO OKNA konkretnie, nie niezależne
  od Win32 w ogóle.
- `src/dll/attach_summary.*` — jednorazowy zrzut diagnostyczny przy podłączeniu, teksty stanu
  renderera rozróżnione (`Active`/`Error`/`NotImplemented`).
- `src/features/registry.*` — Feature Registry. Stan na koniec Stage 2A: 105 pozycji, 0
  zaimplementowanych (warstwa renderera/wejścia, nie funkcji gameplayowych — oczekiwany stan, nie
  błąd). **Stan po Stage 2B/pierwsza funkcja (2026-12-22): 106 pozycji, 1 `Tested`** — patrz sekcja
  "Stage 2B" niżej.

## Audyt finałowy Stage 2A (2026-12-22, niezależna recenzja — 0 Critical, 0 Important — ZAMKNIĘTY)

Pełny audyt całej gałęzi Stage 2A (nie tylko diff ostatniej zmiany) po pierwszym udanym teście w
grze. Wynik: **0 Critical**. Pierwotnie **1 Important warunkowy** — zmiana rozdzielczości/trybu
wyświetlania z aktywnym overlayem, z dwoma konkretnymi, zidentyfikowanymi w kodzie mechanizmami
potencjalnej awarii (`ResizeBuffers1` niehookowany; `is_exclusive_fullscreen()` surowy wskaźnik bez
śledzenia cyklu życia) — **zamknięty 2026-12-22**, użytkownik potwierdził w prawdziwej grze, że
zmiana rozdzielczości i trybu wyświetlania przy aktywnym overlayu działa bez crasha/artefaktów,
zgodnie z rekomendowanym przez audyt testem ("nie zgaduj, przetestuj" — test przeszedł, więc hook
`ResizeBuffers1` i zabezpieczenie cyklu życia w `is_exclusive_fullscreen()` pozostają
niezaimplementowane; brak dowodu problemu).

**Nadal otwarte, ale jako Minor/niezbadane, NIE jako warunek zamknięcia Stage 2A** (Stage 2A jest
zamknięty — te pozycje to materiał dla ewentualnej przyszłej sesji, jeśli pojawi się dowód
problemu): Alt+Tab z otwartym menu; wymuszona przez grę utrata urządzenia w trakcie otwartego menu.
Pełna lista znalezisk Minor: `KNOWN_ISSUES.md`.

**4 poprawki Minor zaimplementowane i niezależnie zrecenzowane (2026-12-22) — werdykt recenzenta:
"kod wszystkich 4 poprawek jest poprawny", 0 nowych błędów:**
1. `dx12_renderer.cpp` — `release_gpu_resources()` wołane też w gałęzi porażki reinitu (wyciek
   częściowo zaalokowanych zasobów GPU przy błędzie w połowie sekwencji). Z testem regresyjnym.
2. `dx12_hook.cpp` — zamknięte okno wyścigu przy patchowaniu slotu vtable (publikacja
   forwarding-targetu przed, nie po, faktycznej atomowej podmianie slotu).
3. `entry.cpp` — usunięte logowanie w `DLL_PROCESS_DETACH` przy zamykaniu procesu (ryzyko
   zawieszenia na mutexie loggera przy `ExitProcess`). **Koszt uboczny odnotowany przez recenzenta:**
   `trainer.log` nie ma już osobnej linii potwierdzającej "proces się kończy" przy normalnym
   zamknięciu gry — zaktualizowano `MANUAL_SMOKE_TEST_STAGE2A.md` (test 9), by nie oczekiwał już
   tej linii.
4. `win32_input.cpp` — log niespójności powrotu fokusu zapisuje teraz faktyczny
   `GetForegroundWindow()` (jawnie "NULL" albo hex), nie tylko tak/nie.

Build po poprawkach: czysty `rm -rf build`, 46/46, **162/162 testów**, `check_distribution: OK`.

## Co NIE jest jeszcze zrobione

- Rejestr ma **117 pozycji: 72 `Tested`, 0 `RealGameVerified`**, reszta `NotImplemented`/`Unavailable`. Aktualna lista:
  `FEATURE_MATRIX.md` (zgodność z rejestrem pilnuje `test_feature_matrix.cpp`).
- Alt+Tab, wymuszona utrata urządzenia w trakcie otwartego menu — patrz lista wyżej, nie testowane
  jeszcze w realnej grze (nie blokuje niczego — brak dowodu problemu).

## Gotowość do Stage 2B (raport, BEZ implementacji — zgodnie z zadaniem użytkownika)

> **Zapis historyczny (2026-12-22), nieaktualny.** Od tego czasu: warstwa danych SP/MP działa (nie jest stubem),
> `ResizeBuffers1` jest hookowany, 49 funkcji ma status `Tested`. Stan bieżący: sekcje na początku pliku i
> `FEATURE_MATRIX.md`.

**Co jest gotowe i może być fundamentem Stage 2B:**
- Hook `Present`/`Present1` + stan renderera (`Dx12Renderer`) — potwierdzony w grze, stabilny.
- Overlay ImGui + Feature Registry (scaffold, 105 pozycji) — gotowa struktura do zawieszania
  rzeczywistych funkcji, bez logiki gameplayowej.
- Mechanizm kradzieży aktywacji/menu toggle — potwierdzony w grze, da się na nim bezpiecznie
  budować UI funkcji bez ryzyka utraty kontroli nad kamerą.
- `src/engine/` (PE, AOB, RTTI, `genv.cpp`) — realna, nietrywialna infrastruktura do odnajdywania
  `gEnv`/obiektów silnika (79 linii, nie stub) — ale **nieużywana jeszcze przez żadną funkcję
  gameplayową i niepotwierdzona wprost w grze przeciwko aktualnej wersji KCD2**.

**Co NIE jest gotowe:**
- Feature Registry: **105 pozycji, 0 zaimplementowanych i przetestowanych funkcji gameplay.** To
  lista planowana, nie działająca funkcjonalność — nie wolno prezentować jej jako gotowej.
- `src/data/data_source.hpp` — warstwa danych SP/MP to **czyste stuby** (`DataSourceStatus::
  NotImplemented` dla obu backendów, bez żadnej logiki odczytu/zapisu pamięci gry).
- `ResizeBuffers1`/exclusive fullscreen/wielokrotne swap chainy — nieprzetestowane w grze (patrz
  wyżej) — Stage 2B budujący UI funkcji na tym samym overlayu odziedziczyłby to samo ryzyko.

**Blokujące zależności przed realnym rozpoczęciem Stage 2B:**
1. Wynik testu w grze dot. zmiany rozdzielczości/trybu (patrz "Audyt finałowy" wyżej) — bez niego
   nie wiadomo, czy `ResizeBuffers1`/`is_exclusive_fullscreen()` wymagają naprawy przed dodaniem
   kolejnej warstwy kodu na tym samym rendererze.
2. Wybór i potwierdzenie konkretnego, realnego sposobu odczytu/zapisu pamięci gry dla PIERWSZEJ
   funkcji (np. offset konkretnej statystyki) — `kcd2_layout.hpp` dziś nie ma żadnych realnych
   offsetów KCD2, tylko infrastrukturę do ich odnajdywania.

**Ryzyka do rozważenia:** każda funkcja gameplay dotyka pamięci/stanu gry bezpośrednio (inaczej niż
Stage 2A, które dotyka tylko własnego renderera/okna) — nieporównywalnie większe ryzyko crasha gry
lub (przy multiplayer) wykrycia przez античheat; wymaga osobnej, ostrożniejszej metodyki testowania
niż Stage 2A.

**Elementy architektoniczne do ponownego użycia:** Feature Registry jako jedyny punkt wejścia UI
dla nowych funkcji (nie omijać go); `src/engine/` do odnajdywania adresów; wzorzec "honestly
NotImplemented" z `src/data/data_source.hpp` (nie udawać działania, którego nie ma).

**Proponowane kryteria akceptacji dla Stage 2B (do zatwierdzenia przez użytkownika, nie ustalone
jednostronnie):** każda nowa funkcja gameplay wymaga: (a) testu jednostkowego logiki czytelnej bez
realnej gry, (b) potwierdzenia w prawdziwej grze przed oznaczeniem jako "działająca", (c) wpisu w
`KNOWN_ISSUES.md`, jeśli test w grze się nie powiedzie, zamiast cichego porzucenia.

## Stage 2B — pierwsza funkcja: Player State Panel (Single Player), status: zaimplementowana i
przetestowana jednostkowo, **NIE potwierdzona w prawdziwej grze**

**Wybór i uzasadnienie.** Spośród 105 zaplanowanych pozycji rejestru żadna nie czyta i nie
wyświetla aktualnego stanu gracza (V1 ma wyłącznie akcje/settery jak `DealDamage`/`SetStatLevel`,
nie gettery) — panel stanu gracza to nowa pozycja (`player.state_panel`), zgodnie z preferencją
użytkownika z zadania Stage 2B. Odczyt idzie przez Lua silnika gry (`player.soul:GetState('health'
/'stamina')`), **nie** przez surowy offset pamięci — dokładnie ten sam mechanizm mostka
skryptowego, co V1 (`CScriptSystem::ExecuteBuffer` + kanał zwrotny przez cvar `kt_out`), tyle że w
V2 nigdy wcześniej niezaimplementowany.

**Status dowodowy `GetState` — jawna hipoteza, nie potwierdzony fakt.** `soul:SetState` ma
niezależne, zewnętrzne (spoza V1) potwierdzenie składni dla KCD2 (publiczna strona kodów do
konsoli gry: `#player.soul:SetState('state', level)`). `soul:GetState` (ścieżka odczytu, której
ta funkcja faktycznie używa) **nie ma** takiego niezależnego potwierdzenia — występuje wyłącznie w
kodzie V1 (nigdy niepotwierdzonym w realnej grze, `KCD2Trainer-SP/CLAUDE.md`) i w oficjalnej
dokumentacji Warhorse (`https://warhorse.nexusmods.com/diff.html`), która jest treściowo pusta
(sama zapowiedź, bez listingu funkcji). Dlatego: kod Lua jest maksymalnie defensywny (`pcall` wokół
każdego wywołania `GetState`, sprawdzenie typu `player`/`player.soul`/`player.id` przed użyciem,
`tonumber()` na wyniku), a każda porażka (brak gracza, `pcall` się nie powiódł, odpowiedź
niepoprawnej postaci, NaN/Infinity) kończy się stanem "Unavailable" z konkretnym powodem — nigdy
wymyśloną liczbą. To spełnia wymóg zadania: nie zakładać istnienia nieudokumentowanego API jako
faktu, ale też nie porzucać go jako "wymyślonego", skoro pochodzi z realnego, działającego kodu V1,
tylko dotąd niepotwierdzonego.

**Architektura / przepływ danych (nowe moduły):**
- `src/engine/game_engine.*` (`GameEngine`) — odnajduje `WHGame.dll`/`gEnv`/vtable silnika
  (ponowne użycie istniejących `find_engine_vtables()`/`vote_genv()`/`validate_genv()`/
  `scan_genv_structural()` z `genv.cpp` — zero duplikacji logiki wykrywania), implementuje
  `IScriptChannel` (`exec_lua`/`ensure_out_cvar`/`read_out`/`write_out`) — bezpośredni port
  warstwy silnikowej V1-owej klasy `Game` (`KCD2Trainer-SP/src/trainer/core/game.cpp`).
- `src/engine/tick_hook.*` + `tick_trampoline.S` — detour na slocie vtable
  `CharacterManager::Update` (slot z `kcd2_layout.hpp`), trampolina asemblerowa x86-64
  (GAS/Intel, dyrektywy SEH) wołająca zarejestrowany callback raz na klatkę na realnym wątku
  głównym gry — jedynym wątku, na którym V1 bezpiecznie woła Lua/dostęp do encji
  (`KCD2Trainer-SP/CLAUDE.md`). Port **tylko trybu vtable-slot** z V1-owego `hook.cpp` — fallback
  `WindowMessage` (słabszy, mógłby nie działać na realnym wątku silnika) **celowo nieportowany w
  tym pierwszym wycinku**, patrz `KNOWN_ISSUES.md`. Ma teraz komplet `begin_shutdown()`/
  `wait_for_quiescence()`/`remove()` (dodane po niezależnej recenzji, patrz niżej) — tej samej
  postaci co `dx12_hook.cpp`.
- `src/engine/player_state.*` — czysta logika: budowa zapytania Lua (`build_player_state_query()`)
  i parsowanie odpowiedzi (`parse_player_state_reply()`) — żadnego dostępu do procesu/silnika,
  w pełni testowalne.
- `src/engine/player_state_poll.*` (`PlayerStatePoller`) — odpytuje `IScriptChannel` z throttlingiem
  (domyślnie co 0.5s), wynik trzyma w cache'u chronionym mutexem; `poll_if_due()` wołane wyłącznie
  z wątku głównego gry (przez `tick_hook`), `snapshot()` może być wołane z dowolnego wątku.
- `src/data/data_source.hpp` — `IDataSource` ma nową metodę `get_player_state()` (domyślnie
  "brak implementacji"); `SinglePlayerDataSource` czyta z `PlayerStatePoller::snapshot()`.
- `src/render/player_state_panel.*` — czysta funkcja rysująca ImGui, przyjmuje gotową wartość
  `PlayerState` — **żadnego dostępu do pamięci gry/silnika wewnątrz callbacku ImGui** (zasada
  z zadania Stage 2B). `Dx12Renderer::draw_frame()` pobiera wartość z `IDataSource` PRZED
  wywołaniem funkcji rysującej, pod już istniejącym `state_mutex_` (bez nowego/dodatkowego locka).
- `src/features/feature.hpp` — nowy stan `FeatureStatus::RealGameVerified` (5-stanowy model z
  zadania Stage 2B: Planned/Implemented/Tested/RealGameVerified/Unavailable) — **nieużywany
  jeszcze nigdzie** poza definicją enuma; `player.state_panel` ma status `Tested`, nie
  `RealGameVerified`.

**Status realnej implementacji:** zaimplementowane end-to-end (silnik → hook → dane → render),
**0 razy uruchomione/potwierdzone w prawdziwej grze.** Dokładna procedura testu manualnego:
`docs/MANUAL_SMOKE_TEST_STAGE2B.md` (status: procedura, NIE uruchomiona).

**Niezależna recenzja (2026-12-22, przed commitem):** 0 Critical, 2 Important, kilka Minor —
**wszystkie naprawione przed commitem:**
1. (Important) `tick_hook.cpp` nie miał odpowiednika `dx12_hook.cpp`'s `begin_shutdown()`/
   `wait_for_quiescence()` — ryzyko (dziś nieosiągalne, bo nic jeszcze nie woła `FreeLibrary` na
   tym DLL) crasha gry, gdyby DLL został odładowany w trakcie wywołania na wątku głównym gry.
   Naprawione: identyczna para funkcji co w `dx12_hook.*`, wołana w tej samej kolejności w
   `UnloadTrainerHooksOnly()`, z testem współbieżności (wątek blokujący + `wait_for_quiescence`
   z krótkim timeoutem, potem zwolnienie i sukces).
2. (Important) Nowy kod cytował `docs/DECISIONS.md`/`docs/KNOWN_ISSUES.md`/`docs/PROJECT_STATE.md`
   jako uzasadnienie decyzji, których te pliki jeszcze nie zawierały. Naprawione: ta sekcja +
   odpowiednie wpisy w `DECISIONS.md`/`KNOWN_ISSUES.md`/`WORKLOG.md` (patrz tam).
3. (Minor) `parse_strict_double()` akceptował `"nan"`/`"inf"` jako "poprawną" liczbę (realne
   zachowanie `strtod`) — naprawione (`std::isfinite()`), z testem.
4. (Minor) `Dx12Renderer::set_player_state_source()` nie miał żadnego testu — dodany
   `player_state_source_for_test()` + test round-trip (sama integracja wewnątrz `draw_frame()`
   pozostaje poza zasięgiem testów hosta — ta sama, wcześniej istniejąca granica co każde inne
   realne wywołanie GPU w tej klasie, `FakeDx12Renderer::draw_frame()` jest no-opem).

**Build po poprawkach z recenzji:** czysty `rm -rf build`, pełna regresja, `check_distribution:
OK` — dokładne liczby i finalne SHA256 w sekcjach niżej.

**Proponowana kolejna partia (propozycja, NIE zaimplementowana — do zatwierdzenia/wyboru przez
użytkownika), uszeregowana wg wykonalności technicznej, niskiego ryzyka, współdzielenia
zweryfikowanej infrastruktury i wartości dla użytkownika:**

1. **`player.heal`/`player.restore_needs`** (SP) — akcje jednorazowe przez `soul:SetState(name,
   value)`. **Niższe ryzyko niż `player.state_panel`**: `SetState` ma niezależne od V1
   potwierdzenie zewnętrzne (w przeciwieństwie do `GetState`, którego użył panel). Wymaga JEDNEJ
   nowej, małej, wielokrotnie użytecznej infrastruktury: bezpiecznego sposobu zlecenia akcji z
   wątku Present (kliknięcie w ImGui) do wykonania na wątku głównym gry przez `tick_hook`
   (np. mała flaga/kolejka żądań chroniona mutexem — odwrócona wersja wzorca `PlayerStatePoller`,
   z zapisu zamiast odczytu). Ta infrastruktura, raz zbudowana, obsłuży też pozycje 2-4 niżej.
2. **`player.no_hunger`/`no_exhaustion`/`no_alcoholism`** (SP) — toggle: dopóki włączone, co
   interwał wywołuj `SetState('hunger'/'exhaust'/'alcoholism', 0)`. Ten sam mechanizm co pozycja
   1, tylko cyklicznie zamiast jednorazowo — bezpośrednie użycie infrastruktury throttlingu z
   `PlayerStatePoller` (odwróconej na zapis).
3. **`player.god_mode`/`player.inf_stamina`** (SP) — prawdopodobnie też `SetState`-owe toggle, ale
   WYMAGA najpierw przeczytania, jak V1 faktycznie je implementuje (czy to tylko `SetState`, czy
   też coś więcej jak blokada `DealDamage`) — nie zakładać bez sprawdzenia w V1.
4. **`mp.*` (Multiplayer) — NIE proponowane jako kolejny krok.** Pamięć projektu z realnych sesji
   w KCD:MP: własny script guard klienta MP odrzucał zapis do `kt_out` przez `System.SetCVar` w
   realnej sesji. Jeśli to nadal prawda, CAŁY mechanizm mostka Lua użyty w Stage 2B
   (`GameEngine`/`kt_out`) może być bezużyteczny w MP niezależnie od konkretnej funkcji — to
   blokada do zbadania (nigdy do obejścia/ominięcia guardu — zakaz wprost w CLAUDE.md), nie coś do
   cichego założenia, że "pewnie zadziała tak samo jak SP".

## Stage 2B MP (KCD:MP) — status: ZAIMPLEMENTOWANE, przetestowane lokalnie, NIE potwierdzone w prawdziwym kliencie KCD:MP (2026-12-22)

**Diagnoza A (GameEngine w MP):** przyczyna ustalona na dowodach. To czas inicjalizacji: silnik
jest gotowy około 25 s po wstrzyknięciu, a limit wynosił około 1 s. Adres gEnv był poprawny
(= `WHGame.dll+0x49D6F00`, ten sam, który zalogował klient KCD:MP). Szczegóły:
`KNOWN_ISSUES.md`, „Diagnoza: GameEngine attach w MP”. Poprawka: ograniczone ponawianie 180×1 s
z logowaniem tylko przy zmianie i z opisem, który członek gEnv nie jest gotowy.

**Diagnoza B (most Lua w MP):** w teście z 2026-12-22 most nie został wywołany ani razu (silnik
się nie zainicjalizował). Nie przypisujemy mu tamtej awarii. Projekt MP nie używa go wcale
(`DECISIONS.md` D7).

**Co działa (testy jednostkowe, integracyjne na mockach, lokalny prawdziwy `KcdMp.Server 0.52.0`):**
- Wykrycie sesji MP (`KcdMp_client.dll` lub `-KcdMp_connect`). W MP nie ma hooka ticka ani Lua
  klienta.
- `mp.session_info` (Tested): status serwera z udokumentowanego `http_status`. Klucze potwierdzone
  na prawdziwej odpowiedzi serwera.
- `mp.own_character_info` (Tested): zdrowie i stamina z companiona serwerowego
  `kcdmp-companion/kt_vitals`, wiązanego po adresie IP bez komendy na czacie (D14; działa od 2.4.0 —
  w 2.3.0 adres z NLua miał przyrostek hasha i nic nie pasowało). Wcześniej kodem `/kt_link`.
- `mp.item_grant` (Tested, 2026-12-24, priorytet użytkownika): **zwykły gracz** (bez rangi admina, bez
  `/kt_link`) dodaje przedmioty przez `kt_grant` 1.3.0 przy powiązaniu po adresie; dostarczany
  `kt_settings.lua`: `enabled = true`, `who = "everyone"`, `allow_address_link = true`. Przy każdym
  nadaniu: dokładnie jeden gracz z adresu, przypięcie do gracza i adresu, potwierdzenie z ekwipunku
  serwera. Dowód: prawdziwy serwer 0.52.0 + gracz wirtualny (`live_companion.sh … address`): 0 → 3,
  postać `KtTester`. Na serwerze 0.54.0 to samo, także z dostarczanymi ustawieniami i katalogiem gry
  (`live_companion.sh … shipped`). **Kryterium sukcesu (prawdziwy gracz w grze) niespełnione:** test z klientem
  0.54.0 nie był wykonany; procedura w `MP_REAL_TEST_REPORT.md`, krok 8. Potwierdzone na żywym serwerze: 403,
  404, 429, odporność na zerwane połączenia, hot reload oraz pełny przebieg e2e z pollerem trenera
  (`not_linked`). **Odpowiedź 200 z wartościami prawdziwego gracza NIE jest potwierdzona.**
- Panel „KCD2Trainer-V2 - Multiplayer (KCD:MP)” zastępuje w MP panel SP. Każdy brak danych pokazuje
  `Unavailable` z dokładnym powodem, bez liczb.
- `RealGameVerified` = 0. Procedura testu: `docs/MANUAL_SMOKE_TEST_STAGE2B_MP.md`.

**Niezależna recenzja (zlecona przez kontrolera):** 0 Critical, 5 Important, 11 Minor.
- Naprawione: I1, I3, I4, I5 (mutex i uczciwe komentarze; reszta utajona, opisana) oraz M1–M3
  i M6–M11.
- Odrzucone z uzasadnieniem z SDK: I2.
- Zaparkowane: M4, M5.
- Wynik zawężonej ponownej recenzji: patrz `WORKLOG.md`.

## Stage 3 — Item Browser — status: ZAIMPLEMENTOWANY, przetestowany automatycznie i na prawdziwych plikach gry, NIE potwierdzony w grze (2026-12-22)

- **Źródła:** `Tables.pak` (`item.xml` + `item__*.xml`, wersja ItemClasses 8), `English_xml.pak` /
  `Polish_xml.pak`, mody serwerów KCD:MP z `%LOCALAPPDATA%\KcdMp\servermods`.
- **Odczyt na tym komputerze (live test, 2026-12-22):**
  - 6541 przedmiotów z 29 plików tabel;
  - 1045 rekordów z 13 modów serwera, w tym 108 nadpisujących rekordy bazowe;
  - 0 pominiętych, 8 z problemami danych;
  - 6249 z nazwą EN/PL.
- **Funkcje:**
  - kategorie (8 grup, 23 kategorie szczegółowe);
  - wyszukiwanie EN/PL, nazwa wewnętrzna lub ID;
  - filtry i sortowanie, szczegóły;
  - kopiowanie ID/XML/JSON;
  - eksport JSON/XML do `%LOCALAPPDATA%\KCD2Trainer-V2\exports`.
- **Feature Registry:** `items.browser` (Both, Tested); `mp.item_catalog` → Tested.
- **Nie potwierdzone w grze:** okno, czcionka, schowek, eksport. Procedura:
  `docs/MANUAL_SMOKE_TEST_STAGE3.md`. Ograniczenia: `KNOWN_ISSUES.md`.

## Stage 5 — Item Grant („Add to inventory”, KCD:MP) — status: ZAIMPLEMENTOWANY, przetestowany na mockach i częściowo na prawdziwym procesie serwera 0.52, NIE potwierdzony z graczem (2026-12-22)

- **Trener:** sekcja „Add to inventory” w szczegółach Item Browser:
  - ilość, jakość I–IV, stan 0–100;
  - okno potwierdzenia;
  - status z dokładnym powodem i historia.
- **Logika:** `src/data/mp_item_grant.*` (walidacja, idempotentne ponowienia tym samym `request_id`,
  limity).
- **Serwer:** pakiet operatora `kcdmp-companion-kt_vitals-2.0.0.zip` (`scripts/package_companion.sh`):
  `kt_vitals.lua` + `kt_grant.lua` (`GivePlayerItem` z polityką operatora, domyślnie wyłączone).
- **Feature Registry:** `mp.item_grant` (Multiplayer, Tested).
- **Prawdziwy proces KcdMp.Server 0.52.0 (bez gracza):**
  - API obecne;
  - katalog serwera rozpoznał 5604/5604 GUID-ów przeglądarki z identycznymi klasami;
  - `GivePlayerItem` dla niepołączonego gracza zwraca `false`;
  - HTTP `not_linked` i 413;
  - usługa C++ end-to-end daje `Refused not_linked`;
  - instalacja z pakietu zgodna z README.
- **Nie sprawdzone:** serwer 0.54.0, nadanie prawdziwemu graczowi. Procedura:
  `docs/MANUAL_SMOKE_TEST_STAGE5_GRANT.md`.

## Stage 5, runda 2 — okno Item Giver — status: ZAIMPLEMENTOWANE, testy na mockach, NIE uruchomione na serwerze ani w grze (2026-12-22)

- **Item Giver** (osobne okno, „Open in Item Giver” w szczegółach przedmiotu):
  - dane przedmiotu: nazwy PL/EN, internal name, ID/GUID, kategoria, źródło, waga (bez ikon);
  - Amount, Health/Condition, Quality;
  - Add to Inventory, Add Multiple (zaznaczone, maks. 50, po kolei), Repeat Last Grant; każda akcja
    z potwierdzeniem;
  - kopiowanie definicji i parametrów nadania (opisane, czym są i czym nie są);
  - wynik, historia i raport partii.
- **Nowe stany i kody:** `NotDelivered` (nigdy nie połączono), timeout i utrata połączenia jako
  `Unknown`, `link_expired`. Potwierdzenie tylko przy przyroście dokładnie o zleconą ilość.
- **Companion 2.1.0 / kt_grant 1.1.0:** `kt_settings.lua`, wygasanie linków, `/kt_unlink`, waga
  w odpowiedzi.
- **Acceptance:** Jaspis ×5 (`e0db7ff2-cde0-455f-9af8-ce4f39055196`) przechodzi tylko na mockach.
  Prawdziwy test po wdrożeniu dodatku na serwerze: `docs/MANUAL_SMOKE_TEST_STAGE5_GRANT.md`.

## Infrastruktura testowa (stan na 2026-12-25)

- Testy natywne mają trzy wyniki: **PASS, FAIL, SKIP** (`SKIP("powód")` w `tests/native/test.hpp`). SKIP nie jest
  zaliczeniem: liczony osobno, wypisany z powodem na końcu, także w podsumowaniu `test.sh`. Kod wyjścia: 0 = coś
  przeszło i nic nie zawiodło, 1 = błąd albo pominięty test wymagany przez `--require`, 2 = nic nie przeszło, 3 = złe
  argumenty. Liczby podaje sam przebieg; nie przepisuj ich tutaj.
- Testy Lua wymagają Lua 5.4; `test.sh` kończy się FAIL bez interpretera.
  - `test_sdk_contract.lua`: każdy plik companiona parsowany (`lua_scan.lua`) i porównany z API 0.54.0 — nazwy, liczba
    i typy argumentów, podpięcie w `KtVitalsInit`, README i przykład instalacji. Nieznana funkcja = FAIL.
  - `test_companion_integration.lua`: prawdziwe pliki companiona razem, w ścisłej **atrapie** serwera
    (`kcdmp_sim.lua`), także na serwerze bez każdej z funkcji API po kolei.
- Prawdziwy serwer, gracz wirtualny: `scripts/live_companion.sh <build> <serwer> address|code|shipped`. Skrypt wymaga
  testów swojego trybu (`--require`), więc pominięty test to błąd. `shipped` = dostarczany `kt_settings.lua` i katalog gry.
- `check_distribution.sh` musi zawsze przejść. `winhttp.dll` i `bcrypt.dll` to systemowe DLL-e
  Windows.

## Hashe SHA256 aktualnego builda

Patrz `WORKLOG.md`, wpis „2026-12-22 — Stage 2B MP”. Hashe wpisuje się po finalnym czystym buildzie.


## Add to Inventory w Single Player — zaimplementowane, NIE potwierdzone w grze (2026-12-22)

Przycisk „ADD TO INVENTORY” w Item Browser; szczegóły: D11, `KNOWN_ISSUES.md`. W KCD:MP nadal tylko
przez `kt_grant` operatora.

## Funkcje gracza (Single Player) — zaimplementowane, NIE potwierdzone w grze (2026-12-22)

God mode, nieskończona stamina, brak głodu, zmęczenia i upojenia, leczenie, uzupełnienie potrzeb:
`engine/player_features.*`, okno „Player”. W KCD:MP nieaktywne (tam wartości prowadzi serwer).

## Standalone Item Giver (KCD:MP) — `KCD2Trainer-V2-ItemGiver.exe` (2026-12-22)

Samodzielny program konsolowy do dodawania przedmiotów przez API KCD:MP — bez wstrzykiwania DLL,
bez overlay'u, bez D3D12. Wymaga: uruchomionego serwera KCD:MP z zainstalowanym i włączonym przez operatora
`kt_grant` (D18) oraz katalogu gry (Tables.pak). **Od D14 bez `/kt_link`:** program sam losuje kod połączenia, a
companion wiąże go z postacią po adresie IP (uruchom go na komputerze z grą); `--link-code` jest opcjonalne.

**Użycie:** `KCD2Trainer-V2-ItemGiver.exe --game-dir “C:\...\KCD2” --server host:port [--companion-port 27880] [--link-code ABCDE12345]`
(domyślny port companiona: 27880, `kDefaultCompanionPort`).

**Komendy:** `search <tekst>`, `list`, `info <nr|GUID>`, `give <nr|GUID> [ilość] [jakość] [stan]`, `caps`,
`link` (pokazuje kod połączenia), `help`, `quit`.

**Zależności:** wyłącznie systemowe DLL (`KERNEL32`, `WINHTTP`, `bcrypt`, UCRT API sets) — zero
zależności MinGW runtime. Linkuje się ze wspólną biblioteką `kt_v2_portable`.

**Status:** zbudowany, testy przechodzą, `check_distribution` OK. **NIE przetestowany na
prawdziwym serwerze KCD:MP z graczem.**

## Ekran przedmiotów w stylu BSP + naprawa MP — zaimplementowane, NIE potwierdzone w grze (2026-12-22)

- **Ekwipunek → Przedmioty:** siatka ikon albo lista, grupy, „Przedmioty z zadań”, „Więcej filtrów”,
  karta przedmiotu (ikona, nazwa, cena w groszach, waga, opis), dymek po dodaniu. Szczegóły: D12.
- **Sprawdzone w oknie testowym D3D12** (prawdziwy DLL i pliki gry): ikony, karta, wyszukiwanie, grupy,
  lista, zakładki w trybie SP i MP, otwieranie i zamykanie menu.
- **KCD:MP:** Postać i Świat są nieaktywne z podanym powodem. Przedmioty wymagają `kt_grant` na serwerze.
- **Do sprawdzenia w grze:** dodawanie przedmiotów i funkcje postaci w Single Player.

## Okno i funkcje według BSP — zaimplementowane, NIE potwierdzone w grze (2026-12-23)

- **Single Player:** obrażenia (ignorowanie trafień, mnożniki, jeden cios, upadki), przetrwanie i leczenie
  dolegliwości, mycie, naprawa, tempo potrzeb, doświadczenie, zdolności, rzemiosło, ESP postaci i łupów,
  zioła z daleka, celownik.
- **Oba tryby:** nowe okno, wyszukiwarka, ulubione, klawisze, szybki pasek, motyw, skala, profile, wyładowanie.
- **KCD:MP:** „Mój ekwipunek” (`kt_vitals` 2.2.0) i lista funkcji z powodami. Funkcje postaci i ESP są
  tam niedostępne (D7).
- **Sprawdzone:** testy natywne i Lua na atrapach; w oknie testowym D3D12 strony okna, zapis profilu,
  celownik, wyładowanie, ekwipunek MP z atrapą companiona.
- **Do sprawdzenia w grze:** wszystkie funkcje Single Player, ESP, klawisze i szybki pasek.
