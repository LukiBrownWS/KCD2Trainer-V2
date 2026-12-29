# FEATURE_MATRIX.md — inwentaryzacja funkcji KCD2Trainer-V2

Wygenerowane z `build_default_registry()` 2026-12-23. „Potwierdzone” oznacza wyłącznie dowód z prawdziwej gry.
„Po załadowaniu” i „po połączeniu” mają w KCD:MP jedną kolumnę: loader wstrzykuje DLL do gry uruchomionej przez launcher KCD:MP,
więc nie mamy jeszcze dowodu rozróżniającego te dwa stany (zadanie dla pętli Ralph).

„Przetestowana w grze” = *wykonalna i przetestowana*; tylko razem ze statusem `RealGameVerified` w rejestrze (pilnuje tego `test_feature_matrix.cpp`, razem ze zliczeniem na końcu). „Wymaga testu w grze” = zaimplementowana i przetestowana automatycznie,
status docelowy nada dopiero dowód z gry.
Status „do zbadania” = nie przeprowadzono jeszcze analizy wykonalności; to nie jest ocena „niemożliwe”.
Poza oceną funkcji potwierdzone w grze są: ładowanie DLL, renderer D3D12 (`Active`), attach silnika, wykrycie sesji MP; w SP także menu i blokada kamery (Stage 2A).

**Jak interfejs pokazuje „niedostępna” (UI-1, 2026-12-25):** funkcja, której nie da się teraz użyć, jest wyszarzona i ma przy sobie jedno
słowo „niedostępne” (w zakładce Multiplayer też „sprawdzam…” i „działa”); żadnych żółtych bloków z powodem na stronach głównych. Pełny
powód każdej niedostępnej funkcji — raz, ze wszystkimi miejscami, których dotyczy — jest na stronie **Status → Diagnostyka**
(`render/diagnostics_model`) i w `trainer.log`. Wynik operacji, którą użytkownik właśnie wykonał, i ostrzeżenie o przedmiocie z zadania
zostają przy miejscu użycia. Liczby statusów w „Zliczeniu” się nie zmieniły (zmiana dotyczy wyglądu, nie rejestru); status nadal
nie jest wyższy niż „wymaga testu w grze” — wygląd stron nie był oglądany w grze.

**Diagnostyka braku odpowiedzi companiona (COMP-1, 2026-12-25):** gdy funkcje `mp.own_character_info`, `mp.own_inventory` lub
`mp.item_grant` nie dostają odpowiedzi, powód na stronie Status rozróżnia teraz przyczynę — timeout (12002), odmowę (12029),
błędną nazwę hosta, zerwane połączenie, odpowiedź innej usługi, companion bez `kt_grant` — i podaje użyty host (z ustawienia czy
z adresu serwera `-KcdMp_connect`) oraz port. To zmiana diagnostyki i odporności (rzadsze odpytywanie milczącego companiona,
samoczynne połączenie po jego restarcie), nie rejestru: statusy i zliczenie bez zmian. Szczegóły: `KNOWN_ISSUES.md` (COMP-1).

**Trwały kod powiązania (ITEM-1, 2026-12-26):** trener i Item Giver zapamiętują kod `X-KT-Link` per serwer w
`%LOCALAPPDATA%\KCD2Trainer-V2\links` (`src/data/link_store.*`) i używają go ponownie po restarcie przed TTL companiona, więc
`mp.item_grant` nie dostaje już `linked_elsewhere` po ponownym uruchomieniu (dopełnienie A-01). Kod nigdy w logu; uszkodzony plik
= nowy kod; companion bez zmian (nie przełącza aktywnego powiązania na obcy kod). To zmiana trwałości/odporności, nie rejestru:
statusy i zliczenie bez zmian. Szczegóły: `KNOWN_ISSUES.md` (ITEM-1).

**Diagnostyka sieci (ITEM-NET-1, 2026-12-28):** wspólny obserwator ruchu HTTP trenera (`src/net/net_diagnostics.*`,
dekorator `DiagnosticsHttpClient` wokół WinHttpClient poller a i usługi `mp.item_grant`) zapisuje ostatnie wymiany
(metoda, host, port, ścieżka, status HTTP, numer błędu WinHTTP, czas obiegu) i wypisuje zwięzłą linię `net: diagnostics …`
do `trainer.log` najwyżej raz na 60 s. `mp.item_grant` niesie teraz w wyniku numer błędu transportu (`transport_error_code`,
dopisywany do linii nadania jako `(err <kod>)`), by brak połączenia pod 0.54.0 był jednoznaczny w logu. **Bez nowego wpisu
w rejestrze i bez nowego panelu**: to czysta obserwacja istniejącego ruchu, nic nie zależy od jej odczytu, nic dodatkowego nie
jest wysyłane. Pod kątem procedury testu 0.54.0 (`MP_REAL_TEST_REPORT.md`, test J). Szczegóły: `WORKLOG.md` (ITEM-NET-1).

