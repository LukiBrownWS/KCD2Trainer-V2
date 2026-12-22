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

src/render/           Rdzeń Stage 2A. Patrz sekcja niżej - to najbardziej aktywny moduł projektu.

src/features/         Feature Registry (registry.cpp) - lista funkcji widocznych w menu, z ich
                      stanem (toggle/value/action/unavailable). 105 pozycji na 2026-12-21, 0
                      zaimplementowanych (Stage 2A to warstwa renderera, nie gameplayu - to
                      oczekiwany stan).

src/data/             Warstwa danych SP/MP (data_source.hpp) - dwie niezależne implementacje
                      jednego kontraktu, obie dziś "not implemented" uczciwie (nie udają).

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

## Build

CMake targety: `KCD2TrainerV2Loader` → `KCD2Trainer-V2.exe`, `KCD2TrainerV2` (SHARED, `PREFIX ""`)
→ `KCD2Trainer-V2.dll`, `kt_v2_native_tests` → `kt_v2_native_tests.exe`. Biblioteki statyczne
pośrednie: `kt_v2_portable`, `kt_v2_render`, `kt_v2_imgui`.

```sh
export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH
cmake -S . -B build -G Ninja && ninja -C build -j1 && ./scripts/test.sh
```
