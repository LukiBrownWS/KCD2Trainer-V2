# KNOWN_ISSUES.md — błędy, ograniczenia, i NIEUDANE PODEJŚCIA (z wynikami)

Zasada tego pliku: zapisujemy nie tylko błąd, ale też co już PRÓBOWALIŚMY i jaki był wynik — żeby nie
powtarzać eksperymentu bez nowych dowodów. Patrz skill `input-capture-debugging` po pełny kontekst.

## SPFIX-2 (2026-12-27): poprawki audytu SPFIX-1 — poziomy bez `Relative`, koniec fałszywego sukcesu, komenda raz

Audyt SPFIX-1 wykrył dwa założenia bez dowodu i jeden fałszywy sukces. Część o przedmiotach z modów serwera (SPFIX-1,
pierwszy punkt) jest dobra i bez zmian.

- **`GetStatLevelRelative`/`GetSkillLevelRelative` usunięte z kodu.** W `WHGame.dll` te nazwy stoją wśród metod
  refleksji `wh::rpgmodule::I_Soul` (używają ich grafy zadań, np. `Quests/Final/Barbora/utils/rpg/getrelativeagilityininterval.xml`),
  a nie na liście funkcji Lua obok `GetStatLevel(stat)`. SPFIX-1 twierdził, że czytają poziom **bazowy** — nikt tego
  nie potwierdził, a „relative” może mieć inną skalę. Trener ich już nie wywołuje. `set_stat`/`set_skill`/`raise_all`/
  `max_weapon_skills`/`max_marksmanship` klasyfikują wynik **wyłącznie** po zwykłym `GetStatLevel`/`GetSkillLevel`
  (efektywnym): odczyt po operacji ≥ cel → `done`; odczyt urósł, ale nie osiągnął celu, albo jest < cel bez wzrostu →
  `sent` (z nazwą i przed→po oraz uwagą, że poziom efektywny bywa obniżony stanem postaci); rzucony błąd albo nieznana
  nazwa → `fail`. Skutek: przy obniżonym odczycie wynik to uczciwe `sent`, nigdy fałszywe `done` ani `fail`.
- **Koniec fałszywego sukcesu w `raise_all`/`max_weapon_skills`.** Stara gałąź `else raised = raised + 1` liczyła
  atrybut, którego odczyt nie osiągnął celu, jako podniesiony — całość wychodziła `done`. Teraz taki atrybut jest
  liczony osobno jako niepotwierdzony; `done` powstaje tylko, gdy **wszystkie** odczyty osiągnęły cel, inaczej `sent`
  („podniesiono: N, bez potwierdzenia: M”).
- **`unlock_abilities`: komenda raz na włączenie, nie co 2 s.** Komenda konsoli `wh_rpg_unlockAll 1` idzie teraz raz
  przy włączeniu (i ponownie po długiej przerwie — wczytaniu zapisu — wykrytej przez `fresh`), nie co każdy przebieg.
  Gdy `wh_rpg_UnlockAll` daje się odczytać, ale `SetCVar` jej nie zmienia (możliwa ochrona zmiennej), trener **nie
  kończy błędem** — spada do tej samej komendy przez `System.ExecuteCommand`. Gdy zmienna jest odczytywalna, wyłączenie
  przywraca jej pierwotną wartość (`cvar_back`). Brak konsoli w ogóle = uczciwy, zgłoszony błąd.
- **HIPOTEZA do testu w grze:** twierdzenie „`wh_rpg_unlockAll` to komenda konsoli, nie zmienna” jest oznaczone jako
  hipoteza w kodzie (`player_features.cpp`) i tutaj — droga komendy to ta, której używa sama gra, ale `System.ExecuteCommand`
  nie daje odczytu zwrotnego, więc status pozostaje „wymaga testu w grze”, nie „RealGameVerified”. Podobnie nie ma dowodu,
  że przy obniżonym odczycie poziom bazowy faktycznie osiągnął cel — dlatego `sent`, nie `done`.

## SPFIX-1 (2026-12-27): trzy usterki z prawdziwej gry — naprawione w kodzie, wymagają ponownego testu

Źródło: sesja gry podstawowej 2026-12-27 04:00–04:49 (`trainer.log`, `history.json`).

- **Przedmioty z modów serwera w SP.** Gra podstawowa `inventory:CreateItem` tworzy tylko klasy z własnego
  `Tables.pak`; klasa istniejąca wyłącznie w `%LOCALAPPDATA%\KcdMp\servermods` nie powstaje i liczba sztuk się
  nie zmienia. Wcześniej każda taka pozycja czekała pełne okno potwierdzenia (~3 s) i kończyła się „NIE
  potwierdzono”. Naprawa: `ItemGrantRequest.base_game_known` + natychmiastowa odmowa `unknown_mod_item` z nazwą
  moda (`sp_item_grant.cpp`); katalog poza KCD:MP domyślnie je ukrywa (`known_classes_only`), filtr „Źródło: mody”
  nadal pokazuje. **Ograniczenie trwałe:** przedmioty tylko-modowe da się dodać wyłącznie w sesji KCD:MP na serwerze,
  który je ma (przez `kt_grant`) — nie w grze podstawowej.
- **Poziomy atrybutów: efektywny vs bazowy.** `soul:GetStatLevel` zwraca poziom **efektywny**, który stan postaci
  (debuffy, obciążenie) obniża poniżej poziomu **bazowego** ustawianego przez `AdvanceToStatLevel` — w grze dwa
  atrybuty czytały identyczne 28.9963, więc porównanie `efektywny >= cel` dawało fałszywe „poziom się nie zmienił”.
  SPFIX-1 próbował czytać bazę przez `GetStatLevelRelative`/`GetSkillLevelRelative` i twierdził, że to poziom bazowy
  — **skorygowane w SPFIX-2** (patrz sekcja wyżej): te nazwy to metody refleksji `I_Soul`, nie potwierdzone funkcje
  Lua; trener ich już nie używa i klasyfikuje wynik po samym `GetStatLevel`/`GetSkillLevel` (obniżony odczyt → `sent`,
  nigdy fałszywe `done`/`fail`).
- **unlock_abilities to komenda konsoli, nie cvar (HIPOTEZA).** `wh_rpg_UnlockAll` prawdopodobnie jest komendą
  (`wh_rpg_unlockAll 1` w skrypcie gry `Quests/Debug/Haste/rpg.xml`), a nie zmienną — `System.GetCVar` zwracał dla niej
  nil w grze (4/4). SPFIX-1 wydawał komendę co przebieg i bez obsługi ochrony zmiennej — **skorygowane w SPFIX-2**
  (patrz wyżej): komenda raz na włączenie, fallback z chronionej zmiennej na komendę, przywracanie przy wyłączeniu gdy
  zmienna odczytywalna. `System.ExecuteCommand` nie daje odczytu zwrotnego, więc status pozostaje „wymaga testu w grze”.

## UNIFY-1 (2026-12-27): wygląd menu po usunięciu zakładki „Multiplayer" — nie sprawdzony w grze

