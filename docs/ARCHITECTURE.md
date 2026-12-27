# ARCHITECTURE.md — warstwy KCD2Trainer-V2

Stan docelowy: natywny trainer kliencki w procesie gry, z własnym menu, w warstwach A–E (kierunek
„ARCHITECTURE RESET”, 2026-12-23, `ralph-kcd2trainer.md`). Ten plik opisuje **stan kodu teraz** i to, co
jeszcze nie pasuje do warstw. Aktualizuj go razem z kodem.

## Warstwy i katalogi

Przynależność pliku do warstwy wyznacza `scripts/check_layers.sh` (uruchamiany przez `scripts/test.sh`).
Każdy `#include "..."` może wskazywać tylko tę samą warstwę albo dozwoloną niższą:

| Warstwa | Katalogi / pliki | Target CMake | Może zależeć od |
|---|---|---|---|
| **A. Native Core** | `src/core` (log, ścieżki, JSON, kv), `src/config` (ustawienia, opcje, historia), `src/features` (rejestr), `src/contracts` (interfejsy i typy danych dla UI), `src/catalog` (czyste typy katalogu przedmiotów i `IItemCatalog`) | `kt_core` | A |
| **B. Native UI** | `src/render`: modele widoku bez ImGui (`mp_panel_model`, `esp_view`, `hotkeys`, `input_toggle`, `item_browser_model`, `item_grant_form`, `inventory_view`) oraz menu, panele, overlay, host renderera D3D12/wejście | `kt_ui_model`, `kt_v2_render` | A, B |
| **C. Game Data Providers** | `src/engine` (PE/AOB/RTTI/`gEnv`, hook ticka), `src/pak`, `src/items` (katalog z plików gry: `ItemRepository` implementuje `IItemCatalog`, ikony, źródła) | `kt_providers` | A, C |
| **D. Lua Integration** | `engine/script_channel.hpp`, `game_engine`, `player_state*`, `player_features`, `buffs`, `sp_*`, `esp_scan` | `kt_lua` | A, C, D |
| **E. Multiplayer Integration** | `src/net` (WinHTTP), `src/data` (sesja KCD:MP, `http_status`, companion, nadania) | `kt_mp` | A, E |
| **Z. Składanie** | `src/dll` (`trainer_entry.cpp`), `src/loader`, `src/injector`, `src/tools` | `kt_app`, DLL, EXE | wszystko |

Dwa sprawdzenia w `scripts/test.sh`:
- `scripts/check_layers.sh` — `#include` tylko w dół. Lista wyjątków `scripts/layer_exceptions.txt` jest
  **pusta** (od iteracji 4) i limit wynosi 0.
- `scripts/check_targets.sh <build>` — graf targetów z CMake (`--graphviz`): `kt_core` nie linkuje niczego,
  `kt_ui_model` tylko `kt_core`, `kt_v2_render` tylko `kt_ui_model`, `kt_core`, ImGui i biblioteki systemowe
  D3D12/DXGI; żaden z nich nie sięga `kt_providers`, `kt_lua`, `kt_mp`, `winhttp`. Naruszenie (sprawdzone:
  `kt_ui_model → kt_mp`) kończy test błędem.

### Kontrakty (`src/contracts`, warstwa A)

| Plik | Co | Kto dostarcza |
|---|---|---|
| `data_source.hpp` | `IDataSource`, `IMultiplayerSource`, `PlayerState`, `DataSourceStatus` | `engine/sp_data_source.hpp` (D), `data/mp_data_source.hpp` (E) |
| `multiplayer_state.hpp` | `MultiplayerState`, `ServerStatus`, `VitalsReply`, `OwnInventory`, `ProbeState` | `data/mp_poller` (E) |
| `companion_config.hpp` | `MpConfig`, port domyślny, `parse_mp_config`, `valid_companion_host` | — (czyste) |
| `esp.hpp` | `IEspSource`, `EspFrame`, `EspEntity`, `EspRequest` | `engine/esp_scan` (D, Lua); docelowo natywny dostawca (C) |
| `item_grant.hpp` | `IItemGrantService`, `ItemGrantRequest`, `GrantResult`, `GrantServiceView`, walidacja i opisy wyników | `engine/sp_item_grant` (D), `data/mp_item_grant` (E) |
| `game_actions.hpp` | `IGameActions`, akcje i przełączniki gracza/świata | `engine/sp_game_actions` (D) |
| `geometry.hpp` | `Vec3`, `Camera`, `project()` (rzutowanie ESP, z testami) | — (czyste) |
| `companion_link.hpp` | kody odmów powiązania z companionem i ich opisy (bez komend czatu) | — (czyste) |

