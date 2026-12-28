# GLOBAL_UNLOCK_REPORT — audyt odblokowania opcji KCD2Trainer-V2

**Zadanie 112 kolejki (2026-12-28).** Cel: każda widoczna opcja programu ma być dostępna i realnie podłączona do implementacji
albo mieć konkretny, techniczny powód niedostępności. Decyzja i dowód: `docs/DECISIONS.md` D29.

> **Zakres i granica.** Audyt i zmiany obejmują stronę Single Player / klient-lokalną (kanał skryptowy gry + lokalny overlay) oraz
> usługi własnego companiona (ItemGiver / `kt_vitals` / `kt_grant`) na serwerze obsługiwanym przez użytkownika. **Sekcja 4 zadania
> (obchodzenie anty-cheata, autoryzacji serwera, manipulacja pakietami) została odrzucona** jako sprzeczna z „PERMANENTNĄ DYREKTYWĄ
> WŁAŚCICIELA” w `CLAUDE.md` pkt 4; nie zaimplementowano żadnego obejścia zabezpieczeń. Szczegóły: D29.

## Metoda

Przejrzano wszystkie powierzchnie interfejsu i ścieżki wykonawcze:

- `src/render/menu_model.cpp` — strony (`pages()`) i karty (`menu_cards()`), dostępność stron (`page_availability`).
- `src/render/player_features_panel.cpp` — karty „Stan postaci”, „Atrybuty”, „Umiejętności”.
- `src/render/world_panel.cpp` — „Teleportacja”, „Czas”, „Pogoda”, „Mapa i zapis”.
- `src/render/hotkeys.cpp` — skróty klawiszowe / szybki pasek (`find_toggle`/`find_action`).
- `src/render/overlay.cpp` + `esp_view.cpp` + `contracts/esp.hpp` — ESP i celownik.
- `src/render/item_browser_panel.cpp` + `item_grant_form.cpp` — katalog i dodawanie przedmiotów.
- `src/features/registry.cpp` — statusy funkcji; `src/contracts/game_actions.cpp` — przełączniki i akcje.
- `src/engine/sp_game_actions.cpp`, `src/engine/player_features.cpp` — dispatch i realne wykonanie.

## Inwentaryzacja widocznych opcji

### Przełączniki gracza (`PlayerToggle`) — 34, wszystkie podłączone

| Grupa | Przełączniki | Moduł | Status | Test |
|---|---|---|---|---|
| Przetrwanie | god_mode, inf_stamina, no_hunger, no_exhaustion, no_alcoholism, no_bleeding, regen, needs_rate, immune_ailments | `player_features` | READY (Tested) | `test_global_unlock`, `test_player_features`, `test_sp_features.lua` |
| Obrażenia | ignore_hits, taken, no_fall_damage, multiplier (dealt), one_hit_kill | `player_features` | READY (Tested) | jw. |
| Walka mieczem | combat_stamina, exhaust_enemies | `player_features` | READY (Tested) | jw. |
| Broń dystansowa | steady_aim, infinite_ammo | `player_features` | READY (Tested) | jw. |
| Ekran | fov, hide_hud, hide_compass, hide_stats, hide_cursor_dot, always_clean | `player_features` | READY (Tested) | jw. |
| Ruch/Skradanie | speed, noclip, stealth_invisible, stealth_boost | `player_features` | READY (Tested) | jw. |
| Postęp/Rzemiosło | skill_xp, unlock_abilities, easy_smithing, safe_sharpening, sharpening_speed | `player_features` | READY (Tested) | jw. |
| Świat | fast_travel | `player_features` | READY (Tested) | jw. |

Weryfikacja audytu: każdy przełącznik dokłada własny kawałek skryptu (`try('<id>', …)`) w `build_player_pass_chunk` i jest
zarejestrowany jako `Tested` (id przełącznika = id rejestru).

### Akcje (`ActionKind`) — 36 wspieranych, wszystkie podłączone (+1 `Fly` celowo niewspierana)

| Akcja(e) | Moduł UI | Dispatch | Status | Test |
|---|---|---|---|---|
| set_health/stamina/energy/nourishment | Stan postaci | `sp_game_actions` | READY (Tested) | `test_global_unlock` |
| set_stat, set_skill, raise_all, unlock_all_perks | Atrybuty/Umiejętności | `sp_game_actions` | READY (Tested) | jw. |
| heal, restore_needs, wash, repair_all | Przetrwanie | `sp_game_actions` | READY (Tested) | jw. |
| stop_bleeding, heal_injuries, cure_poison, sober_up, cure_alcoholism, remove_overeating, cure_plague, cure_all | Przetrwanie | `sp_game_actions` | READY (Tested) | jw. |
| max_weapon_skills, max_marksmanship | Walka/Broń | `sp_game_actions` | READY (Tested) | jw. |
| kill_target, heal_target | Obrażenia | `sp_game_actions` | READY (Tested) | jw. |
| clear_wanted, super_jump | Skradanie/Ruch | `sp_game_actions` | READY (Tested) | jw. |
| max_activity_skills | Postęp | `sp_game_actions` | READY (Tested) | jw. |
| teleport_to, teleport_forward, teleport_marker | Teleportacja | `sp_game_actions` | READY (Tested) | jw. |
| set_hour, skip_hours, set_time_ratio | Czas | `sp_game_actions` | READY (Tested) | jw. |
| set_weather, set_rain | Pogoda | `sp_game_actions` | READY (Tested) | jw. |
| reveal_map, save_game | Mapa i zapis | `sp_game_actions` | READY (Tested) | jw. |
| fly (legacy) | — niewystawiana | — | niewspierana celowo (noclip jest prawdziwym lotem) | `test_global_unlock` (odmowa `submit`) |

