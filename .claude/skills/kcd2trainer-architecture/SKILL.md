---
name: kcd2trainer-architecture
description: Use when working on KCD2Trainer-V2's own architecture - module boundaries, data flow, renderer, input manager, loader, DLL, Feature Registry, or how modules are allowed to talk to each other. Read before touching any file under src/ for the first time in a session, or when unsure which module owns a piece of behavior.
---

# Architektura KCD2Trainer-V2

Trainer dla Kingdom Come: Deliverance II, natywny C++, MSYS2/MinGW (UCRT64). Budowa od zera,
oddzielna od `KCD2Trainer-SP` (V1, referencyjny, nigdy nie modyfikowany — patrz skill
`v1-reference-porting`).

## Moduły i ich odpowiedzialność

```
src/loader/          KCD2Trainer-V2.exe - wstrzykiwacz. Czeka na KingdomCome.exe, weryfikuje
                      instalację (src/injector/install_check), wstrzykuje DLL
                      (CreateRemoteThread + LoadLibraryW), zapomina proces po wyjściu.

src/dll/              KCD2Trainer-V2.dll - ładunek. entry.cpp = DllMain, trainer_entry.cpp =
                      InitializeTrainer() (instaluje hooki, loguje AttachSummary).

src/engine/           Odczyt procesu gry z zewnątrz od renderera: PE (pe_image), wzorce AOB
                      (pattern), MSVC RTTI (rtti), odnajdywanie gEnv (genv), layout offsetów
                      (kcd2_layout.hpp - WSZYSTKIE magiczne offsety/sloty żyją tutaj, nigdzie indziej).
                      Od Stage 2B także: GameEngine (game_engine.*, most skryptowy Lua +
                      ExecuteBuffer + kanał kt_out), tick_hook.* + tick_trampoline.S (detour
                      CharacterManager::Update, wywołanie na realnym wątku głównym gry),
                      player_state.* (czysta logika zapytania/parsowania), player_state_poll.*
                      (throttlowany poller + cache chroniony mutexem). Szczegóły: sekcja niżej.

src/render/           Rdzeń Stage 2A. Patrz sekcja niżej - to najbardziej aktywny moduł projektu.

src/features/         Feature Registry (registry.cpp) - lista funkcji widocznych w menu, z ich
                      stanem (Planned/Implemented/Tested/RealGameVerified/Unavailable -
                      5-stanowy model od Stage 2B). Stan na koniec Stage 2A: 105 pozycji, 0
                      zaimplementowanych. Stan po pierwszej funkcji Stage 2B (2026-12-22): 106
                      pozycji, 1 `Tested` (`player.state_panel`) - patrz PROJECT_STATE.md.

src/data/             Warstwa danych SP/MP (data_source.hpp; MP: mp_session/mp_status/mp_poller/
                      link_code - patrz sekcja "Multiplayer" niżej). `IDataSource::get_player_state()`
                      (od Stage 2B) jest NIEZALEŻNA od `status()`/`unavailable_reason()` -
                      SinglePlayerDataSource może honestly zwracać prawdziwy stan gracza przez
                      get_player_state() nawet gdy status() nadal mówi NotImplemented (bo reszta
                      kontraktu - ekwipunek, świat, ... - faktycznie nie jest zaimplementowana).
                      Nie traktuj status()==NotImplemented jako "nic tu nie działa" bez sprawdzenia
                      per-capability.

src/core/              log.* (trainer.log/loader.log pod %LOCALAPPDATA%\KCD2Trainer-V2\logs\),
                      paths.* (rozwiązywanie ścieżek).

src/injector/          Logika wstrzykiwania + install_check (weryfikacja prawdziwej instalacji -
                      uwzględnia Game Pass, gdzie folder pakietu bywa junctionem).
```

## `src/render/` - szczegół (rdzeń Stage 2A)

