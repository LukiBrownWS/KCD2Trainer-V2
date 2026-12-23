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
| `game_actions.hpp` | `IGameActions`, akcje i przełączniki gracza/świata | `engine/sp_game_actions` (D) |
| `geometry.hpp` | `Vec3`, `Camera`, `project()` (rzutowanie ESP, z testami) | — (czyste) |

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
dodawanie przedmiotów (`MultiplayerPoller`, `MultiplayerItemGrantService`). Dziś wymaga `/kt_link KOD` na
czacie — do usunięcia (wymaganie użytkownika: żaden krok nie wymaga `/kt_link`).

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

Pozostaje (kolejne iteracje):
1. **Nadania przedmiotów:** typy i `IItemGrantService` leżą w `data/mp_item_grant.hpp` (E); używa ich UI
   i dostawca SP (D). Wydzielić do `contracts/item_grant.hpp`.
2. **Katalog przedmiotów (C) używany wprost przez UI** (`item_repository`, `item_database`,
   `item_search`, `item_details`, `item_icons`) — interfejs katalogu w `contracts/` albo czyste typy
   katalogu w A.
3. **Jeden target CMake** `kt_v2_portable` dla A, C, D, E i części B → osobne biblioteki na warstwę
   (linkowanie tylko w dół).
4. **`GameEngine`** łączy natywny attach (C) z kanałem Lua (D) — rozdzielić, żeby natywny dostawca ESP
   (kamera i lista encji z silnika) nie zależał od Lua.
5. **`trainer_entry.cpp`** składa wszystko z globali; MP i Lua są włączane warunkami rozsianymi po
   `InitializeTrainer()` — wydzielić składanie dostawców, żeby brak Lua/companiona był jawnym stanem.
6. **`/kt_link`** w tekstach UI i w ścieżce companiona (`mp_poller`, `mp_item_grant`, `ui_common`,
   `mp_panel_model`, `item_browser_panel`).
7. **ESP:** brak widocznego licznika obiektów i powodu „nic nie ma”; `overlay.esp` ma w rejestrze profil
   SP+MP, choć w KCD:MP ESP jest niedostępne (D7) — rejestr i `FEATURE_MATRIX.md` do uzgodnienia
   (w macierzy jest też uszkodzony pierwszy wiersz, `ŔĹ» s`).