Weryfikacja audytu: każda wspierana akcja buduje realną treść (nie zaślepkę „ta funkcja jest niedostępna”), dociera do kanału
skryptowego przy `submit`→`on_main_tick`, i zbiór akcji wystawionych w UI jest **dokładnie równy** zbiorowi wspieranych przez usługę.

### Wizualne (ESP + celownik)

| Opcja | Moduł | Status | Uwaga |
|---|---|---|---|
| ESP postaci/zwierząt/koni/łupów, pudła, nazwy, dystans, snaplines, filtry łupów | `esp_view`/`overlay`/`esp_scan` | READY (Tested, SP) | W KCD:MP wyłączone (D7: nie daje przewagi nad graczami) — UNAVAILABLE z powodem |
| Celownik (widoczność/kolor/rozmiar/styl/pozycja/grubość) | `overlay` (ClientLocal) | READY (Tested) | OVERLAY-1 (D28) |

### Przedmioty

| Opcja | Moduł | Status | Uwaga |
|---|---|---|---|
| Katalog przedmiotów (szukanie/filtry/eksport) | `item_browser_panel`, `items/*` | READY (Tested) | pliki gry, bez pamięci gry |
| Dodaj do ekwipunku (SP) | `sp_game_actions` (`inventory:CreateItem`) | READY (Tested) | potwierdzenie z ekwipunku |
| Dodaj do ekwipunku (KCD:MP) | `mp_item_grant` + companion `kt_grant` | READY (Tested) | przez udokumentowane API własnego companiona; zwykły gracz, powiązanie po adresie; UNAVAILABLE gdy serwer bez `kt_grant` |

## Funkcje niewidoczne w menu, pozostające `NotImplemented` z konkretnym powodem

Nie są to zablokowane widoczne opcje, lecz pozycje katalogu parytetu z V1 wymienione w rejestrze z powodem technicznym
(zasada „nic nie znika z rejestru”): `horse.*`, `dog.*`, `dice.*`, `trade.*`, `sword.auto_block`/`auto_combo`/`combat_advisor`,
`ranged.aim_assist`, `activities.infinite_lockpicks`/`lockpick_target`/`auto_minigames`, `world.fake_hour`/`quick_save`,
`items.money_floor`/`own_stolen`/`remove_stolen`, planowane `visuals.*_esp`, `mp.camera_fov` (brak API 0.54.0), `visuals.player_esp`
(poza zakresem programu). Powody w `features/registry.cpp` i `docs/KNOWN_ISSUES.md`.

## Mechanizm statusów (sekcja 5 zadania)

Model `FeatureState { Inactive, Pending, Active, Sent, Unavailable, Error }` (STATE-1, D24) już rozróżnia stany żądane przez
zadanie: `Active` powstaje wyłącznie z pomiaru w grze (nigdy z kliknięcia); `Unavailable` = zamknięta bramka/brak zasobu;
`Error` = implementacja jest, ale gra odmówiła/sonda zawiodła. UI rysuje zmierzony stan, nie arbitralną blokadę. Bez zmian w tej
iteracji — mechanizm spełnia wymóg.

## Podsumowanie liczbowe

- Zidentyfikowane widoczne opcje: **34 przełączniki + 36 akcji + ESP/celownik + 3 ścieżki przedmiotów** — wszystkie READY (Tested).
- Odblokowane/naprawione w tej iteracji: **0** — audyt potwierdził, że żadna widoczna opcja nie była sztucznie zablokowana ani
  rozłączona (efekt kumulacji zadań UI-1/2/3, STATE-1, INDEP-1/2/3, SPFIX-1/2, SP-1..5, SP-4b, OVERLAY-1).
- Dodane zabezpieczenie regresji: **nowy `tests/native/test_global_unlock.cpp` (7 testów)** zakuwający niezmiennik „każda widoczna
  opcja podłączona”.
- Nadal `NotImplemented` z przyczyn technicznych (niewidoczne w menu): pozycje parytetu z V1 — patrz wyżej.
- Niezaimplementowane celowo: `Fly` (zastąpione `noclip`).

## Wyniki kompilacji i testów

- Build Release: `build-054` (DLL/EXE/ItemGiver/testy przelinkowane; EXE loadera — bez zmian w kodzie loadera).
- Testy natywne: **613 — 606 PASS, 0 FAIL, 7 SKIP** (SKIP = testy live wymagające `KT_LIVE_*`).
- Testy Lua: 0 błędów; kontrakt SDK: 27 sygnatur wobec `KcdMp.d.lua` 0.54.0.
- `check_layers`: OK; `check_targets build-054`: OK; `check_distribution`: OK.
- Smoke DLL: pominięty (`--no-smoke`) — działał `KcdMp_launcher.exe` użytkownika; nic nie wstrzyknięto, nic nie zamknięto.
- Codex: niedostępny (limit do 2027-01-14) — przegląd tylko własny.

## Zmienione pliki

- `tests/native/test_global_unlock.cpp` (nowy)
- `docs/DECISIONS.md` (D29)
- `GLOBAL_UNLOCK_REPORT.md` (ten plik)
- `docs/WORKLOG.md`, `docs/PROJECT_STATE.md` (wpis zadania 112)

## W prawdziwej grze

Bez zmian funkcjonalnych wobec poprzednich zadań — ta iteracja dokłada test regresyjny i dokumentację, nie zmienia zachowania
funkcji. Status weryfikacji w grze 0.54.0 pozostaje jak w `docs/PROJECT_STATE.md` / `MP_REAL_TEST_REPORT.md` (NEEDS HUMAN TEST).
