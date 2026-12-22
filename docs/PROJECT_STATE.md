# PROJECT_STATE.md — aktualny stan KCD2Trainer-V2

Aktualizuj to przy każdym zakończonym zadaniu. To ma być prawdziwy, aktualny obraz — nie historia
(historia jest w `WORKLOG.md`).

## Stage 2A (renderer D3D12 + overlay ImGui) — status: REAL-GAME TEST PASSED — Single Player (2026-12-22)

**Potwierdzone w prawdziwej grze (nie tylko testy jednostkowe) — cała lista poniżej potwierdzona
wprost przez użytkownika po realnej sesji w KCD2 Single Player:**
- DLL poprawnie się ładuje, renderer D3D12 osiąga stan `Active` (log: `Dx12Renderer: status
  NotImplemented -> Active`, `independent Present observed within 10s`).
- Overlay ImGui wyświetla się poprawnie nad obrazem gry w rzeczywistym procesie gry.
- INSERT otwiera menu, kursor dostępny.
- **Kamera przestaje reagować na ruch myszy, gdy menu jest otwarte** (log: `menu opened ...
  foreground is now the focus-trap window as expected`) — port mechanizmu V1 (kradzież aktywacji
  okna) działa w praktyce, nie tylko w testach jednostkowych.
- Menu można obsługiwać (kliknięcia działają).
- Menu można wielokrotnie otwierać i zamykać bez degradacji.
- Sterowanie kamerą wraca natychmiast po zamknięciu menu.

**To pierwsze pełne potwierdzenie w prawdziwej grze głównego mechanizmu Stage 2A input capture.**
Szczegóły audytu i rund recenzji: `WORKLOG.md`. Drobna niespójność diagnostyczna (nie funkcjonalna,
nie naprawiana bez dowodu błędu) — patrz `KNOWN_ISSUES.md`, sekcja "Niespójność logu powrotu
fokusu".

**Pozostaje NIE potwierdzone / do przetestowania:**
- Zachowanie przy Alt+Tab z otwartym menu (utrata/odzyskanie fokusu okna z zewnątrz procesu gry).
- Zachowanie w trybie DXGI exclusive fullscreen (zabezpieczenie `is_exclusive_fullscreen()` nie
  zostało jeszcze przetestowane w tym trybie — potwierdzona sesja była w oknie/borderless).
- Zachowanie przy wielu swap chainach (np. po utracie urządzenia / zmianie rozdzielczości w trakcie
  otwartego menu).

## Co jest zaimplementowane (moduł po module)

- `src/render/dx12_hook.*` — hook `IDXGISwapChain::Present`/`ResizeBuffers`, oba warianty
  `CreateSwapChain`/`CreateSwapChainForHwnd`. Działa, potwierdzone w grze.
- `src/render/dx12_renderer.*` — stan renderera (`NotImplemented`/`Active`/`Error`), bounded
  input queue koordynacja z Present/ResizeBuffers, odzyskiwanie po transient failure. Działa.
- `src/render/win32_input.*` — WndProc subclass, klasyfikacja raw/legacy mouse, ochrona przed
  zawieszonymi przyciskami, diagnostyka `MouseCaptureDiagnostics`, port mechanizmu kradzieży
  aktywacji okna z V1 (okno-pułapka na dedykowanym wątku, `WM_MOUSEACTIVATE` → `MA_NOACTIVATE`
  gdy menu otwarte, zabezpieczenie exclusive-fullscreen). Zaimplementowane i zrecenzowane — patrz
  sekcja wyżej po status potwierdzenia w grze.
- `src/render/input_toggle.*` — `MenuToggle` (INSERT/ESC), niezależne od Win32 message loop.
- `src/dll/attach_summary.*` — jednorazowy zrzut diagnostyczny przy podłączeniu, teksty stanu
  renderera rozróżnione (`Active`/`Error`/`NotImplemented`).
- `src/features/registry.*` — Feature Registry, obecnie 105 pozycji, 0 zaimplementowanych (Stage 2A
  to warstwa renderera/wejścia, nie funkcji gameplayowych — to jest oczekiwany stan, nie błąd).

## Co NIE jest jeszcze zrobione

- Stage 2B (funkcje gameplayowe) — **nie rozpoczęte, celowo** (wielokrotnie powtarzana instrukcja
  użytkownika: najpierw dokończyć i zweryfikować Stage 2A). Feature Registry ma 105 pozycji, **0
  zaimplementowanych i przetestowanych funkcji gameplay** — to nie jest gotowa funkcjonalność
  trenera, tylko lista planowana.
- Alt+Tab, exclusive fullscreen, wielokrotne swap chainy — patrz lista wyżej, nie testowane jeszcze
  w realnej grze.

## Infrastruktura testowa (stan na 2026-12-22)

161 testów natywnych (`tests/native/`, `kt_v2_native_tests.exe`), `check_distribution.sh` zawsze
musi przejść. Trzy niezależne czyste buildy tej samej gałęzi są standardem przy każdej rundzie
(implementator → niezależny recenzent → kontroler) — nie ufać liczbie testów podanej przez kogoś
innego bez własnego przebiegu.

## Hashe SHA256 aktualnego builda (2026-12-22, czysty build kontrolera, commit `25cafc1`)

```
KCD2Trainer-V2.exe: 65a63d44e594970be0088df6dd1011279f34322448326965fc6ce9fd8ed39c20
KCD2Trainer-V2.dll: bffc7aa6f0700bc2f7bf4daff104101ca9776d58521e17f502e444a79aea9135
```