```
dx12_hook.*            Patch vtable DXGI/D3D12: CreateSwapChainForHwnd (slot 15) + legacy
                      CreateSwapChain (slot 10), Present (slot 8), Present1 (slot 22),
                      ResizeBuffers (slot 13). UWAGA: IDXGISwapChain3::ResizeBuffers1
                      (slot 39) NIE jest hookowany - znane, nieprzetestowane ryzyko, patrz
                      KNOWN_ISSUES.md ("audyt finałowy Stage 2A"). Te sloty vtable DXGI COM są
                      jedynym wyjątkiem od "offsety tylko w kcd2_layout.hpp" poniżej - to sloty
                      standardowego interfejsu COM, nie offsety silnika gry, więc żyją tutaj.
                      Jeden callback kontrakt (HookCallbacks): on_create_swap_chain,
                      on_before_present (tu rysuje się ImGui, PRZED prawdziwym Present),
                      on_present (po, do raportowania HRESULT/device-lost),
                      on_resize_buffers(swap_chain, before).

dx12_renderer.*        Dx12Renderer - maszyna stanów (NotImplemented/Active/Error).
                      state_mutex_ pokrywa całe handle_before_present/handle_present/
                      handle_resize_buffers + set_status()/gettery. is_bound_swap_chain()
                      odróżnia "zbindowany" od "tylko oczekujący" (pending_swap_chains_,
                      ograniczone do 8 wpisów FIFO). bound_key_/bound_entry_ to fallback do
                      odzyskania po transient failure (potwierdzone tylko testami jednostkowymi,
                      NIE w prawdziwej grze - patrz PROJECT_STATE.md).
                      is_exclusive_fullscreen() dereferencjonuje current_swap_chain_ (surowy
                      wskaźnik, bez śledzenia cyklu życia/AddRef) - teoretyczne ryzyko
                      use-after-free, patrz KNOWN_ISSUES.md.

win32_input.*          WndProc subclass na OKNIE GRY (ten sam HWND co swap chain -
                      IDXGISwapChain::GetDesc().OutputWindow). should_swallow() = czysta
                      logika decydująca, czy komunikat idzie do gry czy jest pochłonięty.
                      InputMessageQueue = ograniczona (256), kolejka surowych komunikatów -
                      wątek okna tylko push()uje, wątek Present tylko drain()uje (Finding C2 -
                      ImGui NIGDY nie jest dotykane z wątku okna bezpośrednio).
                      MouseCaptureDiagnostics = liczniki telemetryczne do trainer.log.
                      Port z V1 (potwierdzony w prawdziwej grze, Single Player, 2026-12-22):
                      okno-pułapka (invisible WS_POPUP) jako cel SetForegroundWindow/ClipCursor,
                      z WŁASNYM dedykowanym wątkiem (CreateThread, nie std::thread - patrz
                      DECISIONS.md D5) i prawdziwą pętlą GetMessageW/DispatchMessageW
                      (focus_trap_thread_proc) - bez tego klawiatura (w tym INSERT/ESC) nigdy nie
                      dociera dokądkolwiek po kradzieży aktywacji. WM_MOUSEACTIVATE ->
                      MA_NOACTIVATE gdy menu otwarte. Zabezpieczenie
                      Dx12Renderer::is_exclusive_fullscreen() przed kradzieżą w trybie exclusive
                      fullscreen (w tym trybie kamera z założenia NIE będzie zablokowana - patrz
                      DECISIONS.md D5). Pełna historia portu i 3 rund recenzji: WORKLOG.md.

input_toggle.*         MenuToggle - stan otwarcia menu (INSERT/ESC), niezależny od reszty.

liveness_diagnostic.*,
proof_of_life.*        Diagnostyka działania renderera (licznik klatek itp.) do AttachSummary.
```

## `src/engine/` - most skryptowy Lua i hook wątku głównego (Stage 2B, 2026-12-22)

Każda przyszła funkcja gameplay, która musi czytać/zmieniać realny stan gry (nie tylko
renderer/wejście), prawdopodobnie przejdzie przez TEN SAM mechanizm - zbudowany raz, do
wielokrotnego użycia (nie buduj drugiego, równoległego sposobu odczytu stanu gry bez wyraźnego
powodu, dla którego ten nie wystarcza):