Usunięto zakładkę „Multiplayer"; status serwera i ustawienia companiona są teraz na stronie Status
(`MainWindow::draw_server_section`), ekwipunek z API serwera na stronie Przedmioty. To zmiana wyłącznie w kodzie i testach
jednostkowych — **nie oglądana w prawdziwej grze** (status najwyżej „wymaga testu w grze"). Trzeba sprawdzić w kliencie 0.54.0:
czy strona Status poprawnie pokazuje kartę „Sesja" i companion w sesji KCD:MP oraz że brak osobnej zakładki niczego nie gubi.
Procedura: `MP_REAL_TEST_REPORT.md`. Nie oznaczać jako działające bez tego testu (NEEDS HUMAN TEST). Launcher KCD:MP działał w
czasie builda — smoke DLL pominięty (`--no-smoke`), zgodnie z zasadami nic nie wstrzykiwano. Codex (niezależny przegląd)
niedostępny do 2027-01-14 — przegląd tylko własny.

## SP-4 (2026-12-28): gracz i skradanie — zaimplementowane natywnie; `player.unlock_all_perks` zaimplementowane w zadaniu 102 (czyta tabelę perków gry)

Osiem funkcji z `../KCD2Trainer-SP/lua/runtime/10_player.lua` i `14_combat.lua` zaimplementowano natywnie przez
kanał skryptowy gry (wzorzec `PlayerToggle`/`player_features`, akcje przez `sp_game_actions`), status `Tested`
(„wymaga testu w grze"):
- `player.no_bleeding` — `soul:HealBleeding(1, part)` dla sześciu części ciała co pół pasu; gra nic nie zwraca do
  odczytu → wynik „sent", bez atrapy sukcesu.
- `player.regen` — `soul:SetState('health', min(max, h + max*procent*dt))` póki zdrowie < maksimum; pierwszy pas tylko
  ustawia zegar (dt = 0), kolejne dodają udział maksimum na sekundę. Suwak 1–100%/s, domyślnie 5.
- `player.speed` — `actor:SetSpeedMultiplier(mnożnik)` co pas (idempotentne), `1` przy wyłączeniu. Suwak 0,25–5×.
- `player.noclip` — `SetColliderMode(1)` (bez kolizji i grawitacji) + `player:SetFlyMode(2)`; przy wyłączeniu
  `SetFlyMode(0)` + `SetColliderMode(0)`. Wymaga postaci, więc przywracane po sprawdzeniu postaci, nie w sekcji cvar.
- `player.super_jump` — akcja z wartością siły (suwak 1–40, klawisz = siła domyślna 8): `AwakePhysics(1)` +
  `AddImpulse` w górę skalowane masą postaci (`GetPhysicalStats().mass`, domyślnie 80). Port z V1 `player.impulse`
  (dir {0,0,1}). Brak podglądu z gry → „sent". **Auto-skok sterowany klawiszem skoku nie jest realizowany**: V2 nie ma
  ścieżki overlay do wzmacniania klawisza skoku gry w locie; akcja stosuje impuls na żądanie z przycisku.
- `stealth.invisible` — buff `test_invisible` (`07db9dfd-…`) przez `soul:AddBuff`, usuwany przy wyłączeniu; dodawany
  ponownie co 3 s jak buff braku obrażeń od upadku, żeby wczytany zapis go odzyskał.
- `stealth.boost` — buffy `boost_stealth` (`67ad3acc-…`) i `stealth_lowerVisibilityArea` (`2e9634d8-…`), oba usuwane
  przy wyłączeniu.
- `player.clear_wanted` — `Game.SetWantedLevel(0)` (akcja). Brak podglądu z gry → „sent".

GUID-y buffów i nazwy metod (`HealBleeding`, `SetSpeedMultiplier`, `SetColliderMode`, `SetFlyMode`, `AddImpulse`,
`SetWantedLevel`, `AddBuff`) pochodzą z działającego runtime V1 (w V1 niepotwierdzone w grze). Jeśli KCD2 0.54.0 je
zmienił, odpowiedni pas zgłosi błąd (`assert`/`pcall`), a przełącznik po serii błędów wyłączy się z powodem — bez
cichej atrapy. Wszystkie wyłączone w sesji KCD:MP (D7). **Do sprawdzenia w grze.**

`player.unlock_all_perks`: **zaimplementowane natywnie (zadanie 102, 2026-12-28), status `Tested` („wymaga testu w
grze”).** Wcześniejsza notatka zakładała, że V2 musi sam dostarczyć GUID-y perków (parsowanie `perk.xml` → `KT2PERKS` →
`AddPerk`) — to założenie było błędne. V1 wcale nie parsuje `perk.xml` w trenerze: `KT.db_rows('perk')` czyta tabelę
perków **z samej gry** przez globala `Database` (`LoadTable`/`GetTableInfo`/`GetTableLine`, wołane bez `self`, dokładnie
tak jak w `01_core.lua`), a potem `soul:AddPerk(perk_id)` dla każdego wiersza. Port do V2 (`ActionKind::UnlockAllPerks`,
`sp_game_actions.cpp`) robi to samo przez kanał skryptowy gry na głównym wątku — **trener nie dostarcza żadnych GUID-ów
perków.** Klasyfikacja STATE-1: perk liczony jako odblokowany tylko, gdy ponowny odczyt `HasPerk` potwierdzi go po
`AddPerk` (`done`: „odblokowano atutów: N (już miało: M)” albo „wszystkie atuty już odblokowane”); perk, na którym
`AddPerk` się wykonał, ale `HasPerk` nie potwierdził, to `sent`, nigdy fałszywy sukces. Brak globala `Database` albo
pustej tabeli perków = uczciwy `fail` z powodem. Wyłączone w sesji KCD:MP (D7). **Do sprawdzenia w grze** (procedura:
`MP_REAL_TEST_REPORT.md`, sekcja SP-4; w szczególności czy `Database.LoadTable('perk')` i `soul:HasPerk`/`AddPerk`
istnieją w KCD2 0.54.0 — pochodzą z działającego runtime V1, w V1 niepotwierdzone w grze).

## SP-3 (2026-12-27): wizualne — zaimplementowane natywnie; `mp.camera_fov` niedostępne z udokumentowanego powodu

Sześć funkcji wizualnych z `../KCD2Trainer-SP/lua/runtime/15_visuals.lua` zaimplementowano natywnie przez kanał
skryptowy gry (wzorzec `PlayerToggle`/`player_features`), status `Tested` („wymaga testu w grze"):
- `visuals.hide_hud`/`hide_compass`/`hide_stats`/`hide_cursor_dot` — konsolowe zmienne gry `wh_ui_ShowHud`,
  `wh_ui_showCompass`, `wh_ui_ShowStats`, `wh_pl_showfirecursor` ustawiane na 0; oryginał zapamiętany i przywracany
  (`cvar`/`cvar_back` z `KT2F.cv`). Nazwy zmiennych pochodzą z działającego runtime V1 (w V1 niepotwierdzone w grze).
  Jeśli KCD2 0.54.0 je zmienił, `cvar()` zgłosi błąd i po 20 nieudanych próbach przełącznik się wyłączy z powodem —
  bez cichej atrapy. **Do sprawdzenia w grze.**
- `visuals.always_clean` — `actor:WashDirtAndBlood(1)` co ~2 s.
- `visuals.fov` — mnożnik pola widzenia; `System.GetViewCameraFov` zdejmuje bazę raz, `SetViewCameraFov(base*mnożnik)`
  co klatkę (gra zeruje FOV), przywrócenie bazy przy wyłączeniu. `GetViewCameraFov`/`SetViewCameraFov` pochodzą z
  runtime V1 (niepotwierdzone w grze) — jeśli ich brak, FOV pozostaje bez zmian (pcall wokół odczytu), a przywrócenie
  po wielu błędach zgłosi „NIE udało się przywrócić". **Do sprawdzenia w grze.**

Wszystkie sześć są wyłączone w sesji KCD:MP (D7: klient KCD:MP blokuje kanał skryptowy klienta) — to wejście do
ustalenia dostępności, nie osobny tryb.

`mp.camera_fov`: **Unavailable z udokumentowanego powodu.** Dokumentacja KCD:MP 0.54.0
(`C:/Users/lukib/Downloads/kcdmp-054-docs`) nie udostępnia zmiany pola widzenia własnej, swobodnej kamery gracza.
Parametr `fov` istnieje wyłącznie w `SetCamera` (`KcdMp-client.d.lua`) i `SetPlayerCamera` (`c-plugins.txt`), które
przejmują widok sztywną kamerą ustawioną w punkcie patrzącym na inny punkt (`fov = nil` = własne FOV gracza); nie ma
wywołania ustawiającego FOV własnej kamery gracza, a skrypty klienta ogranicza guard KCD:MP (sprawdzone 2026-12-27).
Nie obchodzimy guardu — zgodnie z granicą zakresu to funkcja „niedostępna z udokumentowanego powodu".

## SP-2 (2026-12-26): `ranged.aim_assist` — brak odpowiednika w V1 i brak udokumentowanego API gry

Status w rejestrze: **NotImplemented** z konkretnym powodem (nie `kPortedReason`). W macierzy: „nie realizowana (brak API gry, KNOWN_ISSUES.md SP-2)”.

**Dlaczego nie zaimplementowane (nie domysł — ustalony fakt):**
- W V1 **nie ma takiej funkcji w ogóle**: `../KCD2Trainer-SP/lua/runtime/14_combat.lua` nie definiuje `aim_assist` (grep po `lua/`
  znajduje tylko `ranged.steady_aim`). Pozostałe cztery funkcje SP-2 mają w V1 jawny mechanizm; `aim_assist` nie.
- Gra nie udostępnia udokumentowanego wywołania skryptowego (przez kanał `kt_out`/Lua silnika), które naginałoby tor pocisku
  albo przyciągało celowanie do celu. Mechanizmy V2 (`player_features`, `sp_game_actions`) działają wyłącznie przez
  `soul:*`/`System.*`/globalne tabele — a te nie mają takiej funkcji.
- Implementacja wymagałaby hooka kodu celowania/toru pocisku w pamięci gry (AOB/RTTI), czyli **nieudokumentowanego interfejsu** —
  poza mechanizmem „gra przez własny kanał skryptowy” tego zadania. Nie zgadujemy (polecenie SP-2).

**Co by to odblokowało (gdyby kiedyś):** warstwa natywna hooka celowania (`Category::Ranged`), nie most Lua. Dziś brak dowodu, że
takie API/offsety istnieją i są stabilne w 0.54.0.

**Reszta SP-2 jest zaimplementowana natywnie** (status `Tested`, „wymaga testu w grze”): `ranged.steady_aim`
(perk `perk_steady_hand` przez `soul:AddBuff`), `ranged.infinite_ammo` (amunicja z katalogu `ItemCategory::Ammo` →
`inventory:CreateItem`), `ranged.max_marksmanship`, `damage.kill_target`, `damage.heal_target` (celowanie przez kamerę +
`GetEntitiesInSphere` + `soul:DealDamage`). Wszystkie SP-only (w KCD:MP wyłączone, D7).

## SP-1 (2026-12-26): `sword.auto_block`, `sword.auto_combo`, `sword.combat_advisor` — brak udokumentowanego API gry

Status w rejestrze: **NotImplemented** z konkretnym powodem (nie `kPortedReason`). W macierzy: „nie realizowana (brak API gry)”.

**Dlaczego nie zaimplementowane (nie domysł — ustalony fakt):**
- W V1 (`../KCD2Trainer-SP/src/trainer/features/registry.cpp:27-29`) te trzy funkcje są `K::Unavailable` — **nigdy nie
  zbudowane**, mają tylko etykiety i18n (`src/trainer/ui/i18n.cpp:38-40`), zero kodu Lua w `lua/runtime/14_combat.lua`.
- Gra nie udostępnia udokumentowanego wywołania skryptowego (przez kanał `kt_out`/Lua silnika), które: wymusza blok/parowanie
  (`auto_block`), łączy ataki w kombinację (`auto_combo`) albo odczytuje następny atak przeciwnika pod nakładkę-podpowiedź
  (`combat_advisor`). Mechanizmy V2 (`player_features`, `sp_game_actions`) działają wyłącznie przez `soul:*`/`System.*`/globalne
  tabele — a te nie mają takich funkcji.
- Implementacja wymagałaby hooka maszyny stanów walki/wejścia/animacji w pamięci gry (AOB/RTTI), czyli **nieudokumentowanego
  interfejsu** — poza mechanizmem „gra przez własny kanał skryptowy” tego zadania. Nie zgadujemy wywołań, których nie potwierdza
  ani V1, ani tabele gry, ani dokumentacja (polecenie SP-1).

**Co by to odblokowało (gdyby kiedyś):** warstwa natywna hooka walki (`Category::Combat`), nie most Lua. Dziś brak dowodu, że
takie API/offsety istnieją i są stabilne w 0.54.0 — dlatego NotImplemented, nie Unavailable „na zawsze”.

## GŁÓWNY PROBLEM — ROZWIĄZANY, POTWIERDZONY W PRAWDZIWEJ GRZE (2026-12-22): kamera obracała się przy otwartym menu

**REAL-GAME TEST PASSED — Single Player (2026-12-22).** Użytkownik potwierdził bezpośrednio: INSERT
otwiera menu; kamera przestaje reagować na ruch myszy przy otwartym menu; menu można obsługiwać;
menu można wielokrotnie otwierać/zamykać bez degradacji; sterowanie wraca natychmiast po zamknięciu
menu; renderer D3D12 przechodzi do `Active`; overlay działa w rzeczywistym procesie gry. Log
potwierdzający: `Dx12Renderer: status NotImplemented -> Active`, `independent Present observed
within 10s`, `menu opened ... foreground is now the focus-trap window as expected`. Sekcja poniżej
(historia przed rozwiązaniem) zachowana w całości — nie usuwamy historii nieudanych podejść.

### Historia problemu (przed rozwiązaniem, stan na 2026-12-21)

### Zgłoszony przez użytkownika, potwierdzony w prawdziwym KCD2 (nie tylko testy jednostkowe)

Po naciśnięciu INSERT menu ImGui wyświetla się poprawnie, kursor jest dostępny, kliknięcia w menu
działają — ale ruch myszą nadal obraca kamerę Henryka. Po zamknięciu menu sterowanie wraca do normy.

### Nieudane podejścia (chronologicznie) — NIE powtarzać bez nowych dowodów

1. **Klasyfikacja `WM_INPUT` wg typu (mysz/klawiatura) + blokowanie przy "hover" (`WantCaptureMouse`).**
   Wynik: nie naprawiło problemu (nie przetestowane osobno w grze przed kolejną iteracją — patrz #2).
   Dlaczego się nie powiodło (ustalone post factum): `WantCaptureMouse` to flaga "hover" ImGui,
   prawdziwa tylko gdy kursor OS jest fizycznie nad widgetem ImGui w danej klatce — gra re-centruje/
   przypina kursor niezależnie od menu, więc ta flaga praktycznie nigdy nie staje się `true` w realnej
   rozgrywce.

2. **Blokowanie `WM_INPUT` myszy zawsze, gdy menu otwarte (nie tylko przy hover), z wyjątkiem
   zwolnienia przycisku.** Diagnostyka z dwóch realnych sesji: `raw mouse: 0 received` w OBU — gra w
   ogóle nie generuje `WM_INPUT` dla myszy w tym kontekście. **Ten eksperyment był więc od początku
   skazany na brak efektu obserwowalnego (nie dlatego, że logika była zła, tylko dlatego, że kanał,
   który blokowaliśmy, nigdy nie był używany).** Diagnostyka telemetryczna (`MouseCaptureDiagnostics`,
   `src/render/win32_input.cpp`) została dodana właśnie po to, by to wykryć zamiast zgadywać dalej.

3. **To samo podejście zastosowane do `WM_MOUSEMOVE`/przycisków/kółka (legacy mouse), zamiast
   bramkowania po `WantCaptureMouse` — blokowanie zawsze, gdy menu otwarte, z wyjątkiem zwolnienia
   przycisku.** Diagnostyka: `legacy mouse: 339/134 received, 0 swallowed` w DWÓCH sesjach, kamera
   kręciła się cały czas. Przyczyna: dokładnie ten sam błąd co #1 (hover nigdy nie trafiał `true`),
   tym razem potwierdzony dla legacy mouse. **Poprawka (blokowanie po stanie menu, nie po hover)
   została wdrożona (`is_legacy_mouse_capture_active()`, commit `ef9a0d0`), ale do 2026-12-21 WCIĄŻ
   NIE POTWIERDZONA w realnej grze** — audyt V1 (patrz niżej) sugeruje, że nawet ta poprawka może nie
   wystarczyć, jeśli gra czyta kamerę przez kanał całkowicie niewidoczny dla komunikatów Win32
   (DirectInput, `GetRawInputBuffer`).

### Dlaczego żadne z powyższych nie mogło zadziałać niezależnie od szczegółów implementacji

Audyt V1 (`KCD2Trainer-SP`, 2026-12-21, patrz `V1_V2_COMPARISON.md`) ujawnił, że V1 w ogóle nie
rozwiązuje tego na poziomie klasyfikacji komunikatu. V1 kradnie aktywację okna gry
(`SetForegroundWindow`) na rzecz własnego okna, gdy menu jest otwarte. Okno, które nie jest aktywnym
oknem pierwszoplanowym, nie dostaje wejścia od Windows **niezależnie od mechanizmu, przez który gra by
je czytała** — `WM_INPUT`, `WM_MOUSEMOVE` czy DirectInput. To wyjaśnia, dlaczego wszystkie trzy
powyższe próby (wszystkie na poziomie komunikatów, na oknie które nigdy nie traciło aktywacji) nie
mogły rozwiązać problemu, niezależnie od tego, jak dokładnie były napisane.

**Port tego mechanizmu do V2 (`is_exclusive_fullscreen()` + kradzież aktywacji + okno-pułapka na
dedykowanym wątku) zaimplementowany i zrecenzowany (3 rundy, wszystkie znaleziska naprawione) na
2026-12-22 — zobacz `PROJECT_STATE.md` po aktualny status i `WORKLOG.md` po pełną historię rund.**

### Pytania, które mogła rozstrzygnąć WYŁĄCZNIE test w prawdziwej grze (nie dało się ich osądzić statyczną analizą kodu)

Zebrane przez niezależną recenzję portu. Stan na 2026-12-22, po pierwszym udanym teście w grze:

1. **Czy `MA_NOACTIVATE` faktycznie powstrzymuje Windows przed oddaniem aktywacji wątkowi gry —
   ODPOWIEDŹ: TAK, potwierdzone.** Użytkownik zgłosił, że menu dało się obsługiwać (klikać) przy
   otwartym menu i kamera pozostawała zablokowana — gdyby `MA_NOACTIVATE` nie działał
   międzywątkowo, pierwsze kliknięcie oddałoby aktywację z powrotem do gry, co użytkownik by
   zauważył (kamera odblokowałaby się od razu po kliknięciu). To się nie stało.
2. **Czy ukryte okno 0×0 faktycznie przejmuje realną aktywację/fokus — ODPOWIEDŹ: TAK, potwierdzone**
   wprost logiem `foreground is now the focus-trap window as expected`.
3. Czy KCD2 ogranicza/zatrzymuje własne `Present()` przy utracie aktywacji — **nie zaobserwowano
   problemu** w potwierdzonej sesji (overlay i gra działały płynnie przez cały test), ale nie było
   to mierzone bezpośrednio (np. licznikiem FPS) — traktować jako wstępnie rozwiane, nie formalnie
   zmierzone.
4. Czy "osierocony" `WM_KEYUP` dla ESC powoduje widoczną reakcję w KCD2 — **nie zgłoszono żadnego
   problemu**, ale użytkownik nie był proszony o sprawdzenie tego konkretnie (np. czy ESC po
   zamknięciu menu przez trainer nie otwiera też własnego menu pauzy gry). **Do sprawdzenia przy
   następnym teście.**
5. Czy klawisz trzymany w momencie kradzieży aktywacji (np. W) dostaje swoje zwolnienie z powrotem
   do gry, czy zostaje zawieszony — **nie zgłoszono problemu z zawieszonym ruchem**, ale nie był to
   celowy test tego konkretnego scenariusza (trzymać klawisz, otworzyć menu, zwolnić klawisz, czy
   postać faktycznie przestaje się ruszać). **Do sprawdzenia przy kolejnej okazji**, razem z
   Alt+Tab (patrz `PROJECT_STATE.md`).

**Pytanie 6 — ZAMKNIĘTE (2026-12-22):** zmiana rozdzielczości/trybu wyświetlania przy aktywnym
overlayu — użytkownik potwierdził w drugim teście w prawdziwej grze: **działa bez crasha, bez
artefaktów.** To była podstawa jedynego warunkowego Important z audytu finałowego Stage 2A (hook
`ResizeBuffers1` niehookowany; `is_exclusive_fullscreen()` surowy wskaźnik bez śledzenia cyklu
życia) — oba pozostają niezaimplementowane, zgodnie z rekomendacją audytu "przetestuj, nie zgaduj".

### Niespójność logu powrotu fokusu (2026-12-22, obserwacja z sesji testowej, NIE naprawiana bez dowodu błędu funkcjonalnego)

W części sesji po zamknięciu menu trainer.log pokazał:
```
win32_input: menu closed - attempted to return foreground activation to the game window;
SetForegroundWindow reported success, foreground is now NOT the game window - the return may not
have taken effect
```
W innych sesjach (i w tej samej sesji innym razem) ta sama operacja zalogowała oczekiwany wynik:
`foreground is now the game window as expected`.

**Analiza (bez zmiany mechanizmu — zgodnie z zasadą "nie dowieziono błędu funkcjonalnego, nie
dotykamy działającego kodu"):**

- Ten log pochodzi z `execute_foreground_action()` (`win32_input.cpp`, gałąź `kReturnToGame`):
  woła `SetForegroundWindow(return_to_hwnd)`, a zaraz potem, **bez żadnego opóźnienia, na tym samym
  wątku**, `GetForegroundWindow()` do weryfikacji.
- **Kluczowy fakt:** w obecnej architekturze (od rundy 1 poprawek) przejście zamknięcia menu jest
  zwykle wykrywane na wątku okna-pułapki (gdy to ONO odbiera INSERT/ESC), więc `SetForegroundWindow`
  jest wołane z WĄTKU OKNA-PUŁAPKI, celując w okno gry należące do INNEGO wątku (ten sam proces,
  różne wątki).
- **Korekta po finałowym audycie Stage 2A (2026-12-22):** poprzednia wersja tej notatki błędnie
  powoływała się na "udokumentowaną semantykę Win32" jakoby `TRUE` z `SetForegroundWindow` oznaczało
  tylko "żądanie przyjęte" — dokumentacja Microsoftu mówi w rzeczywistości coś przeciwnego (nonzero =
  okno zostało faktycznie wyniesione na pierwszy plan). To był błąd w uzasadnieniu, poprawiony. **To
  pozostaje jednak technicznie wiarygodna HIPOTEZA, nie potwierdzony fakt:** przy aktywacji
  międzywątkowej w obrębie tego samego procesu `SetForegroundWindow` z wątku pułapki może od razu
  przełączyć "kolejkę pierwszoplanową", ale faktyczne okno aktywne tej kolejki ustawia się dopiero,
  gdy wątek gry przetworzy zdarzenie aktywacji — `GetForegroundWindow()` wywołane natychmiast po
  (bez żadnego opóźnienia, na tym samym wątku co `SetForegroundWindow`) mogłoby więc zwrócić `NULL`
  w trakcie tego przejścia, co wyglądałoby dokładnie jak obserwowana niespójność.
- **Dowód, że to NIE jest błąd funkcjonalny:** użytkownik potwierdził wprost w TEJ SAMEJ sesji, że
  "sterowanie wraca po zamknięciu menu" za każdym razem, włącznie z sesjami, w których ten log się
  pojawił. Gdyby aktywacja faktycznie nie wróciła do gry, kamera/klawiatura pozostałyby martwe —
  czego użytkownik nie zgłosił. To wskazuje na **różnicę czasową w odczycie, nie na rzeczywiste
  niepowodzenie powrotu aktywacji**.
- **Decyzja: NIE zmieniamy mechanizmu `focus-trap`** (dokładnie jak wymaga zadanie) — nie ma dowodu
  błędu użytkowego, tylko niespójność w samej diagnostyce odczytu.
- **Poprawka diagnostyki zaimplementowana po finałowym audycie (2026-12-22, nieinwazyjna, bez zmiany
  zachowania):** log teraz zapisuje faktyczny uchwyt zwrócony przez `GetForegroundWindow()`, nie
  tylko binarne "tak/nie zgadza się z celem". `NULL` w tym miejscu potwierdzi hipotezę wyścigu
  (nikt jeszcze nie jest oknem pierwszoplanowym w trakcie przejścia); jakikolwiek INNY, konkretny
  uchwyt (ani pułapka, ani gra) wskazywałby na realny problem wart dalszego dochodzenia. To jedyna
  zmiana kodu w tym miejscu — bez opóźnień, bez ponownych prób, bez zmiany logiki kradzieży/zwrotu
  aktywacji.

## Znaleziska Minor z finałowego audytu Stage 2A (2026-12-22, niezależna recenzja całej gałęzi)

Żadne z poniższych nie zablokowało uznania Stage 2A za ukończony (0 Critical, 0 Important —
jedyny warunkowy Important zamknięty 2026-12-22, patrz wyżej i `PROJECT_STATE.md`). Trzy pierwsze naprawione od razu (tanie, jednoznacznie
uzasadnione, bez dotykania mechanizmu focus-trap); reszta udokumentowana jako świadome,
nieprzetestowane ograniczenia, bez zmian w kodzie.

**Naprawione (commit — patrz `WORKLOG.md`):**
- Nieudany reinit GPU (`dx12_renderer.cpp`, gałąź porażki `reinit_gpu_resources`) nie wołał
  `release_gpu_resources()` — mogło to zostawić żywe referencje do `device_`/back bufferów aż do
  następnej próby (do 60 wywołań backoffu), blokując `ResizeBuffers` gry przez ten czas. Wymaga
  porażki reinitu PO udanym `GetDevice`/`GetBuffer`, czyli praktycznie tylko po realnej utracie
  urządzenia — nieprzetestowane w grze, ale poprawka jest tania i bez ryzyka.
- Okno wyścigu przy patchowaniu slotu vtable w `dx12_hook.cpp` (`try_patch`): oryginalny wskaźnik
  był zapisywany PO podmianie slotu (`InterlockedExchange`), nie przed — Present gry trafiający w
  to mikrosekundowe okno dostałby błędny `E_UNEXPECTED`. Naprawione przez zamianę kolejności
  (zapisz oryginał, potem podmień slot).
- `kt::log::info` w `DllMain` na ścieżce zakończenia procesu (`entry.cpp`, `lpReserved != nullptr`)
  brał mutex loggera — jeśli inny wątek zabity przez `ExitProcess` trzymał ten mutex w trakcie
  zapisu do pliku, `DllMain` mógłby zawisnąć i gra nie zamknęłaby się. Usunięto to jedno wywołanie
  logu na tej konkretnej ścieżce (proces i tak kończy działanie, nie ma kto przeczytać loga).
- Diagnostyka powrotu fokusu (patrz sekcja wyżej) — log zapisuje teraz faktyczny `GetForegroundWindow()`,
  nie tylko tak/nie.

**Udokumentowane, NIE naprawiane (brak dowodu błędu funkcjonalnego lub poza uzasadnionym zakresem
tego audytu — każde poniżej wymaga realnego testu w grze, zanim cokolwiek się zmieni w kodzie):**
- **Alt+Tab z otwartym menu z zewnątrz procesu gry — obsłużony od 2026-12-28 (FIX-INPUT-FOCUS), NIE
  potwierdzony w grze.** Wcześniej: żadnej reakcji na `WM_ACTIVATE`/`WM_ACTIVATEAPP`, okno gry
  odzyskiwało aktywację z zewnątrz, kamera znów się obracała mimo widocznego menu, aż do ręcznego
  przełączenia menu. Teraz `subclass_wndproc` na `WM_ACTIVATE`/`WM_ACTIVATEAPP` (po przekazaniu
  komunikatu grze) sprawdza, czy to **zyskanie** aktywacji (`activation_message_is_activating`) przy
  wciąż otwartym menu, i jeśli tak — **ponawia tę samą kradzież aktywacji** co przejście otwarcia
  (`foreground_action_on_game_reactivated`, tą samą bramką exclusive-fullscreen; ponowienie oddaje
  fokus oknu-pułapce, co powoduje `WA_INACTIVE` okna gry — nie jest to zyskanie aktywacji, więc nie
  zapętla się). Pokrywa to Alt+Tab z powrotem do gry **oraz** przywrócenie gry z paska zadań
  kliknięciem w ikonę (też `WM_ACTIVATEAPP`). Testy jednostkowe (`test_win32_input.cpp`, 5 nowych):
  decyzja ponowienia i klasyfikacja `WM_ACTIVATE`/`WM_ACTIVATEAPP` — sam `SetForegroundWindow` nadal
  poza zasięgiem testów hosta (ta sama granica co przy otwarciu/zamknięciu). **Wymaga testu w grze**
  (`MP_REAL_TEST_REPORT.md`, sekcja FIX-INPUT-FOCUS). Osobno, bez zmian: kliknięcie **wprost w okno
  gry** (nie w ikonę na pasku) przy otwartym menu dalej dostaje `MA_NOACTIVATE` celowo (D5), więc nie
  reaktywuje gry — to zachowanie zamierzone, nie luka.
- **Klawisz trzymany w momencie kradzieży aktywacji** (np. W) — `focus_trap_wndproc` połyka KAŻDY
  `WM_KEYUP`, więc zwolnienie takiego klawisza nigdy nie dociera do okna gry. Nieprzetestowane, czy
  powoduje to "zawieszony" ruch do czasu ponownego naciśnięcia tego samego klawisza. To jest
  wyjątek od ogólnej zasady tego projektu "zwolnienie zawsze przechodzi" (patrz skill
  `input-capture-debugging`) — zasada tam opisana jako bezwzględna, w rzeczywistości ma ten jeden,
  udokumentowany wyjątek.
- **`check_distribution.sh` to denylista, nie allowlista** — wyłapie znane złe DLL-e MinGW/MSYS, ale
  nie nową zależność spoza listy (np. `zlib1`, `libgomp`, `libzstd`, dowolny `msys-*.dll`), gdyby
  kiedyś trafiła do importów. Działa poprawnie dziś; ryzyko czysto na przyszłość.
- **Rzadki (opisany przez recenzenta jako "bardzo wąska kombinacja") wyścig przy reinicie
  okna-pułapki na NOWY HWND w trakcie, gdy poprzedni wątek pułapki wciąż się zamyka** — porzucony,
  przeterminowany wątek może skasować uchwyt NOWEGO wątku. Wymaga konkretnego, mało prawdopodobnego
  zbiegu w czasie (Present trzymający `state_mutex_` w trakcie reinitu NA NOWY HWND, czekający na
  wątek pułapki, który akurat sam czeka na ten sam mutex). Nie dotyczy zwykłego reinitu na TYM SAMYM
  HWND (najczęstszy przypadek device-loss), tylko zmiany okna.
- Pojedyncza porażka `CreateWindowExW`/`RegisterClassExW` przy tworzeniu okna-pułapki wyłącza
  kradzież aktywacji do końca sesji (bez automatycznego ponawiania) — zdegradowane do samego
  filtrowania komunikatów, bez crasha.

## Inne znane ograniczenia (nie błędy per se, świadome kompromisy)

- Zwolnienie przycisku myszy (raw input i legacy) zawsze przechodzi do gry, nawet gdy menu otwarte —
  świadomy kompromis chroniący przed zawieszonym przyciskiem; skutek uboczny: gra może zobaczyć
  "release" bez pasującego "press" (oceniono jako niskie ryzyko, nieweryfikowalne wprost bo KCD2 jest
  closed-source).
- `WM_LBUTTONDBLCLK`/`RBUTTONDBLCLK`/`MBUTTONDBLCLK`, `WM_XBUTTONDOWN/UP`, `WM_MOUSEHWHEEL` nie są
  klasyfikowane przez `is_mouse_message()` i nie są objęte żadnym blokowaniem — nieistotne dla ruchu
  kamery, ale warto wiedzieć przy dalszej pracy nad input managerem.
- Diagnostyka `MouseCaptureDiagnostics` liczy tylko to, co dotarło do naszego hooka — `N == 0` nie
  dowodzi jednoznacznie DirectInput/`GetRawInputBuffer`; jest też zgodne z obsługą `WM_INPUT`
  bezpośrednio w pętli komunikatów gry (przed dispatchem) albo z innym `hwndTarget` rejestracji raw
  inputu. Nie przedstawiać tego jako rozstrzygnięty dowód.

## Stage 2B — ograniczenia świadomie przyjęte w pierwszym wycinku (Player State Panel, 2026-12-22)

- **Brak fallbacku `WindowMessage` dla hooka głównego wątku.** `tick_hook.*` portuje z V1-owego
  `hook.cpp` wyłącznie tryb vtable-slot; V1 ma dodatkowo słabszy fallback (subclassing okna gry).
  V2 go nie ma. **Zaktualizowane 2026-12-22 (Stage 2B MP):** pula prób attach była błędem.
  5×200 ms nie mogło wystarczyć, co pokazuje sekcja „Diagnoza: GameEngine attach w MP” niżej.
  Teraz jest 180×1 s z logowaniem tylko przy zmianie powodu. Fallback okna nadal nie jest
  sportowany, bo nie ma dowodu, że jest potrzebny.
- **`main_tick_hook_install()` czyta `*slot` bezpośrednio, z pominięciem `MemoryReader`.**
  Niezależna recenzja (2026-12-22) to zauważyła jako odstępstwo od reguły projektu ("każdy odczyt
  pamięci silnika idzie przez `MemoryReader`", `memory.hpp`) — ale potwierdziła, że to wierny port
  identycznego wzorca z V1-owego `hook.cpp::install()`, nie nowy błąd, i że `character_manager_
  vtable` samo w sobie już jest zwalidowane przez RTTI zanim do tej funkcji dotrze. Zaakceptowane
  bez zmian — zmiana wymagałaby rozszerzenia `MemoryReader` o odczyt pojedynczego wskaźnika z
  adresu w tym samym procesie, co dziś nie jest potrzebne nigdzie indziej.
- **`soul:GetState` (ścieżka odczytu zdrowia/staminy) to niepotwierdzone zewnętrznie API.** Patrz
  `docs/DECISIONS.md` D6 i `docs/PROJECT_STATE.md` sekcja "Stage 2B" — pełne uzasadnienie i plan
  obronny (nigdy nie pokazuj zgadniętej liczby).

## Diagnoza: GameEngine attach w MP (2026-12-22) — PRZYCZYNA USTALONA, POPRAWKA ZAIMPLEMENTOWANA, NIE potwierdzona w grze

**Objaw (test użytkownika w kliencie KCD:MP 0.53.0, KCD2 1.5.6 Game Pass):**
- głosowanie gEnv dawało ten sam adres w 5/5 próbach z `votes=3 resolved=3`;
- `GameEngine: attach() failed after 5 attempts - gEnv not found or not initialised yet`;
- hook ticka nie powstał, a panel SP pokazywał `not polled yet`.

**Dowody (dwa niezależne logi tej samej sesji, dopasowane po odstępach, bo zegar `client.log`
jest przesunięty):**
- Adres z głosowania minus baza WHGame.dll z `client.log` daje dokładnie `WHGame.dll+0x49D6F00`.
  To **ten sam** gEnv, który zalogował sam klient KCD:MP, więc offsety i sygnatury są poprawne.
- `validate_genv` wymaga, by `gEnv+0x28` i `gEnv+0xA8` wskazywały obiekty z vtable `CScriptSystem`
  i `CXConsole`. Nasze próby trwały od +1,4 s do +4,8 s po wstrzyknięciu. KCD:MP zalogował
  `gEnv+0x028 -> CScriptSystem, gEnv+0x0a8 -> CXConsole` i `engine environment resolved: lua
  ready, console ready` dopiero około **+25 s** po wstrzyknięciu (i około 20 s po naszej ostatniej
  próbie). W SP log V1 pokazywał gotowość około 9–11 s po wstrzyknięciu.
- KCD:MP **nie** podmienia vtable `CScriptSystem`, `CXConsole` ani `CharacterManager` (lista
  „shadowed vtables” w `client.log` obejmuje tylko C_GameStartup, CSystem, CEntitySystem,
  CCryAction i CTimer). Walidacja przejdzie więc, gdy silnik będzie gotowy.

**Przyczyna:** wyłącznie czasowa. Okno prób (około 1 s) było kilkadziesiąt razy krótsze niż czas
do inicjalizacji silnika. To nie jest niezgodność modelu init z MP ani zły offset.

**Poprawka:**
- `run_bounded_retry` w pętli 180 × 1 s, z logowaniem tylko przy zmianie i flagą stop przy unload;
- `describe_genv_members` mówi, który członek gEnv nie jest jeszcze gotowy;
- szczegółowe linie `attach()` są logowane tylko przy zmianie.

**Niepotwierdzone:** wynik w grze, czyli linia `attach() succeeded on attempt N`. Procedura:
`docs/MANUAL_SMOKE_TEST_STAGE2B_MP.md`.

## Stage 2B MP — ograniczenia świadomie przyjęte (2026-12-22)

- **Most Lua klienta w MP nie jest używany i nie był testowany w tej sesji.** W teście
  użytkownika z 2026-12-22 bridge **nigdy nie został wywołany**, bo GameEngine nie zainicjalizował
  się wcześniej. Brak odmów `kt_out` w `client.log` tej sesji niczego więc nie dowodzi. Jedyny
  dowód odmowy pochodzi z sesji V1 z 2026-12-18 (39× `System.SetCVar('kt_out')`). Zgodnie z D7
  nie próbujemy go w MP i nie diagnozujemy guardu pod kątem ominięcia.
- **Zdrowie i stamina w MP wymagają companiona `kt_vitals` po stronie serwera.** Bez niego panel
  jest uczciwie `Unavailable`. Klient nie ma udokumentowanej drogi do tych danych.
- **Odpowiedź 200 companiona z wartościami prawdziwego gracza jest niezweryfikowana.** Lokalny
  serwer 0.52 nie przyjmuje klienta 0.53. Zweryfikowano 403, 404, 429 i pełną ścieżkę `not_linked`
  na prawdziwym procesie serwera. *(Od migracji do 0.54.0, D15: lokalny serwer 0.54.0 mówi protokołem 138 jak
  klient 0.53.0 i 0.54.0, więc przeszkoda protokołu zniknęła; odpowiedź 200 prawdziwego gracza nadal czeka na
  test przez `KcdMp_launcher.exe`, `MP_REAL_TEST_REPORT.md`.)*
- **Kształt `playerList` przy graczach online nie jest znany.** Przy 0 graczach serwer zwraca `[]`.
  Parser akceptuje stringi i obiekty z `name`. Inny kształt daje „cannot tell”, nie zgadujemy.
- **`companion_port` trzeba wpisać ręcznie w `mp.ini`.** Nie ma udokumentowanego sposobu, żeby
  serwer ogłosił port companiona klientowi natywnemu.
- **Powiązanie po adresie IP (kt_vitals 2.3.0, D14) nie odróżni gracza od nie-gracza z tego samego
  publicznego IP.** Ktoś z tej samej sieci, kto nie jest na serwerze, mógłby powiązać się z postacią
  przed trenerem gracza i odczytać jej zdrowie i ekwipunek; trener gracza pokaże wtedy `linked_elsewhere`.
  **Od kt_grant 1.3.0 (decyzja użytkownika D14, 2026-12-24) dostarczany `kt_settings.lua` pozwala też
  nadawać przedmioty przy takim powiązaniu (`allow_address_link = true`): taka osoba może wtedy dodać
  przedmioty cudzej postaci**, póki z tego adresu łączy się dokładnie jeden gracz (sprawdzane przy każdym
  nadaniu). Przy `allow_address_link = false` albo braku klucza nadania są odrzucane
  (`address_link_read_only`). Przy dwóch graczach z jednego
  IP, VPN albo przekierowaniu funkcje companiona są niedostępne z powodem. Niesprawdzone w prawdziwej
  grze: czy `GetPlayerIP` gracza i adres TCP trenera z tego samego komputera są równe (np. przy IPv6).
- **A-01 (naprawione w kt_vitals 2.4.1, 2026-12-25): nowy kod po restarcie Item Givera odrzucany jako
  `linked_elsewhere` mimo wygasłego poprzedniego linku.** `auto_link` nie sprawdzał `link_ttl` poprzedniego
  linku gracza. Teraz blokuje tylko link aktywny (ważny i niewygasły). **Ograniczenie, które zostaje
  (zamierzone, zasada „pierwszy aktywny link wygrywa”):** dopóki poprzedni link jest aktywny (domyślnie
  do 12 h, `link_ttl_minutes`), nowy kod tego samego gracza dostaje `linked_elsewhere`. Odblokowuje go
  wygaśnięcie TTL, rozłączenie i ponowne wejście na serwer albo `/kt_unlink`. Serwer nie ma dowodu, że nowy
  kod pochodzi od tego samego trenera, a nie od innej osoby z tego adresu, więc nie przełącza linku od razu.
  Trener ponawia zapytania i sam się powiąże po wygaśnięciu. Test w prawdziwej grze nie był wykonany.
- **Nieudane podejście (kt_vitals 2.3.0, wykryte 2026-12-24 na prawdziwym `KcdMp.Server` 0.52.0):**
  adres żądania brany z `tostring(tcp.Client.RemoteEndPoint.Address)` — NLua daje `"127.0.0.1: 1752773402"`
  (wartość + hash obiektu), więc porównanie z `GetPlayerIP` nigdy nie pasowało i każde powiązanie po
  adresie kończyło się `no_player_at_address`. Testy na mockach tego nie widziały (podają gotowy tekst).
  Poprawka 2.4.0: `Address:ToString()` i usuwanie przyrostka w `normalize_address`; dowód:
  `live_companion.sh … address` (0 → 3).
- **Format `GetPlayerIP` u prawdziwego gracza jest niesprawdzony** (gracz wirtualny zwraca `"127.0.0.1"`).
  Jeśli serwer podaje np. `ip:port`, powiązanie po adresie da `no_player_at_address` — trener pokaże powód;
  wymaga testu z prawdziwym klientem (`docs/MP_REAL_TEST_REPORT.md`).
- Kod linku nie trafia już do tekstów UI ani do powodów w `trainer.log` (od 2026-12-23).
- **Explicit unload (FreeLibrary) nie jest w pełni bezpieczny dla nowych wątków.** Problem jest
  utajony: w projekcie nic nie woła `FreeLibrary`, a zakończenie procesu pomija unload.
  - Worker MP jest czekany najwyżej 5 s. Timeouty WinHTTP są liczone per faza, więc trwające
    wywołanie może trwać dłużej.
  - Wątek init (attach do 180 s) nie jest dołączany (join).
  - Instalacja hooka ticka po unload jest wykluczona mutexem `g_hook_install_mutex` (recenzja I5).
  - Gdyby kiedyś dodano unload, oba wątki muszą trzymać własną referencję modułu
    (`FreeLibraryAndExitThread`).
- **Zaparkowane z recenzji (Minor):**
  - companion czyta nagłówek bajt po bajcie (`ReadByte`, do 2048 wywołań interop na klienta);
  - limit zapytań jest per adres IP, więc gracze za jednym NAT dzielą 4 zapytania na sekundę.
    Obejście: `rate_per_second` w `KtVitalsInit`.
- **`/kt_link` to celowo NIE komenda `secret`.** Recenzja I2 to sugerowała. Odrzucone:
  dokumentacja SDK mówi o handlerze komendy `secret`, że „must not log or store it”, a companion
  musi przechować kod.
- **Ponowne wykrycie trybu (recenzja I4) — rozwiązane.** Sesja zaczęta jako SP jest sprawdzana co 1 s przez cały
  czas gry (`trainer_entry.cpp`, `switch_to_multiplayer_if_detected`), także po instalacji hooka ticka. Sprawdzone
  w atrapie (`dll_smoke.sh`), nie w grze.

## Stage 3 (Item Browser) — ograniczenia (2026-12-22)

- **Tylko przeglądanie — dotyczyło Stage 3.** Dodawanie doszło później: w MP przez `kt_grant` na serwerze
  (`mp.item_grant`), w SP przez Lua gry (`items.sp_grant`). Oba niepotwierdzone w grze.
- **Nadpisania przez mody serwera** stosują semantykę „table patch” KCD2 (późniejszy rekord
  z tym samym `Id` wygrywa). Na danych użytkownika to 108 rekordów. **Nie potwierdzono w grze**,
  że KCD:MP ładuje mody w tej kolejności i z tą semantyką. Panel oznacza je jako „mod*” i pokazuje,
  co nadpisały.
- **Wybór serwera:** gdy w `servermods\` jest kilka folderów serwerów, wczytywany jest najnowszy
  (data modyfikacji). Panel mówi o tym w „Data notes”.
- **Mody w `Content\Mods\`** gry nie są wczytywane. Jest tam tylko `bspextra` (artefakt BSP),
  świadomie pominięty.
- **213 elementów ubioru bez `UiSound`** (176 z gry, 39 z modów) zostaje „Wearable
  (unclassified)”. Mamy tylko heurystykę po nazwie modelu, więc ich nie zgadujemy.
- **Braki w samych danych gry:**
  - 8 rekordów ma `UIName` bez wpisu lokalizacji;
  - kilka kluczy w Tables.pak kończy się znakiem nowej linii;
  - 284 rekordy w ogóle nie mają `UIName` (głównie narzędzia NPC i aliasy).

  Pokazujemy je pod nazwą wewnętrzną z adnotacją.
- **Elementy podrzędne dokumentów** (`DocumentContent`, `Image`, `Phase`: 577) nie wchodzą do
  definicji XML/JSON rekordu; eksportowany jest tylko element rekordu z atrybutami.
- ~~Ikony przedmiotów nie są wyświetlane.~~ Są od 2026-12-22 (D12), bez dekodowania DDS.
- **Czcionka UI:** jeśli brakuje `C:\Windows\Fonts\segoeui.ttf`, zostaje czcionka ImGui bez polskich
  liter (zalogowane).
- **Z niezależnej recenzji Stage 3:**
  - **Naprawione:**
    - I1: bariera wyjątków w wątku przedmiotów, nierzucająca iteracja katalogów, limity pamięci
      dla modów serwera (16 MiB na plik, 256 MiB łącznie);
    - M1–M5;
    - M7–M13.
  - **Świadomie bez zmian:**
    - M6: w grze bazowej obowiązuje „pierwszy wygrywa”, a mody nadpisują. Prawdziwe Tables.pak ma
      0 duplikatów `Id` (live test), więc różnica nie ma wpływu na dane.
    - Wiersze szczegółów są budowane co klatkę. To około 30 krótkich napisów dla jednego
      zaznaczonego rekordu, więc nie cache'ujemy ich bez dowodu problemu.
  - **Ryzyko utajone przy unload:** wątek przedmiotów jest czekany najwyżej 5 s. Ładowanie można
    przerwać między modami, ale nie w trakcie dekompresji jednego paka. Dotyczy wyłącznie jawnego
    `FreeLibrary`, którego projekt nie wywołuje.
- **Ponowna recenzja Stage 3: zatwierdzona.**
  - Poprawione dwa nowe Minor: wyjątek przy eksporcie nie przełącza już przeglądarki na Failed,
    a lokalizacja i tabele typów modów wchodzą do budżetu pamięci.
  - Zostaje teoretyczny Minor: handlery `catch` w wątku przedmiotów alokują napis z `e.what()`.
    Drugi `bad_alloc` w handlerze wywołałby `terminate`.

## Stage 5 (Item Grant w KCD:MP) — ograniczenia i stan weryfikacji (2026-12-22)

- **Nie wykonano nadania prawdziwemu graczowi.** *(Stan z 2026-12-22; od 2026-12-24 cel to serwer 0.54.0 / 138,
  companion działa na nim z graczem wirtualnym — patrz sekcja „Migracja do 0.54.0” na końcu pliku.)*
  - Lokalny serwer to 0.52.0, a klient 0.53.0 się z nim nie połączy.
  - Serwer docelowy (0.54.0 według użytkownika) nie ma jeszcze companiona.
  - Na prawdziwym procesie serwera sprawdzono tylko: obecność API, katalog 5604/5604, `GivePlayerItem`
    dla niepołączonego pid → `false`, HTTP `not_linked` i 413, start z pakietu.
- **0.54.0:** brak dowodu zgodności API. Kontrola przy starcie zgłosi `server_api_missing` z nazwą
  funkcji.
- **Przedmioty z modów serwera:** serwer zna je tylko wtedy, gdy jego eksport tabel obejmuje mody.
  W przeciwnym razie odmówi z `unknown_item`, chyba że operator ustawi `allow_unverified`.
- **Potwierdzenie liczy sztuki danej klasy** w `GetPlayerInventory` przed i po nadaniu. Równoległe
  nadania tej samej klasy (np. przez tryb gry w tej samej chwili) mogą dać fałszywe „confirmed”.
  Rzeczywiste ryzyko jest małe, bo serwer Lua jest jednowątkowy, a nadanie i odczyt dzieją się
  w jednym wywołaniu.
- **Tylko MP — dotyczyło Stage 5.** W SP „Add to inventory” działa dziś osobno (`items.sp_grant`,
  `inventory:CreateItem`); niepotwierdzone w grze.
- **Build obok uruchomionej gry:** gra trzyma `build\KCD2Trainer-V2.dll`, więc buduj przez
  `./scripts/test.sh --build-dir <inny>`. Zmienna `KT_BUILD_DIR` nie przechodzi, gdy shebang uruchamia
  bash z innego środowiska MSYS.

## Stage 5 runda 2 — ograniczenia (2026-12-22)

- **Runda 2 nie była uruchomiona na żadnym serwerze ani w grze.** Testy to mocki. Test na
  prawdziwym procesie serwera 0.52 z rundy 1 nie obejmuje `kt_settings.lua`, wygasania linku ani
  `/kt_unlink`.
- **Brak ikon** w konsolowym Item Giver. Menu w grze ma ikony (D12).
- **Miejsce w ekwipunku:** API serwera nie zgłasza „braku miejsca”, więc nie ma takiego wyniku.
- **Potwierdzenie „dokładnie o N”** może dać fałszywe „unconfirmed”, gdyby tryb gry zmieniał tę samą
  klasę w reakcji na nadanie (w tym samym wywołaniu).
- **Pełne duplikowanie instancji** (tagi, indywidualne metadane) nie jest obsługiwane.
- **Po restarcie serwera** pamięć `request_id` ginie (przeżywa tylko `/reload`).
- **Timeout przy łączeniu** (12002, port porzuca pakiety) dawał `Unknown` („mógł zostać dodany”).
  Naprawione 2026-12-23: `HttpResponse::not_sent` mówi, czy żądanie w ogóle wyszło; bez odpowiedzi
  companiona dodawanie jest wyłączone z podaną przyczyną.
- **Serwer bez `kt_vitals`** (np. publiczny „Ashes of the Crown”, 2026-12-23: `SYN_SENT` na TCP 27880):
  postać, ekwipunek i dodawanie w MP nie działają i trener nie może tego zmienić. Potrzebny operator.
- **Odmowa po zgubionej odpowiedzi** kończy się `Unknown`, także gdy w rzeczywistości nic nie dodano
  (np. pierwsza próba nie dotarła). Celowo: lepiej kazać sprawdzić ekwipunek niż dać dwa razy.
- **Raport partii** to liczniki i historia ostatnich 50 wyników; brak eksportu.

## Add to Inventory w Single Player (2026-12-22)

- **Nie potwierdzone w grze.** `CreateItem` pochodzi z kodu V1, ale logi V1 nie zawierają śladu jego użycia.
- Przedmioty z modów serwera KCD:MP nie istnieją w SP, więc gra ich nie utworzy.
- Przedmioty fabularne można dodać (decyzja użytkownika); panel ostrzega, że kopia może zepsuć zadanie. „Item's own” oznacza najwyższą jakość przedmiotu.
- W MP bez companiona przycisk jest nieaktywny i podaje powód (potwierdzone w `trainer.log` z 2026-12-22 18:59).

## Regresja blokad MP (2026-12-22) — PRZYCZYNA USTALONA, NAPRAWIONA, NIE potwierdzona w grze

- **Objaw** (`trainer.log`, sesja KCD:MP 21:36–21:41): menu pokazywało „Add to inventory” jako gotowe,
  a potem 5478 razy `refused [no_channel]`. W `client.log` KCD:MP: 39 × `System.SetCVar refused: kt_out`.
- **Przyczyna:** niezacommitowana wersja robocza usunęła rozpoznanie sesji MP (`return true`) i podpięła
  usługę SP zamiast `kt_grant`. Każdy przedmiot z serii trafiał w ten sam zablokowany kanał.
- **Naprawa:** powrót do D7/D9/D11, a odmowa dotycząca całej sesji przerywa serię po pierwszym przedmiocie.
- **Nie powtarzać:** `kt_out` w MP nie działa. Odrzuca go klient KCD:MP.

## Ekran przedmiotów z ikonami (2026-12-22) — ograniczenia

- Bez ikony zostaje 14 z 3755 identyfikatorów (stan plików na tym komputerze). Powody: brak pliku w grze
  albo mod używa innego formatu niż BC7 64×64 (DXT5/BC3). Pole pokazuje wtedy nazwę.
- Sprawdzone w oknie testowym D3D12 z prawdziwym DLL i plikami gry, **nie w samej grze**. Warstwa debug
  D3D12 nie jest zainstalowana, więc jej ostrzeżeń nie sprawdzono.
- Dymek „Dodano…” sprawdzony w oknie testowym na drodze MP z atrapą `kt_grant`.

## Funkcje według BSP (2026-12-23) — ograniczenia

- **Brak funkcji w API Lua gry:** automatyczne kucie, warzenie i ostrzenie (są tylko przełączniki
  ułatwiające kucie i ostrzenie), dodawanie punktów zdolności, mnożnik reputacji, niezużywanie się przedmiotów.
  `SetItemHealth` i `WashItem` to węzły AI, nie funkcje Lua.
- **Naprawa** zastępuje przedmiot nowym egzemplarzem, więc założone rzeczy trzeba założyć ponownie.
  Przedmioty z zadań są pomijane.
- **Brak obrażeń od upadku** to trwały buff: zapis zrobiony przy włączonej funkcji zachowuje go.
- **Zmiana SP → MP przy włączonych funkcjach:** zmienionych wartości gry nie da się już przywrócić, bo
  w MP nie działa Lua klienta.
- **ESP:** najbliższe 160 obiektów. „Przeszukane” dotyczy skrzyń otwartych przy włączonym podglądzie.
- **Okno testowe nie czyści bufora:** po zamknięciu menu zrzut nadal pokazuje stare okno. To nie błąd DLL.
- `kt_vitals` nie był jeszcze sprawdzony z prawdziwym graczem (tylko z graczem wirtualnym, patrz `WORKLOG.md`).

## Audyt 2026-12-23 — otwarte

- **Klient 0.53.0 a serwer 0.52.0:** klient mówi protokołem 138, serwer 128. Test z graczem na 0.52.0 wymaga
  klienta zgodnego z 128. *(Zamknięte zmianą celu 2026-12-24: serwer 0.54.0 mówi protokołem 138 — D15.)*
- **Kod linku idzie zwykłym HTTP**; kto podsłucha ruch, może go użyć do czasu wygaśnięcia linku.
- **(Przegląd Codex, P2, otwarte) Wyjątek w wątku init po starcie workerów** zostawia trainer częściowo
  zainicjalizowany; workery działają dalej.
- **(Przegląd Codex, P2, otwarte) `DrawLatch`:** sprawdzenie flagi i rysowanie nie są atomowe; liczy się tylko,
  gdyby gra wołała `Present` i `ResizeBuffers` równolegle z różnych wątków.
- **Późne wstrzyknięcie — niepotwierdzone w grze:** działa w atrapie D3D12. Jeśli gra lub nakładka opakowuje swap
  chain, kolejka nie zostanie znaleziona i overlay nie powstanie (status `Error` w `trainer.log`).
- **Kolejka przy późnym wstrzyknięciu:** wybierana przez skan pamięci swap chaina; przy kilku kolejkach DIRECT może
  być błędna (ryzyko błędu D3D12). Przy normalnym wstrzyknięciu (przed utworzeniem swap chaina) nie dotyczy.
- **(Przegląd Codex, P3, otwarte) `return_focus_to_game()`** czyta `g_hwnd` bez synchronizacji ze zdejmowaniem
  przechwytywania wejścia (możliwe tylko przy wyłączaniu trainera równocześnie z awarią rysowania).
- **Osobna kolejka na każdy bufor (`ResizeBuffers1`, multi-GPU)** nie jest obsługiwana: overlay się wyłącza.

## Migracja do KCD:MP 0.54.0 / protokół 138 — ograniczenia i stan weryfikacji (2026-12-24, D15–D17)

- **Nic z tej sekcji nie zostało sprawdzone z prawdziwym klientem 0.54.0 w grze.** Zainstalowany klient jest 0.54.0
  (D16), ale `client.log` nie ma jeszcze żadnej sesji tej wersji. Co zostało sprawdzone, a co nie: `WORKLOG.md`
  (iteracje 1–3) i `MP_REAL_TEST_REPORT.md`.
- **Anty-cheat klienta a wstrzyknięta DLL — nieznane dla 0.54.0.** Changelog 0.53.0: „Fixed snow being reported by the
  anti-cheat as edited game memory” — klient czyta pamięć gry. W sesji 0.53.0 DLL trenera ładowała się, a renderer
  był `Active` (potwierdzone w grze, `PROJECT_STATE.md`); dla 0.54.0 brak dowodu w żadną stronę. Zgodnie z granicą
  zakresu nie omijamy tego mechanizmu: jeśli klient 0.54.0 odrzuci overlay lub wyrzuci gracza, funkcja jest
  „niedostępna z udokumentowanego powodu”, nie przedmiot obejścia.
- **Format `GetPlayerIP` u prawdziwego gracza:** udokumentowany jako `"a.b.c.d"` (D17), więc dawne „format
  niesprawdzony” zawęża się do pytania, czy adres TCP trenera równa się temu adresowi (np. gra i trener przez IPv6
  albo przez sieć wirtualną); w razie niezgodności powiązanie da `no_player_at_address` z powodem po polsku.
- **Recenzja Codex niedostępna do 2027-01-14** (limit użycia, D17): zmiany kodu rundy 0.54.0 po `7fe82fe` są
  nieprzejrzane niezależnie.
- **Tryb gry:** companion wymaga czterech wywołań w trybie gry. Dla stockowego `freeroam` robi to `kt_freeroam.lua`
  (sprawdzone na serwerze 0.54.0 bez klienta); własny tryb musi je dodać wg `kt_host_example.lua`.
- **Test na żywo = gracz-atrapa, nie prawdziwy gracz.** W `live_companion.sh` proces serwera 0.54.0, jego Lua
  (NLua), gniazda .NET, JSON i timery są prawdziwe, ale gracz i jego ekwipunek to atrapy napisane w Lua
  (`tests/integration/live_gamemode.lua` nadpisuje m.in. `GetPlayers`, `GetPlayerIP`, `GivePlayerItem`,
  `GetPlayerInventory`, `GetPlayerName`). Test dowodzi więc transportu trener (WinHTTP) → listener companiona →
  logika Lua companiona → odpowiedź oraz tego, że companion ładuje się i działa w środowisku Lua serwera 0.54.0.
  **Nie dowodzi** zachowania prawdziwych `GetPlayerIP`/`GivePlayerItem`/`GetPlayerInventory` wobec prawdziwego
  gracza; te funkcje w 0.54.0 mają tylko zgodność sygnatur z `KcdMp.d.lua` (`test_sdk_contract.lua`) i — przy
  zerze graczy — odpowiedź prawdziwego `GetPlayers` w teście pakietu (`prepare_054_test_package.sh`).

## Dodawanie przedmiotów w MP — serwery bez `kt_grant` operatora (2026-12-25, D18)

- **Niedostępne z udokumentowanego powodu:** na serwerze, na którym operator nie zainstalował i nie włączył `kt_grant`,
  trener nie doda przedmiotu. Dokumentacja KCD:MP 0.54.0 (`KcdMp.d.lua`, „Items and inventory”; `KcdMp-client.d.lua`,
  `GetInventory`) przypisuje nadawanie i odbieranie przedmiotów serwerowi (`GivePlayerItem`, `SetPlayerInventory`),
  a serwer „prowadzi księgi” — przy `[audit] mode = "enforce"` przedmiot bez zapisu jest zabierany z gry gracza. Klient
  nie ma wywołania, które dodaje przedmiot. To dotyczy każdego serwera poza własnym (lub zgodzonym przez operatora).
- **Czego nie próbujemy:** zapisu do ekwipunku poza księgami serwera ani ominięcia `[audit]`/autoryzacji serwera
  (granica zakresu specyfikacji). Trener pokazuje powód i kto może to zmienić (`grant_needs_operator_text()`).
- **Nie sprawdzone w grze:** treść komunikatu w oknie trenera (test jednostkowy tak, klient 0.54.0 nie);
  `MP_REAL_TEST_REPORT.md`, test I.

## Kolejka zadań Ralph — ograniczenia (2026-12-25, merge `2b63e48`)

- **Runner wymaga Pythona z MSYS2** (`/ucrt64/bin/python`; `RALPH_PYTHON` w `scripts/ralph-loop.sh`). Python ze Sklepu
  Microsoft, na który może wskazywać `python`, nie utrzymuje job object (komentarz w `scripts/ralph-loop.sh`), a na
  job object opiera się zamykanie drzewa procesów agenta.
- **Zmiany w pliku już brudnym przed zadaniem nie są wykrywane.** Przy starcie zadania runner zapisuje zbiór ścieżek
  z `git status` (`dirty_files` w `scripts/ralph.py`), a po zadaniu zgłasza tylko ścieżki spoza tego zbioru. Plik
  zmieniony lub nieśledzony już przed zadaniem (np. `build-verify.log`) może zostać zmieniony przez agenta i nie
  pojawi się jako „niezacommitowane zmiany po zadaniu”.
- **Poprawki kolejki nie przeszły niezależnego przeglądu.** Zmiany `6988bf7` i `4a69c13` (blokady OS, job objects,
  testy po stronie runnera, `RALPH_CLAUDE`) oraz merge `2b63e48` nie zostały przejrzane przez Codex: limit użycia Codex
  (do 2027-01-14, D17) uniemożliwia przegląd. Kolejka jest sprawdzona tylko własnymi testami
  (`tests/ralph/test_ralph.py`).

## Interfejs bez żółtych bloków — co zostaje, czego nie widać (2026-12-25, UI-1, D20)

- **Powód tylko na stronie Status.** Kto widzi „niedostępne”, musi wejść na Status → Diagnostyka, żeby poznać powód. To świadoma
  decyzja zlecenia, nie błąd; test w grze ma sprawdzić, czy to wystarcza (`MP_REAL_TEST_REPORT.md`, kroki 7a i 7b).
- **Tabela „Funkcje” na stronie Status** (rejestr) ma własne, angielskie uwagi przy funkcjach (np. `mp.camera_fov`: „KCD:MP documents
  no way to change the field of view…”). To opis funkcji z rejestru, nie powód z bieżącej sesji, ale treść częściowo pokrywa się z
  linią Diagnostyki. Nie ujednolicone, żeby nie zmieniać rejestru (pilnuje go `test_feature_matrix.cpp`).
- **Wygląd nieoglądany w grze.** Wyszarzone wiersze z napisem „niedostępne” (przełączniki, przyciski, suwaki, karty Stan postaci,
  Atrybuty, Umiejętności, Teleportacja, Czas, Pogoda) są sprawdzone modelami i kompilacją; układ (szerokość wiersza z dodatkowym
  napisem, pozycja w kolumnie) wymaga obejrzenia w grze w SP i w KCD:MP.
- **Przycisk dodawania wyszarzony wcześniej niż dotąd.** Przy `grant_disabled` albo „tylko administrator” (gracz nie jest adminem)
  przycisk jest nieaktywny od razu, a nie dopiero po odmowie. Zasady serwera odświeżają się co 30 s, więc awans na admina zadziała
  po najwyżej tyle.

## Companion 12002 — ustalenie z sesji z klientem 0.54.0 (2026-12-25, COMP-1)

- **Co się stało w sesji 2026-12-25 (`trainer.log`, `client.log`):** gra była podłączona do **zdalnego, publicznego**
  serwera KCD:MP. Adres serwera był rozwiązany poprawnie z `-KcdMp_connect`, ale połączenie TCP na porcie companiona (27880)
  nie dostało żadnej odpowiedzi — WinHTTP zwracał **12002 (timeout łączenia)**. Lokalnie nic nie nasłuchiwało na 27880.
  Trener działał poprawnie; po prostu nie było z czym rozmawiać.
- **Jak odróżnić przyczyny (zmierzone na WinHTTP, Windows 11, 2026-12-25):**
  - **12002 = timeout** — pakiety SYN giną (zapora/DROP, brak przekierowania portu, albo zdalny serwer bez companiona). `not_sent = true`.
  - **12029 = odmowa** — maszyna jest osiągalna i aktywnie odrzuca połączenie na zamkniętym porcie (RST na SYN). To nie to samo
    co timeout: port zamkniętej, ale **działającej** maszyny daje odmowę, nie timeout.
  - **12007/12005 = błędna nazwa hosta** — nazwa nie rozwiązuje się na adres.
  - **12030/12031 = zerwane połączenie** w trakcie (RST po nawiązaniu).
  - **12152 = inna usługa albo czyste zamknięcie bez odpowiedzi** — WinHTTP nie rozróżnia „peer zamknął FIN bez bajtu” od
    „peer wysłał nie-HTTP”; oba kończą się 12152. Dlatego diagnostyka opisuje 12152 jako „inna usługa” dla obu
    (`contracts/companion_diagnosis.cpp`, komentarz w `tests/native/test_winhttp_client.cpp`).
  - **odpowiedź nie-companiona** (poprawny HTTP, ale treść bez `{"v":…}`, np. status JSON KCD:MP albo strona nginx) =
    „inna usługa”, nie „companion milczy”.
  - **companion bez kt_grant** = companion odpowiada, ale nie ma modułu nadawania — osobny kod `no_grant_module`.
- **Dlaczego to nie błąd trenera (nie naprawiać „ciszy” kodem):** gdy gra jest na **cudzym** serwerze bez companiona operatora,
  nie ma pod co się podłączyć — to oczekiwane 12002, nie usterka. Trener nie omija cudzej autoryzacji (granica zakresu spec).
  Funkcja działa tylko z **własnym** serwerem operatora z `kt_vitals`/`kt_grant` (D9/D14/D18).
- **Rytm po ciszy:** milczący companion jest odpytywany coraz rzadziej (5 s, podwajane, maks. 60 s;
  `contracts/companion_backoff`), a pierwsza odpowiedź dowolnego rodzaju (nawet odmowa) wraca do zwykłego rytmu.
  „Zapisz i połącz” pyta natychmiast i zeruje narastanie. Port, protokół i kontrakt HTTP bez zmian.
- **Niepotwierdzone w grze:** powyższe kody zmierzono na pętli zwrotnej (gniazda) i na WinHTTP, nie w realnej sesji z każdym
  z błędów. Sesja 2026-12-25 potwierdziła tylko 12002 na zdalnym serwerze. Odpowiedź 200 companiona z wartościami prawdziwego
  gracza nadal niepotwierdzona (potrzebny własny serwer 0.54.0 + klient).

## Trwały kod powiązania — rzadki wyścig jednoczesnych zimnych startów (2026-12-26, ITEM-1)

- **Świadomy kompromis, nie błąd dla scenariusza docelowego.** `src/data/link_store.*` zapamiętuje kod `X-KT-Link` per serwer
  w `%LOCALAPPDATA%\KCD2Trainer-V2\links`, żeby restart Item Givera/trenera **przed** TTL companiona użył tego samego kodu
  (companion wtedy odpowiada 200, a nie `linked_elsewhere`). Scenariusz docelowy jest sekwencyjny: narzędzie startuje, czyta
  istniejący plik, używa zapisanego kodu.
- **Skrajność:** jeśli **dwa** procesy (np. trener i Item Giver) startują na zimno **jednocześnie** przy pustym magazynie dla
  danego serwera, każdy wylosuje inny kod i zapisze go atomowo (`write_file_atomic` → `MoveFileEx`). Który wygra zapis, ten
  będzie zgodny z dyskiem; drugi proces trzyma w pamięci własny, inny kod na swoją sesję i może dostać `linked_elsewhere`, dopóki
  go nie zrestartuje (wtedy odczyta już zapisany kod). Companion zachowuje się poprawnie (nie przełącza aktywnego powiązania na
  obcy kod — zasada ITEM-1). Nie dotyczy typowego użycia (restart = start sekwencyjny, drugi proces czyta plik pierwszego).
- **Niezależny przegląd Codex:** niedostępny (limit użycia do 2027-01-14, D17) — zmiana przejrzana tylko własnym przeglądem
  diffu (poprawność parsowania/zapisu, bezpieczna nazwa pliku z hasha FNV bez path traversal, zgodność klucza serwera
  trener↔Item Giver, brak kodu w logu, granice warstw A–E). Oznaczona jako nieprzejrzana przez Codex.

## Companion opcjonalny — co zostaje odpytywane przy pustym `companion_host` (2026-12-27, CLIENT-1)

- **Decyzja, nie brak funkcji.** Od CLIENT-1 companion jest w pełni opcjonalny i domyślnie wyłączony: przy pustym
  `companion_host` trener **nie łączy się z żadnym companionem** (`resolve_companion` nie podstawia już adresu serwera z
  `-KcdMp_connect`). Sonda `kt_vitals` i usługa `kt_grant` ruszają dopiero po jawnym wpisaniu adresu companiona w ustawieniach.
- **Co nadal jest odpytywane:** status serwera KCD:MP (`http_status`) na porcie **gry** (np. 7777), gdy gra wystartowała z
  `-KcdMp_connect`. To nie jest port companiona (27880) i dotyczy serwera, z którym gra jest już połączona — informacyjny,
  tylko do odczytu, na stronie Status. Jeśli kiedyś uznamy i to za niepożądane, trzeba będzie osobnej decyzji; CLIENT-1 tego
  nie obejmuje (zadanie dotyczyło companiona/27880).
- **`mp.item_grant` w sesji KCD:MP bez skonfigurowanego companiona:** niedostępne z podanym powodem („companion nie jest
  skonfigurowany…"), przycisk wyszarzony (UI-1). Kanał skryptowy klienta w KCD:MP jest zablokowany (D7/UNIFY-1), więc w tej
  sesji nadawanie przez `sp_item_grant` nie jest dostępne — to wejście do ustalenia dostępności, nie osobny tryb.
- **Niezależny przegląd Codex:** niedostępny (limit do 2027-01-14, D17) — zmiana przejrzana tylko własnym przeglądem diffu.