## Co skąd pochodzi (inwentarz, 2026-12-23)

**Natywne (bez Lua i sieci):** wstrzyknięcie i DLL (`src/loader`, `src/injector`, `src/dll`); hook
`Present`/`ResizeBuffers` D3D12/DXGI, ImGui i przechwytywanie wejścia (`src/render`); znalezienie
`WHGame.dll`, `gEnv`, vtabel przez AOB/RTTI (`engine/genv`, `GameEngine::attach`); hook
`CharacterManager::Update` jako główny wątek gry (`engine/tick_hook`); katalog przedmiotów z
`Tables.pak` i lokalizacji (`src/items`, `src/pak`); ustawienia, profile opcji, skróty, historia operacji
(`src/config`, `render/hotkeys`); rejestr funkcji (`src/features`); celownik (rysowany lokalnie).

**Przez Lua klienta (`IScriptChannel::exec_lua` = `CScriptSystem::ExecuteBuffer`), tylko SP, główny
wątek:** zdrowie/wytrzymałość (`PlayerStatePoller`), przełączniki gracza (`PlayerFeatures`), akcje gracza
i świata (`ScriptGameActions`), dodawanie przedmiotów (`ScriptItemGrantService`), ESP
(`EspScanner`).

**Przez `kt_out`:** każda z powyższych funkcji Lua odbiera wynik przez CVar `kt_out`
(`GameEngine::ensure_out_cvar/read_out/write_out`). Jeśli `kt_out` milczy, funkcja zgłasza brak odpowiedzi
zamiast wyniku — nie blokuje to menu ani funkcji natywnych.


**Przez companiona (`kt_vitals`/`kt_grant`, HTTP):** zdrowie/wytrzymałość i ekwipunek z serwera,
dodawanie przedmiotów (`MultiplayerPoller`, `MultiplayerItemGrantService`). Bez komendy na czacie:
companion (kt_vitals 2.4.0) wiąże losowy kod trenera z jedynym graczem o `GetPlayerIP` równym adresowi
żądania; inaczej funkcja jest niedostępna z powodem (`contracts/companion_link`, D14). Nadania przy takim
powiązaniu dopuszcza `grant.allow_address_link` (dostarczany `kt_settings.lua`: włączone dla każdego
gracza); `kt_grant` przy każdym nadaniu sprawdza, że adres ma dokładnie jednego gracza.

**UI, które działa samo (bez Lua i companiona):** menu, wyszukiwarka, profile opcji i skróty, przeglądarka
przedmiotów (katalog, szukanie, eksport), historia, folder logów, klawisz paniki, celownik.

## Co jest jeszcze źle rozdzielone

Usunięte w iteracji 1 (2026-12-23):
- `config/settings.hpp` (A) dołączał `data/mp_poller.hpp` (sieć) dla `MpConfig` → `contracts/companion_config`.
- `data/data_source.hpp` łączył kontrakt z oboma dostawcami (Lua i MP) → kontrakt w `contracts/`,
  dostawcy osobno; UI zna tylko `IDataSource`/`IMultiplayerSource`.
- UI trzymało konkretny `EspScanner*` (Lua) → `IEspSource*`.
- `render/projection.hpp` używany przez dostawcę Lua → `contracts/geometry.hpp`; `net/json` (parser, nie
  sieć) → `core/json`; `data/game_actions` (kontrakt) → `contracts/game_actions`.

Usunięte w iteracji 2 (2026-12-23):
- Typy nadań przedmiotów i `IItemGrantService` leżały w `data/mp_item_grant.hpp` (E), a używały ich UI i
  dostawca SP (D) → `contracts/item_grant.hpp`; w `data/` zostaje adapter HTTP i serwis companiona.