**Jeden program, bez trybów (UNIFY-1, 2026-12-27):** nie ma już profili Single Player / Multiplayer ani osobnego
produktu „Multiplayer". Jest jeden rejestr i jedno menu. Kolumna **Dostawca** mówi, od czego funkcja zależy
(`Gra` — kanał skryptowy działającej gry; `Lokalny` — overlay/interfejs klienta; `Dane` — lokalne pliki i katalogi;
`Serwer` — udokumentowane API companiona serwera), a nie w jakim trybie działa. O dostępności decyduje wyłącznie to,
co działa w danej chwili: gotowy kanał skryptowy, gotowy dostawca danych. Klient KCD:MP blokuje skrypty klienta —
to wejście do ustalenia dostępności (stąd „wyłączona" w kolumnie „W sesji KCD:MP"), nie osobny tryb. Statusy i
zliczenie bez zmian. Zastępuje D7 w części dotyczącej trybów (`DECISIONS.md`, UNIFY-1).

**Companion opcjonalny i domyślnie wyłączony (CLIENT-1, 2026-12-27):** program działa w pełni bez companiona
`kt_vitals`/`kt_grant` i bez serwera użytkownika. Domyślnie (`companion_host` puste) trener **nie odpytuje żadnego adresu
companiona** — nie ma już przełączania adresu companiona na adres serwera z `-KcdMp_connect`. Sonda `mp.own_character_info`/
`mp.own_inventory_browser` i usługa `mp.item_grant` łączą się z companionem dopiero, gdy użytkownik jawnie wpisze jego adres
w ustawieniach (`resolve_companion` w `src/data/mp_poller.cpp`). Dostawca `Serwer` jest więc dostawcą opcjonalnym; nadawanie
przedmiotów używa gotowego kanału skryptowego (`sp_item_grant`), gdy jest dostępny, a companiona tylko gdy skonfigurowany —
w przeciwnym razie przycisk jest wyszarzony („niedostępne”, UI-1). Status serwera KCD:MP (publiczny `http_status`) jest nadal
czytany, bo dotyczy serwera, z którym gra jest już połączona, i nie dotyczy portu companiona. To zmiana domyślnego zachowania,
nie rejestru: statusy i zliczenie bez zmian. Szczegóły: `KNOWN_ISSUES.md` (CLIENT-1).