```
game_engine.*          GameEngine - most do silnika: attach() (WHGame.dll/gEnv/vtable, na bazie
                      ISTNIEJĄCYCH funkcji genv.cpp - nie duplikuje wykrywania), exec_lua()
                      (CScriptSystem::ExecuteBuffer), kanał zwrotny kt_out (zarejestrowany cvar
                      typu string - ensure_out_cvar/read_out/write_out). Implementuje
                      IScriptChannel (interfejs - pozwala na fake w testach, patrz
                      player_state_poll.*). Port warstwy silnikowej V1-owej klasy Game
                      (KCD2Trainer-SP/src/trainer/core/game.cpp) - patrz skill
                      v1-reference-porting po pełny opis mapowania V1 -> V2.

tick_hook.* +         Detour na slocie vtable CharacterManager::Update (kcd2_layout.hpp).
tick_trampoline.S     set_main_tick_callback() rejestruje funkcję wołaną RAZ NA KLATKĘ na
                      REALNYM WĄTKU GŁÓWNYM GRY - jedynym miejscu, gdzie wolno wołać
                      exec_lua()/dostęp do encji (zasada V1, patrz CLAUDE.md V1). Ma komplet
                      begin_shutdown()/wait_for_quiescence()/remove() - ta sama postać co
                      dx12_hook.*'s odpowiedniki, bo ten sam rodzaj zagrożenia (odładowanie DLL
                      podczas wywołania w locie). Port TYLKO trybu vtable-slot z V1-owego
                      hook.cpp - V1 ma dodatkowo słabszy fallback WindowMessage, celowo
                      nieportowany (patrz KNOWN_ISSUES.md, sekcja Stage 2B).

player_state.*         Czysta logika (ZERO dostępu do procesu/silnika): build_player_state_query()
                      buduje fragment Lua (z pcall/sprawdzeniem typu - defensywnie, bo
                      player.soul:GetState nie ma niezależnego od V1 potwierdzenia, patrz
                      DECISIONS.md D6), parse_player_state_reply() parsuje odpowiedź z kt_out.
                      Wzorzec dla KAŻDEJ przyszłej funkcji opartej o ten sam most: trzymaj budowę
                      zapytania/parsowanie odpowiedzi jako czystą logikę w osobnym pliku, w pełni
                      testowalną bez realnej gry - nie mieszaj jej z kodem, który faktycznie woła
                      silnik.

player_state_poll.*    Wzorzec throttlowanego pollera: IScriptChannel& + throttling czasowy +
                      cache chroniony mutexem (PlayerStatePoller). poll_if_due() wołane TYLKO z
                      wątku głównego gry (przez tick_hook); snapshot() wołane z dowolnego wątku
                      (np. wątku Present). To jest REUŻYWALNY wzorzec dla każdej przyszłej
                      funkcji odczytującej stan gry cyklicznie - nie pisz nowego mechanizmu
                      cache'owania/throttlingu od zera dla kolejnej funkcji, chyba że ten
                      konkretnie nie pasuje.
```

**Jak podłączyć kolejną funkcję korzystającą z tego mostu (wzorzec z `player.state_panel`):**
1. Dodaj czyste funkcje budowy-zapytania/parsowania-odpowiedzi (jak `player_state.*`) - testowalne
   bez gry.
2. Jeśli potrzebujesz cyklicznego odczytu, użyj/rozszerz `PlayerStatePoller` (albo analogiczny
   poller dla innego fragmentu stanu) zamiast pisać nowy mechanizm cache'owania.
3. Dodaj metodę na `IDataSource` (z domyślną "brak implementacji") - nie omijaj tej warstwy.
4. Dodaj czystą funkcję rysującą ImGui, przyjmującą już gotową wartość - **NIGDY** dostępu do
   `GameEngine`/`PlayerStatePoller`/pamięci gry wewnątrz niej. Wartość pobiera `Dx12Renderer::
   draw_frame()` PRZED wywołaniem funkcji rysującej, pod już istniejącym `state_mutex_`.
5. Nowa pozycja w Feature Registry (nigdy nie omijaj rejestru jako punktu wejścia UI).

## Multiplayer (KCD:MP) — osobna warstwa danych (Stage 2B MP, 2026-12-22, DECISIONS.md D7)