- `render/mp_panel_model.hpp` dołączał `data/mp_poller.hpp` → `contracts/multiplayer_state.hpp`.
- ESP: licznik obiektów od dostawcy i narysowanych, a gdy dostawcy nie ma — samo „ESP niedostępne”; powód jest na
  stronie Status (UI-1) (`esp_status_text`, w rogu ekranu i na stronie ESP); brak danych nie jest pokazywany jako 0. `overlay.esp` w rejestrze ma profil SP
  (D7). `FEATURE_MATRIX.md` jest sprawdzana testem `feature_matrix_matches_the_registry` (id, kategoria,
  profil, status); naprawiony uszkodzony wiersz `sword.combat_stamina`.

Usunięte w iteracji 3 (2026-12-23):
- `/kt_link` w tekstach UI i w ścieżce companiona → powiązanie po adresie IP w kt_vitals 2.3.0; odmowy
  (`no_player_at_address`, `ambiguous_address`, `linked_elsewhere`, `not_linked`, `link_expired`) opisuje
  `contracts/companion_link` (A) dla `mp_poller`, `mp_item_grant` i opisów nadań. UI nie pokazuje kodu ani
  komendy (`LinkCode`, `draw_link_command`, `needs_link` usunięte).

Usunięte w iteracji 4 (2026-12-24):
- UI używało katalogu przedmiotów z warstwy C wprost → czyste typy (`item_xml`, `item_model`,
  `item_database`, `item_search`, `item_details`, `item_templates`) w `src/catalog` (A) i interfejs
  `IItemCatalog` (`catalog/item_catalog.hpp`: `LoadedItems`, `RepoStatus`, `IconAtlas`); `ItemRepository`
  (C) go implementuje; modele widoku przeglądarki przeniesione do `src/render` (B). 9 wyjątków → 0.
- Jeden target `kt_v2_portable` → `kt_core`, `kt_ui_model`, `kt_providers`, `kt_lua`, `kt_mp`, `kt_app`;
  `kt_v2_render` linkuje tylko A i B. `kt_v2_portable` zostaje jako zbiorczy target `INTERFACE` dla testów
  i narzędzi.
- Lista stron menu i ich dostępność → `render/menu_model` (B, bez ImGui): `page_availability()` zwraca
  dla każdej strony „działa” albo niepusty powód (brak serwisu akcji, Lua nie odpowiada, brak dostawcy
  ESP, sesja KCD:MP — ESP wyłączone, katalog nie wczytany). Od UI-1 okno **nie rysuje** powodu na stronie:
  niedostępne wiersze są wyszarzone i mają jedno słowo „niedostępne” (`render/status_label.hpp`); pełny powód
  — raz, ze wszystkimi miejscami, których dotyczy — buduje `render/diagnostics_model` (B, bez ImGui) dla strony
  Status; ten sam powód trafia do `trainer.log`. Strona się otwiera, a to, co dostawcy nie potrzebuje
  (celownik, ustawienia), działa. Test
  `test_menu_model.cpp` z atrapami: milczący `IScriptChannel` pod prawdziwym `ScriptGameActions`,
  brak companiona i sesji MP, brak dostawcy ESP, nieudany katalog; milczące `kt_out` nie daje „zrobione”.
  Smoke (`dll_smoke.sh`, host bez gry, bez Lua i companiona) dalej dochodzi do `Active`.
- Dostępność funkcji gry (INDEP-1, D22): każda funkcja `GameRuntime` (`PlayerFeatures`, `ScriptGameActions`, `EspScanner`,
  `ScriptItemGrantService`) sama liczy dostępność w momencie użycia przez `contracts/availability.game_runtime_availability`
  z dwóch callbacków, które trzyma — `scripts_allowed` (ochrona klienta KCD:MP) i `runtime_ready` (kanał skryptowy gotowy).
  Nie ma zbiorczego wyłącznika; `trainer_entry` publikuje jedno tanie wejście (`g_runtime_ready`, atomic), a nie wpisuje powodu
  do każdej funkcji. Własna awaria funkcji (`set_unavailable`) dotyczy tylko jej. Start renderera/menu/skrótów nie czeka na
  HTTP ani companiona.

Pozostaje (kolejne iteracje):
3. **`GameEngine`** łączy natywny attach (C) z kanałem Lua (D) — rozdzielić, żeby natywny dostawca ESP
   (kamera i lista encji z silnika) nie zależał od Lua.
4. **`trainer_entry.cpp`** składa wszystko z globali; MP i Lua są włączane warunkami rozsianymi po
   `InitializeTrainer()` — wydzielić składanie dostawców, żeby brak Lua/companiona był jawnym stanem.
