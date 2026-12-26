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

| Funkcja | Kategoria | Profil | Rejestr | SP w grze | KCD:MP w grze | Dane / interfejs | Status |
|---|---|---|---|---|---|---|---|
| `sword.combat_stamina` | Sword | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`soul:IsInCombatDanger`/`SetState('stamina')`, port z V1 14_combat.lua) | wymaga testu w grze |
| `sword.exhaust_enemies` | Sword | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`GetEntitiesInSphere` + `soul:DealDamage(stamina,0)`, port z V1) | wymaga testu w grze |
| `sword.max_weapon_skills` | Sword | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek (`soul:AdvanceToSkillLevel` do `RPG.SkillCap`, port z V1) | wymaga testu w grze |
| `sword.auto_block` | Sword | SP | NotImplemented | brak implementacji | brak implementacji | brak udokumentowanego wywołania gry; w V1 też Unavailable (nigdy nie zbudowane) | nie realizowana (brak API gry, KNOWN_ISSUES.md SP-1) |
| `sword.auto_combo` | Sword | SP | NotImplemented | brak implementacji | brak implementacji | brak udokumentowanego wywołania gry; w V1 też Unavailable (nigdy nie zbudowane) | nie realizowana (brak API gry, KNOWN_ISSUES.md SP-1) |
| `sword.combat_advisor` | Sword | SP | NotImplemented | brak implementacji | brak implementacji | brak udokumentowanego wywołania gry; w V1 też Unavailable (nigdy nie zbudowane) | nie realizowana (brak API gry, KNOWN_ISSUES.md SP-1) |
| `ranged.steady_aim` | Ranged | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `ranged.infinite_ammo` | Ranged | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `overlay.crosshair` | Ranged | SP+MP | Tested | nie potwierdzone | nie potwierdzone (rysowanie własne) | rysowany lokalnie przez overlay (`src/render/overlay.cpp`), bez Lua i pamięci gry | wymaga testu w grze |
| `ranged.max_marksmanship` | Ranged | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `ranged.aim_assist` | Ranged | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `damage.multiplier` | Damage | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `damage.one_hit_kill` | Damage | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `damage.taken` | Damage | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `damage.kill_target` | Damage | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `damage.heal_target` | Damage | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `overlay.esp` | Visuals | SP | Tested | nie potwierdzone | niedostępna z powodem (D7: w KCD:MP nie ma ESP); wiersze ESP wyszarzone z napisem „niedostępne”, powód na stronie Status (UI-1) | Lua gry, główny wątek (dostawca opcjonalny; natywny — do zbadania); licznik obiektów na ekranie, przy braku — samo „ESP niedostępne” | wymaga testu w grze |
| `visuals.fov` | Visuals | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `visuals.hide_hud` | Visuals | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `visuals.hide_compass` | Visuals | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `visuals.hide_stats` | Visuals | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `visuals.hide_cursor_dot` | Visuals | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `visuals.always_clean` | Visuals | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `visuals.quest_esp` | Visuals | SP | NotImplemented | brak implementacji | brak implementacji | do ustalenia | do zbadania |
| `player.god_mode` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.inf_stamina` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.no_hunger` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.no_exhaustion` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.no_alcoholism` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.no_bleeding` | Player | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `player.no_fall_damage` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.regen` | Player | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `player.speed` | Player | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `player.noclip` | Player | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `player.super_jump` | Player | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `stealth.invisible` | Player | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `stealth.boost` | Player | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `player.heal` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.restore_needs` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.cure` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.wash` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.clear_wanted` | Player | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `player.max_all` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.unlock_all_perks` | Player | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `items.money_floor` | Items | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `items.repair_all` | Items | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `items.own_stolen` | Items | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `items.remove_stolen` | Items | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `world.time_ratio` | World | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.freeze_time` | World | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.fake_hour` | World | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `world.fast_travel_anywhere` | World | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.reveal_map` | World | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.teleport_marker` | World | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.teleport_forward` | World | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.save_game` | World | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `world.quick_save` | World | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.god_mode` | Horse | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.inf_stamina` | Horse | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.speed` | Horse | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.heal` | Horse | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.summon` | Horse | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.mount` | Horse | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.dismount` | Horse | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.inventory` | Horse | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.max_stats` | Horse | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `horse.autopilot` | Horse | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.god_mode` | Dog | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.heal` | Dog | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.feed` | Dog | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.summon` | Dog | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.attack_target` | Dog | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dog.cancel` | Dog | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dice.easy_ai` | Activities | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dice.advantage` | Activities | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `dice.next_throw` | Activities | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `activities.infinite_lockpicks` | Activities | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `activities.lockpick_target` | Activities | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `activities.max_thievery` | Activities | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `activities.max_alchemy` | Activities | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `activities.max_craftsmanship` | Activities | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `activities.max_survival` | Activities | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `activities.auto_minigames` | Activities | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `trade.max_speech` | Trade | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `trade.restock_target` | Trade | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `trade.reputation_target` | Trade | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `trade.reputation_nearby` | Trade | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `trade.dialogue_helper` | Trade | SP | NotImplemented | brak implementacji | brak implementacji | V1: Lua gry (w V1 bez potwierdzenia w grze) | do zbadania |
| `mp.own_character_info` | Player | MP | Tested | brak (tylko MP) | **nieudane**: companion nie odpowiada | HTTP `kt_vitals` | wymaga zależności: `kt_vitals` na serwerze |
| `mp.own_inventory_browser` | Items | MP | Tested | brak (tylko MP) | **nieudane**: companion nie odpowiada | HTTP `kt_vitals` | wymaga zależności: `kt_vitals` na serwerze |
| `mp.item_catalog` | Items | MP | Tested | brak (tylko MP) | nie potwierdzone | jak `items.browser` | wymaga testu w grze |
| `mp.session_info` | System | MP | Tested | brak (tylko MP) | **potwierdzone** (`trainer.log`: `mp: session ok`) | HTTP `http_status` serwera; wersja klienta z zasobu `KcdMp_client.dll` | wymaga testu w grze (wartości w panelu); dowód częściowy z `trainer.log`: `mp: session ok` z klientem 0.53.0 (2026-12-23) i 0.54.0 (2026-12-25), tam też odczytana wersja klienta i protokół 138 |
| `mp.camera_fov` | Visuals | MP | Unavailable | brak (tylko MP) | nie zbadane natywnie | brak udokumentowanego API FOV | do zbadania |
| `mp.function_availability_diagnostics` | System | MP | Tested | brak (tylko MP) | nie potwierdzone | stan własny trainera; zakładka Multiplayer: jedno słowo na funkcję; strona Status: pełny powód każdej niedostępnej funkcji, raz (UI-1, `render/diagnostics_model`) | wymaga testu w grze |
| `visuals.npc_esp` | Visuals | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.animal_esp` | Visuals | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.horse_esp` | Visuals | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.loot_esp` | Visuals | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.quest_esp_v2` | Visuals | SP+MP | NotImplemented | brak implementacji | brak implementacji | do ustalenia | do zbadania |
| `visuals.box_esp` | Visuals | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.name_esp` | Visuals | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.distance_esp` | Visuals | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.snaplines` | Visuals | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `visuals.world_markers` | Visuals | SP+MP | NotImplemented | brak implementacji | brak implementacji | do ustalenia | do zbadania |
| `visuals.player_esp` | Visuals | MP | Unavailable | brak (tylko MP) | nie realizowane | pozycje innych graczy | nie realizowana (przewaga nad innymi graczami) |
| `damage.ignore_hits` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.needs_rate` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `progress.skill_xp` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.immune_ailments` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `progress.unlock_abilities` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `crafting.easy_smithing` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `crafting.safe_sharpening` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `crafting.sharpening_speed` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `player.state_panel` | Player | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | Lua gry, główny wątek | wymaga testu w grze |
| `items.sp_grant` | Items | SP | Tested | nie potwierdzone | wyłączona (D7: bez Lua klienta) | `items.sp_grant`: `inventory:CreateItem` | wymaga testu w grze |
| `mp.item_grant` | Items | MP | Tested | brak (tylko MP) | **nieudane**: serwer bez companiona (12002); 0 udanych dodań w grze | HTTP `kt_grant` → `GivePlayerItem` | wymaga zależności (`kt_vitals` na serwerze) i testu w grze z prawdziwym graczem; dostarczany `kt_settings.lua`: zwykły gracz, powiązanie po adresie IP bez `/kt_link` (D14); serwer 0.54.0 (protokół 138) + gracz-atrapa w Lua (jego ekwipunek też jest atrapą): 0 → 3 w atrapie, dowodzi transportu i logiki companiona, nie prawdziwego `GivePlayerItem` (0.52.0: tak samo); klient 0.54.0 w grze: nie sprawdzony; **serwer bez `kt_grant` operatora: niedostępna z udokumentowanego powodu (D18, `KNOWN_ISSUES.md`)** — przedmioty daje tylko serwer (`GivePlayerItem`), klient nie ma takiego wywołania, trener pokazuje powód i kto może to zmienić (test jednostkowy; w grze nie sprawdzone) |
| `items.browser` | Items | SP+MP | Tested | nie potwierdzone | wybór przedmiotu użyty (`history.json`); okno nie zgłoszone osobno | pliki `Tables.pak`, mody serwera | wymaga testu w grze |

## Zliczenie

- do zbadania: 61
- wymaga testu w grze: 49
- wymaga zależności: `kt_vitals` na serwerze: 3
- przetestowana w grze: 0
- nie realizowana: 4
- razem: 117