- **Wykrycie trybu:** `src/data/mp_session.*`. `detect_session()` uznaje sesję za MP, gdy w
  procesie jest `KcdMp_client.dll` albo w linii poleceń jest `-KcdMp_connect host:port`.
  `trainer_entry.cpp` wywołuje to przed attach silnika.
- **W MP:** brak hooka ticka, brak `exec_lua`/`kt_out` (mostu Lua klienta). Attach silnika jest
  tylko diagnostyką. Nie dodawaj w MP niczego, co woła Lua klienta albo czyta pamięć gry, żeby
  obejść guard KCD:MP. To zakaz, nie luka do wypełnienia.
- **Przepływ danych:**
  1. `mp_worker` (własny `CreateThread`, pętla co 100 ms) wywołuje `MultiplayerPoller::tick()`.
  2. Poller przez `net::IHttpClient` (`WinHttpClient`) odpytuje KCD:MP `http_status` na
     `http://host:port/` i companion `kt_vitals` na `GET /kt/v1/vitals` z nagłówkiem `X-KT-Link`.
  3. Wynik trafia do snapshotu pod mutexem, który czyta `MultiplayerDataSource`.
  4. `Dx12Renderer::draw_frame()` bierze kopię i rysuje `build_mp_panel()`
     (`render/mp_panel_model.*`, czysty i testowalny).
- **Nowe źródło MP:** dodaj kanał w `MultiplayerPoller`. Najpierw udokumentowane API serwera
  i companion, który instaluje operator; nigdy obejście po stronie klienta. Każdy stan inny niż
  Ok musi nieść dokładny powód (bez starych liczb). Logi bez adresu serwera i nicku.
- **Testy:** fałszywy `IHttpClient` (`tests/native/test_mp_poller.cpp`), realny WinHTTP na
  loopbacku (`test_winhttp_client.cpp`) i opcjonalne testy na żywym serwerze
  (`KT_LIVE_KCDMP_STATUS=host:port`, `KT_LIVE_KTVITALS_PORT=port`). Companion ma testy w czystym
  Lua: `tests/lua/test_kt_vitals.lua`.
- **Lokalny serwer testowy:** kopia `KcdMp.Server` z backupu w scratchpadzie z `[master] url = ""`
  (prywatny, nigdzie nie ogłaszany), nigdy oryginał. Serwer 0.52 nie przyjmie klienta 0.53.

## Item system (Stage 3, 2026-12-22, DECISIONS.md D8)

- **Przepływ danych:**
  1. `pak/zip_archive` czyta `.pak` przez `IByteSource`: plik z pełnym współdzieleniem albo pamięć
     w testach; inflate przez `third_party/stb`.
  2. `items/item_repository` na własnym wątku (`items_worker` w `trainer_entry.cpp`) wywołuje
     `discover_item_sources()` (`items/item_sources`), wczytuje Tables.pak, lokalizację i mody
     serwerów KCD:MP, a potem buduje `ItemDatabase` i `ItemSearchIndex`.
  3. Publikuje `shared_ptr<const LoadedItems>`.
  4. `items/item_browser_model` (UI bez ImGui) przelicza wyniki tylko przy zmianie zapytania lub
     migawki.
  5. `render/item_browser_panel` rysuje.
- **Eksport:** UI tylko kolejkuje (`ItemRepository::request_export`), zapis robi worker.
- **Nowe pole lub kategoria:** klasyfikacja w `item_database.cpp::classify()`, tylko z wartości
  w danych. Wiersze szczegółów w `item_details.cpp`, nazwy atrybutów z rzeczywistych tabel (audyt
  w WORKLOG).
- **Testy:**
  - `tests/native/zip_builder.hpp` buduje paki w pamięci;
  - `test_item_repository.cpp` używa fałszywego dysku (`PakOpener`);
  - live test na prawdziwych danych: `KT_LIVE_GAME_EXE_DIR=<folder KingdomCome.exe>`,
    `KT_LIVE_KCDMP_DIR=<%LOCALAPPDATA%\KcdMp>`.
