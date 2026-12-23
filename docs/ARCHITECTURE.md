# ARCHITECTURE.md — warstwy KCD2Trainer-V2

Stan docelowy: natywny trainer kliencki w procesie gry, z własnym menu, w warstwach A–E (kierunek
„ARCHITECTURE RESET”, 2026-12-23, `ralph-kcd2trainer.md`). Ten plik opisuje **stan kodu teraz** i to, co
jeszcze nie pasuje do warstw. Aktualizuj go razem z kodem.

## Warstwy i katalogi

Przynależność pliku do warstwy wyznacza `scripts/check_layers.sh` (uruchamiany przez `scripts/test.sh`).
Każdy `#include "..."` może wskazywać tylko tę samą warstwę albo dozwoloną niższą:

| Warstwa | Katalogi / pliki | Może zależeć od |
|---|---|---|
| **A. Native Core** | `src/core` (log, ścieżki, JSON, kv), `src/config` (ustawienia, opcje, historia), `src/features` (rejestr), `src/contracts` (interfejsy i typy danych dla UI) | A |
| **B. Native UI** | `src/render` (menu, panele, overlay, host renderera D3D12/wejście), modele widoku przeglądarki przedmiotów (`items/item_browser_model`, `item_grant_form`, `inventory_view`) | A, B |
| **C. Game Data Providers** | `src/engine` (PE/AOB/RTTI/`gEnv`, hook ticka), `src/pak`, katalog przedmiotów z plików gry (`src/items` poza modelami widoku) | A, C |
| **D. Lua Integration** | `engine/script_channel.hpp`, `game_engine`, `player_state*`, `player_features`, `buffs`, `sp_*`, `esp_scan` | A, C, D |
| **E. Multiplayer Integration** | `src/net` (WinHTTP), `src/data` (sesja KCD:MP, `http_status`, companion, nadania) | A, E |
| **Z. Składanie** | `src/dll` (`trainer_entry.cpp`), `src/loader`, `src/injector`, `src/tools` | wszystko |

Znane naruszenia, które jeszcze trzeba usunąć, są w `scripts/layer_exceptions.txt`. Lista może tylko
maleć: nowe naruszenie i nieaktualny wpis oba kończą test błędem.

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
i świata (`SinglePlayerGameActions`), dodawanie przedmiotów (`SinglePlayerItemGrantService`), ESP
(`EspScanner`).

**Przez `kt_out`:** każda z powyższych funkcji Lua odbiera wynik przez CVar `kt_out`
(`GameEngine::ensure_out_cvar/read_out/write_out`). Jeśli `kt_out` milczy, funkcja zgłasza brak odpowiedzi
zamiast wyniku — nie blokuje to menu ani funkcji natywnych.

**Przez KCD:MP bez companiona:** status serwera z udokumentowanego `http_status` (`data/mp_status`,
`MultiplayerPoller`).

**Przez companiona (`kt_vitals`/`kt_grant`, HTTP):** zdrowie/wytrzymałość i ekwipunek z serwera,
dodawanie przedmiotów (`MultiplayerPoller`, `MultiplayerItemGrantService`). Bez komendy na czacie:
companion (kt_vitals 2.3.0) wiąże losowy kod trenera z jedynym graczem o `GetPlayerIP` równym adresowi
żądania; inaczej funkcja jest niedostępna z powodem (`contracts/companion_link`, D14).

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
- ESP: licznik obiektów od dostawcy i narysowanych oraz powód, gdy nic nie ma (`esp_status_text`, w rogu
  ekranu i na stronie ESP); brak danych nie jest pokazywany jako 0. `overlay.esp` w rejestrze ma profil SP
  (D7). `FEATURE_MATRIX.md` jest sprawdzana testem `feature_matrix_matches_the_registry` (id, kategoria,
  profil, status); naprawiony uszkodzony wiersz `sword.combat_stamina`.

Usunięte w iteracji 3 (2026-12-23):
- `/kt_link` w tekstach UI i w ścieżce companiona → powiązanie po adresie IP w kt_vitals 2.3.0; odmowy
  (`no_player_at_address`, `ambiguous_address`, `linked_elsewhere`, `not_linked`, `link_expired`) opisuje
  `contracts/companion_link` (A) dla `mp_poller`, `mp_item_grant` i opisów nadań. UI nie pokazuje kodu ani
  komendy (`LinkCode`, `draw_link_command`, `needs_link` usunięte).

Pozostaje (kolejne iteracje):
1. **Katalog przedmiotów (C) używany wprost przez UI** (`item_repository`, `item_database`,
   `item_search`, `item_details`, `item_icons`) — interfejs katalogu w `contracts/` albo czyste typy
   katalogu w A (9 wyjątków w `scripts/layer_exceptions.txt`).
2. **Jeden target CMake** `kt_v2_portable` dla A, C, D, E i części B → osobne biblioteki na warstwę
   (linkowanie tylko w dół).
3. **`GameEngine`** łączy natywny attach (C) z kanałem Lua (D) — rozdzielić, żeby natywny dostawca ESP
   (kamera i lista encji z silnika) nie zależał od Lua.
4. **`trainer_entry.cpp`** składa wszystko z globali; MP i Lua są włączane warunkami rozsianymi po
   `InitializeTrainer()` — wydzielić składanie dostawców, żeby brak Lua/companiona był jawnym stanem.
5. **Test „bez companiona i bez Lua menu otwiera się, każda niedostępna funkcja ma powód”** z atrapą
   dostawców — jeszcze nie istnieje.
