# PROJECT_STATE.md — aktualny stan KCD2Trainer-V2

Aktualizuj to przy każdym zakończonym zadaniu. To ma być prawdziwy, aktualny obraz — nie historia
(historia jest w `WORKLOG.md`).

## Stage 2A (renderer D3D12 + overlay ImGui) — status: w większości działa, input capture w toku

**Potwierdzone w prawdziwej grze (nie tylko testy jednostkowe):**
- DLL poprawnie się ładuje, renderer D3D12 osiąga stan `Active`.
- Overlay ImGui wyświetla się poprawnie nad obrazem gry.
- INSERT otwiera/zamyka menu, kursor jest dostępny, kliknięcia w menu działają.

**NIE potwierdzone / w toku:**
- Blokowanie obrotu kamery przy otwartym menu — patrz `KNOWN_ISSUES.md`, port mechanizmu
  "kradzieży aktywacji okna" z V1 w toku od 2026-12-21, oczekuje na test w grze.

## Co jest zaimplementowane (moduł po module)

- `src/render/dx12_hook.*` — hook `IDXGISwapChain::Present`/`ResizeBuffers`, oba warianty
  `CreateSwapChain`/`CreateSwapChainForHwnd`. Działa, potwierdzone w grze.
- `src/render/dx12_renderer.*` — stan renderera (`NotImplemented`/`Active`/`Error`), bounded
  input queue koordynacja z Present/ResizeBuffers, odzyskiwanie po transient failure. Działa.
- `src/render/win32_input.*` — WndProc subclass, klasyfikacja raw/legacy mouse, ochrona przed
  zawieszonymi przyciskami, diagnostyka `MouseCaptureDiagnostics`. **Port mechanizmu kradzieży
  aktywacji okna w toku** — patrz sekcja wyżej.
- `src/render/input_toggle.*` — `MenuToggle` (INSERT/ESC), niezależne od Win32 message loop.
- `src/dll/attach_summary.*` — jednorazowy zrzut diagnostyczny przy podłączeniu, teksty stanu
  renderera rozróżnione (`Active`/`Error`/`NotImplemented`).
- `src/features/registry.*` — Feature Registry, obecnie 105 pozycji, 0 zaimplementowanych (Stage 2A
  to warstwa renderera/wejścia, nie funkcji gameplayowych — to jest oczekiwany stan, nie błąd).

## Co NIE jest jeszcze zrobione

- Stage 2B (funkcje gameplayowe) — **nie rozpoczęte, celowo** (wielokrotnie powtarzana instrukcja
  użytkownika: najpierw dokończyć Stage 2A).
- Realne wywołanie `SetForegroundWindow`/`ClipCursor` i okno-pułapka z portu V1 — zaimplementowane w
  kodzie, **nie potwierdzone realnym testem w grze** na dzień 2026-12-21.

## Infrastruktura testowa (stan na 2026-12-21)

147+ testów natywnych (`tests/native/`, `kt_v2_native_tests.exe`), `check_distribution.sh` zawsze
musi przejść. Trzy niezależne czyste buildy tej samej gałęzi są standardem przy każdej rundzie
(implementator → niezależny recenzent → kontroler) — nie ufać liczbie testów podanej przez kogoś
innego bez własnego przebiegu.