- **Mody KCD:MP:** pak moda może mieć ścieżkę `Libs/Tables/Item/` (wielka litera), więc nazwy
  zawsze normalizujemy (`lower_name`). Rekord moda z tym samym `Id` nadpisuje rekord bazowy.

## Item Grant w KCD:MP (Stage 5, 2026-12-22, DECISIONS.md D9)

- **Przepływ:**
  1. UI (`render/item_browser_panel.cpp::draw_grant`) wywołuje `IItemGrantService::submit()`, które
     tylko waliduje i kolejkuje (bez I/O).
  2. `MultiplayerItemGrantService::tick()` na `mp_worker` używa `ServerGrantAdapter`:
     `POST /kt/v1/grant` z `X-KT-Link`.
  3. Po stronie serwera `kt_grant.lua` wywołuje `GivePlayerItem`.
  4. Wynik trafia do `view()` pod mutexem.
- **Nigdy nie generuj nowego `request_id` przy ponowieniu:** idempotencja po stronie serwera to
  jedyna ochrona przed podwójnym nadaniem.
- **Nowe API serwera** dodawaj do `G.REQUIRED_API` w `kt_grant.lua` (kontrola przy starcie) i do
  tabeli `api` w `KtVitalsInit`.
- **Testy:** `tests/lua/test_kt_grant.lua` (mock API), `tests/native/test_mp_item_grant.cpp`
  (fałszywy companion), opt-in live: `KT_LIVE_KCDMP_STATUS` + `KT_LIVE_KTVITALS_PORT`.
- **Lokalny serwer z prawdziwym katalogiem:** `KcdMp.ExportTables.exe --game <Content> --out
  <kopia>/data/combat/items.json --no-meshes` (tylko odczyt plików gry).

## Zasady przepływu danych między modułami

- `src/engine/kcd2_layout.hpp` jest jedynym miejscem z magicznymi OFFSETAMI SILNIKA GRY (gEnv,
  vtable RTTI itp.) — nigdy nie wklejaj takiej liczby bezpośrednio gdzie indziej. Wyjątek: sloty
  vtable standardowego interfejsu COM DXGI (`IDXGISwapChain`/`IDXGISwapChain1`) w `dx12_hook.cpp`
  — to nie są offsety silnika gry, tylko stałe z nagłówków DXGI, i żyją tam celowo.
- Wątek okna (`win32_input.cpp`'s `subclass_wndproc`) **nigdy** nie woła żadnej funkcji ImGui
  bezpośrednio - tylko kolejkuje. Wątek Present (`dx12_renderer.cpp`'s `draw_frame`/`handle_before_present`)
  jest jedynym miejscem, gdzie ImGui jest faktycznie dotykane. Złamanie tego = powrót Finding C2
  (wyścig wątków, już raz naprawiony).
- `Dx12Renderer::state_mutex_` pokrywa cały stan dzielony między callbackami DXGI i publicznymi
  getterami - każda nowa metoda publiczna czytająca stan dzielony musi brać ten sam lock.
- Żadna zmiana w `win32_input.cpp` nie powinna wymagać zmiany w `dx12_hook.cpp` ani odwrotnie -
  jeśli wymaga, to sygnał, że odpowiedzialności się rozjechały.
- (Stage 2B) Żadna funkcja rysująca ImGui (np. `draw_player_state_panel()`) nie woła `GameEngine`/
  `IScriptChannel`/`IDataSource` ani nie czyta pamięci gry sama - przyjmuje gotową wartość jako
  parametr. Dostęp do silnika/skryptów dzieje się wyłącznie na wątku głównym gry (przez
  `tick_hook.*`), nigdy na wątku Present wewnątrz `draw_frame()`.

## Build

CMake targety: `KCD2TrainerV2Loader` → `KCD2Trainer-V2.exe`, `KCD2TrainerV2` (SHARED, `PREFIX ""`)
→ `KCD2Trainer-V2.dll`, `kt_v2_native_tests` → `kt_v2_native_tests.exe`. Biblioteki statyczne
pośrednie: `kt_v2_portable`, `kt_v2_render`, `kt_v2_imgui`.

```sh
export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH
cmake -S . -B build -G Ninja && ninja -C build -j1 && ./scripts/test.sh
```