| Funkcja | Kategoria | Dostawca | Rejestr | W grze podstawowej | W sesji KCD:MP | Dane / interfejs | Status |
|---|---|---|---|---|---|---|---|
| `sword.combat_stamina` | Sword | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`soul:IsInCombatDanger`/`SetState('stamina')`, port z V1 14_combat.lua) | wymaga testu w grze |
| `sword.exhaust_enemies` | Sword | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`GetEntitiesInSphere` + `soul:DealDamage(stamina,0)`, port z V1) | wymaga testu w grze |
| `sword.max_weapon_skills` | Sword | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`soul:AdvanceToSkillLevel` do `RPG.SkillCap`, port z V1) | wymaga testu w grze |
| `sword.auto_block` | Sword | Gra | NotImplemented | brak implementacji | brak implementacji | brak udokumentowanego wywołania gry; w V1 też Unavailable (nigdy nie zbudowane) | nie realizowana (brak API gry, KNOWN_ISSUES.md SP-1) |
| `sword.auto_combo` | Sword | Gra | NotImplemented | brak implementacji | brak implementacji | brak udokumentowanego wywołania gry; w V1 też Unavailable (nigdy nie zbudowane) | nie realizowana (brak API gry, KNOWN_ISSUES.md SP-1) |
| `sword.combat_advisor` | Sword | Gra | NotImplemented | brak implementacji | brak implementacji | brak udokumentowanego wywołania gry; w V1 też Unavailable (nigdy nie zbudowane) | nie realizowana (brak API gry, KNOWN_ISSUES.md SP-1) |
| `ranged.steady_aim` | Ranged | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (perk `perk_steady_hand` przez `soul:AddBuff`, port z V1 14_combat.lua) | wymaga testu w grze |
| `ranged.infinite_ammo` | Ranged | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (amunicja z katalogu `ItemCategory::Ammo` → `inventory:CreateItem`, port z V1) | wymaga testu w grze |
| `overlay.crosshair` | Ranged | Lokalny | Tested | nie potwierdzone | nie potwierdzone (rysowanie własne) | rysowany lokalnie przez overlay (`src/render/overlay.cpp`), bez Lua i pamięci gry; OVERLAY-1: pozycja (`cross.offset_x/y`) i grubość (`cross.thickness`) regulowane obok rozmiaru, stylu, koloru i widoczności | wymaga testu w grze |
| `ranged.max_marksmanship` | Ranged | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`soul:AdvanceToSkillLevel('marksmanship')` do `RPG.SkillCap`, port z V1) | wymaga testu w grze |
| `ranged.aim_assist` | Ranged | Gra | NotImplemented | brak implementacji | brak implementacji | brak udokumentowanego wywołania gry; brak odpowiednika w V1 | nie realizowana (brak API gry, KNOWN_ISSUES.md SP-2) |
| `damage.multiplier` | Damage | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `damage.one_hit_kill` | Damage | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `damage.taken` | Damage | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `damage.kill_target` | Damage | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (cel w celowniku: kamera + `GetEntitiesInSphere` + `soul:DealDamage`, port z V1) | wymaga testu w grze |
| `damage.heal_target` | Damage | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (cel w celowniku: `soul:DealDamage(-100,-100)`, port z V1) | wymaga testu w grze |
| `overlay.esp` | Visuals | Gra | Tested | nie potwierdzone | niedostępna z powodem (D7: w KCD:MP nie ma ESP); wiersze ESP wyszarzone z napisem „niedostępne”, powód na stronie Status (UI-1) | Lua gry, główny wątek (dostawca opcjonalny; natywny — do zbadania); licznik obiektów na ekranie, przy braku — samo „ESP niedostępne” | wymaga testu w grze |
| `visuals.fov` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`System.GetViewCameraFov`/`SetViewCameraFov`, mnożnik stosowany co klatkę, baza zdjęta raz; port z V1 15_visuals.lua) | wymaga testu w grze |
| `visuals.hide_hud` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (cvar `wh_ui_ShowHud`=0, oryginał przywracany; port z V1 15_visuals.lua) | wymaga testu w grze |
| `visuals.hide_compass` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (cvar `wh_ui_showCompass`=0, oryginał przywracany; port z V1) | wymaga testu w grze |
| `visuals.hide_stats` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (cvar `wh_ui_ShowStats`=0, oryginał przywracany; port z V1) | wymaga testu w grze |
| `visuals.hide_cursor_dot` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (cvar `wh_pl_showfirecursor`=0, oryginał przywracany; port z V1) | wymaga testu w grze |
| `visuals.always_clean` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`actor:WashDirtAndBlood(1)` co ~2 s; port z V1 15_visuals.lua) | wymaga testu w grze |
| `visuals.quest_esp` | Visuals | Gra | NotImplemented | brak implementacji | brak implementacji | do ustalenia | do zbadania |
| `player.god_mode` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.inf_stamina` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.no_hunger` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.no_exhaustion` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.no_alcoholism` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.no_bleeding` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`soul:HealBleeding(1, part)` dla 6 części, port z V1 10_player.lua) | wymaga testu w grze |
| `player.no_fall_damage` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.regen` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`soul:SetState('health', ...)` % maks. zdrowia na sekundę, port z V1) | wymaga testu w grze |
| `player.speed` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`actor:SetSpeedMultiplier`, 1 przy wyłączeniu, port z V1) | wymaga testu w grze |
| `player.noclip` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`SetColliderMode(1)` + `SetFlyMode(2)`, przywracane przy wyłączeniu, port z V1) | wymaga testu w grze |
| `player.super_jump` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (akcja z wartością siły: `AwakePhysics` + `AddImpulse` w górę, port z V1 player.impulse; auto-skok z klawisza skoku niezrealizowany, KNOWN_ISSUES.md SP-4) | wymaga testu w grze |
| `stealth.invisible` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (buff `test_invisible` przez `soul:AddBuff`, port z V1 14_combat.lua) | wymaga testu w grze |
| `stealth.boost` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (buffy `boost_stealth` + `stealth_lowerVisibilityArea`, port z V1) | wymaga testu w grze |
| `player.heal` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.restore_needs` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.cure` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.wash` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.clear_wanted` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`Game.SetWantedLevel(0)`, port z V1 10_player.lua) | wymaga testu w grze |
| `player.max_all` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.unlock_all_perks` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (czyta tabelę perków gry przez globala `Database` — `LoadTable`/`GetTableInfo`/`GetTableLine` — i `AddPerk` każdy `perk_id`, którego postać nie ma; port z V1 10_player.lua, trener nie dostarcza GUID-ów) | wymaga testu w grze |
| `items.money_floor` | Items | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `items.repair_all` | Items | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `items.own_stolen` | Items | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (SP-9: `ItemManager.GetItemOwner`/`SetItemOwner` nad `inventory:GetInventoryTable`, port z V1 11_items.lua) | wymaga testu w grze |
| `items.remove_stolen` | Items | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (SP-9: `inventory:DeleteItem` dla rzeczy, których właściciel to nie gracz, port z V1 11_items.lua) | wymaga testu w grze |
| `world.time_ratio` | World | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.freeze_time` | World | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.fake_hour` | World | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `world.fast_travel_anywhere` | World | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.reveal_map` | World | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.teleport_marker` | World | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.teleport_forward` | World | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.save_game` | World | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.quick_save` | World | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`Game.QuickSave()`, odrębne od `world.save_game`/`SaveGameViaResting`; port z V1 12_world.lua, SP-6) | wymaga testu w grze |
| `horse.god_mode` | Horse | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.inf_stamina` | Horse | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.speed` | Horse | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.heal` | Horse | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (wierzchowiec gracza przez `player:GetHorseId`/`System.GetEntity`, `soul:SetState('health'/'stamina')`, port z V1 13_horse_dog.lua; SP-7) | wymaga testu w grze |
| `horse.summon` | Horse | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (teleport wierzchowca na podłoże przed graczem, port z V1; SP-7) | wymaga testu w grze |
| `horse.mount` | Horse | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`human:Mount`, port z V1; SP-7) | wymaga testu w grze |
| `horse.dismount` | Horse | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`human:ForceDismount`, port z V1; SP-7) | wymaga testu w grze |
| `horse.inventory` | Horse | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`player:HorseInspect`, port z V1; SP-7) | wymaga testu w grze |
| `horse.max_stats` | Horse | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`soul:SetStatLevel` do `RPG.StatCap` dla str/agi/vit/cou, port z V1; SP-7) | wymaga testu w grze |
| `horse.autopilot` | Horse | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.god_mode` | Dog | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.heal` | Dog | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.feed` | Dog | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`player:FeedDog`, port z V1 13_horse_dog.lua; bez skanu bytów, bez niejednoznaczności) | wymaga testu w grze |
| `dog.summon` | Dog | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.attack_target` | Dog | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.cancel` | Dog | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`player:CancelDogObjective`, port z V1 13_horse_dog.lua; bez skanu bytów, bez niejednoznaczności) | wymaga testu w grze |
| `dice.easy_ai` | Activities | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dice.advantage` | Activities | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dice.next_throw` | Activities | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `activities.infinite_lockpicks` | Activities | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `activities.lockpick_target` | Activities | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `activities.max_thievery` | Activities | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (jedna akcja `MaxActivitySkills`: `soul:AdvanceToSkillLevel` do `RPG.SkillCap` dla thievery/alchemy/craftsmanship/survival, port z V1 16_activities.lua) | wymaga testu w grze |
| `activities.max_alchemy` | Activities | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (jedna akcja `MaxActivitySkills`: `soul:AdvanceToSkillLevel` do `RPG.SkillCap` dla thievery/alchemy/craftsmanship/survival, port z V1 16_activities.lua) | wymaga testu w grze |
| `activities.max_craftsmanship` | Activities | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (jedna akcja `MaxActivitySkills`: `soul:AdvanceToSkillLevel` do `RPG.SkillCap` dla thievery/alchemy/craftsmanship/survival, port z V1 16_activities.lua) | wymaga testu w grze |
| `activities.max_survival` | Activities | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (jedna akcja `MaxActivitySkills`: `soul:AdvanceToSkillLevel` do `RPG.SkillCap` dla thievery/alchemy/craftsmanship/survival, port z V1 16_activities.lua) | wymaga testu w grze |
| `activities.auto_minigames` | Activities | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `trade.max_speech` | Trade | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `trade.restock_target` | Trade | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `trade.reputation_target` | Trade | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `trade.reputation_nearby` | Trade | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `trade.dialogue_helper` | Trade | Gra | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `mp.own_character_info` | Player | Serwer | Tested | brak (tylko MP) | **nieudane**: companion nie odpowiada | HTTP `kt_vitals` | wymaga zależności: `kt_vitals` na serwerze |
| `mp.own_inventory_browser` | Items | Serwer | Tested | brak (tylko MP) | **nieudane**: companion nie odpowiada | HTTP `kt_vitals` | wymaga zależności: `kt_vitals` na serwerze |
| `mp.item_catalog` | Items | Dane | Tested | brak (tylko MP) | nie potwierdzone | jak `items.browser` | wymaga testu w grze |
| `mp.session_info` | System | Serwer | Tested | brak (tylko MP) | **potwierdzone** (`trainer.log`: `mp: session ok`) | HTTP `http_status` serwera; wersja klienta z zasobu `KcdMp_client.dll` | wymaga testu w grze (wartości w panelu); dowód częściowy z `trainer.log`: `mp: session ok` z klientem 0.53.0 (2026-12-23) i 0.54.0 (2026-12-25), tam też odczytana wersja klienta i protokół 138 |
| `mp.camera_fov` | Visuals | Serwer | Unavailable | brak (tylko MP) | nie zbadane natywnie | brak udokumentowanego API FOV | do zbadania |
| `mp.function_availability_diagnostics` | System | Lokalny | Tested | brak (tylko MP) | nie potwierdzone | stan własny trainera; zakładka Multiplayer: jedno słowo na funkcję; strona Status: pełny powód każdej niedostępnej funkcji, raz (UI-1, `render/diagnostics_model`) | wymaga testu w grze |
| `visuals.npc_esp` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.animal_esp` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.horse_esp` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.loot_esp` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.quest_esp_v2` | Visuals | Gra | NotImplemented | brak implementacji | brak implementacji | do ustalenia | do zbadania |
| `visuals.box_esp` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.name_esp` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.distance_esp` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.snaplines` | Visuals | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.world_markers` | Visuals | Gra | NotImplemented | brak implementacji | brak implementacji | do ustalenia | do zbadania |
| `visuals.player_esp` | Visuals | Serwer | NotImplemented | brak implementacji | brak implementacji | pozycje innych graczy tylko po stronie serwera (`GetPlayerPos`/`IPlayer.Position`, c-plugins.txt) — osiągalne przez companiona na własnym serwerze autorytatywnym | do zbadania (companion nie ma jeszcze endpointu pozycji wszystkich graczy; forma dozwolona: radar kierunek/dystans z `GetPlayerPos`+`YawDeg`, OWNER-DIRECTIVE-ENFORCEMENT) |
| `damage.ignore_hits` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.needs_rate` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `progress.skill_xp` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.immune_ailments` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `progress.unlock_abilities` | Player | Gra | Tested | cvar odrzucony w grze 2026-12-27 | wyłączona (D7: bez Lua klienta) | komenda konsoli `wh_rpg_unlockAll 1` (System.ExecuteCommand) | wymaga testu w grze (SPFIX-1: teraz przez komendę konsoli) |
| `crafting.easy_smithing` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `crafting.safe_sharpening` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `crafting.sharpening_speed` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.state_panel` | Player | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `items.sp_grant` | Items | Gra | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | `items.sp_grant`: `inventory:CreateItem` | wymaga testu w grze |
| `mp.item_grant` | Items | Serwer | Tested | brak (tylko MP) | **nieudane**: serwer bez companiona (12002); 0 udanych dodań w grze | HTTP `kt_grant` → `GivePlayerItem` | wymaga zależności (`kt_vitals` na serwerze) i testu w grze z prawdziwym graczem; dostarczany `kt_settings.lua`: zwykły gracz, powiązanie po adresie IP bez `/kt_link` (D14); serwer 0.54.0 (protokół 138) + gracz-atrapa w Lua (jego ekwipunek też jest atrapą): 0 → 3 w atrapie, dowodzi transportu i logiki companiona, nie prawdziwego `GivePlayerItem` (0.52.0: tak samo); klient 0.54.0 w grze: nie sprawdzony; **serwer bez `kt_grant` operatora: niedostępna z udokumentowanego powodu (D18, `KNOWN_ISSUES.md`)** — przedmioty daje tylko serwer (`GivePlayerItem`), klient nie ma takiego wywołania, trener pokazuje powód i kto może to zmienić (test jednostkowy; w grze nie sprawdzone) |
| `items.browser` | Items | Dane | Tested | nie potwierdzone | wybór przedmiotu użyty (`history.json`); okno nie zgłoszone osobno | pliki `Tables.pak`, mody serwera | wymaga testu w grze |

## Zliczenie

- do zbadania: 26
- wymaga testu w grze: 84
- wymaga zależności: `kt_vitals` na serwerze: 3
- przetestowana w grze: 0
- nie realizowana: 4
- razem: 117
