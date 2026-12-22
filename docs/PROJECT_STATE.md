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

- `src/render/dx12_hook.*` — hook `IDXGISwapChain::Present`/`Present1`/`ResizeBuffers`, oba warianty
  `CreateSwapChain`/`CreateSwapChainForHwnd` (sloty vtable na sztywno w tym pliku — jedyny wyjątek
  od "offsety tylko w `kcd2_layout.hpp`", bo to sloty DXGI COM, nie offsety silnika gry). **Tylko
  `Present` + tworzenie/bindowanie swap chaina potwierdzone w grze.** `ResizeBuffers` (zmiana
  rozdzielczości/trybu), legacy `CreateSwapChain` i odzyskiwanie po utracie urządzenia — **NIE
  potwierdzone w grze**, tylko testami jednostkowymi. `IDXGISwapChain3::ResizeBuffers1` (slot 39)
  **nie jest hookowany w ogóle** — patrz `KNOWN_ISSUES.md` po konkretne ryzyko z tego wynikające
  (audyt finałowy Stage 2A, 2026-12-22).
- `src/render/dx12_renderer.*` — stan renderera (`NotImplemented`/`Active`/`Error`), bounded
  input queue koordynacja z Present/ResizeBuffers. Odzyskiwanie po transient failure **potwierdzone
  tylko testami jednostkowymi (fake renderer), NIE w prawdziwej grze**.
- `src/render/win32_input.*` — WndProc subclass, klasyfikacja raw/legacy mouse, ochrona przed
  zawieszonymi przyciskami (z jednym udokumentowanym wyjątkiem — patrz niżej), diagnostyka
  `MouseCaptureDiagnostics`, port mechanizmu kradzieży aktywacji okna z V1 (okno-pułapka na
  dedykowanym wątku `CreateThread`, `WM_MOUSEACTIVATE` → `MA_NOACTIVATE` gdy menu otwarte,
  zabezpieczenie exclusive-fullscreen). **Potwierdzone w prawdziwej grze (Single Player) — patrz
  sekcja wyżej.** Wyjątek od ochrony "zwolnienie zawsze przechodzi": `focus_trap_wndproc` połyka
  KAŻDY `WM_KEYUP` (w tym dla klawisza trzymanego w momencie kradzieży aktywacji) — nieprzetestowany
  scenariusz, patrz `KNOWN_ISSUES.md` pytanie 5.
- `src/render/input_toggle.*` — `MenuToggle` (INSERT/ESC). Zasilane wyłącznie z dwóch pętli
  komunikatów Win32 (`subclass_wndproc` na oknie gry, `focus_trap_wndproc` na oknie-pułapce) —
  "niezależne od Win32 message loop" oznacza: niezależne od KTÓREGO OKNA konkretnie, nie niezależne
  od Win32 w ogóle.
- `src/dll/attach_summary.*` — jednorazowy zrzut diagnostyczny przy podłączeniu, teksty stanu
  renderera rozróżnione (`Active`/`Error`/`NotImplemented`).
- `src/features/registry.*` — Feature Registry, obecnie 105 pozycji, 0 zaimplementowanych (Stage 2A
  to warstwa renderera/wejścia, nie funkcji gameplayowych — to jest oczekiwany stan, nie błąd).

## Audyt finałowy Stage 2A (2026-12-22, niezależna recenzja — 0 Critical, 1 Important warunkowy)

Pełny audyt całej gałęzi Stage 2A (nie tylko diff ostatniej zmiany) po pierwszym udanym teście w
grze. Wynik: **0 Critical**. **1 Important, warunkowy** — zmiana rozdzielczości/trybu wyświetlania
(fullscreen↔okno, resize okna) z aktywnym overlayem jest **nieprzetestowana w grze** i ma dwa
konkretne, zidentyfikowane w kodzie mechanizmy potencjalnej awarii:
1. `ResizeBuffers1` (slot 39, `IDXGISwapChain3`) nie jest hookowany — jeśli KCD2 go używa zamiast
   zwykłego `ResizeBuffers`, wywołanie gry zwróci `DXGI_ERROR_INVALID_CALL`, bo renderer wciąż
   trzyma referencje do starych back bufferów, o których gra nie wie.
2. `Dx12Renderer::is_exclusive_fullscreen()` dereferencjonuje surowy wskaźnik `current_swap_chain_`
   bez śledzenia cyklu życia (brak `AddRef`/hooka `Release`) — teoretyczne ryzyko use-after-free,
   jeśli gra zniszczy i odtworzy swap chain (np. zmiana trybu w opcjach) dokładnie w momencie
   naciśnięcia INSERT.

**Rekomendacja audytu (nie wykonana bez dowodu — zgodnie z zasadą "nie zgaduj, przetestuj"):** jeden
test w grze: zmiana rozdzielczości, przełączenie fullscreen/okno, zmiana rozmiaru okna przy
aktywnym overlayu (raz z zamkniętym, raz z otwartym menu). Jeśli przejdzie bez crasha/artefaktów —
ryzyko spada do Minor i nie blokuje zamknięcia Stage 2A. Jeśli nie przejdzie — dopiero wtedy hook
`ResizeBuffers1` i/lub zabezpieczenie cyklu życia w `is_exclusive_fullscreen()` są uzasadnione.
Pełna lista znalezisk Minor: `KNOWN_ISSUES.md`.

**4 poprawki Minor zaimplementowane i niezależnie zrecenzowane (2026-12-22) — werdykt recenzenta:
"kod wszystkich 4 poprawek jest poprawny", 0 nowych błędów:**
1. `dx12_renderer.cpp` — `release_gpu_resources()` wołane też w gałęzi porażki reinitu (wyciek
   częściowo zaalokowanych zasobów GPU przy błędzie w połowie sekwencji). Z testem regresyjnym.
2. `dx12_hook.cpp` — zamknięte okno wyścigu przy patchowaniu slotu vtable (publikacja
   forwarding-targetu przed, nie po, faktycznej atomowej podmianie slotu).
3. `entry.cpp` — usunięte logowanie w `DLL_PROCESS_DETACH` przy zamykaniu procesu (ryzyko
   zawieszenia na mutexie loggera przy `ExitProcess`). **Koszt uboczny odnotowany przez recenzenta:**
   `trainer.log` nie ma już osobnej linii potwierdzającej "proces się kończy" przy normalnym
   zamknięciu gry — zaktualizowano `MANUAL_SMOKE_TEST_STAGE2A.md` (test 9), by nie oczekiwał już
   tej linii.
4. `win32_input.cpp` — log niespójności powrotu fokusu zapisuje teraz faktyczny
   `GetForegroundWindow()` (jawnie "NULL" albo hex), nie tylko tak/nie.

Build po poprawkach: czysty `rm -rf build`, 46/46, **162/162 testów**, `check_distribution: OK`.

## Co NIE jest jeszcze zrobione

- Stage 2B (funkcje gameplayowe) — **nie rozpoczęte, celowo** (wielokrotnie powtarzana instrukcja
  użytkownika: najpierw dokończyć i zweryfikować Stage 2A). Feature Registry ma 105 pozycji, **0
  zaimplementowanych i przetestowanych funkcji gameplay** — to nie jest gotowa funkcjonalność
  trenera, tylko lista planowana.
- Alt+Tab, exclusive fullscreen, wielokrotne swap chainy — patrz lista wyżej, nie testowane jeszcze
  w realnej grze.

## Gotowość do Stage 2B (raport, BEZ implementacji — zgodnie z zadaniem użytkownika)

**Co jest gotowe i może być fundamentem Stage 2B:**
- Hook `Present`/`Present1` + stan renderera (`Dx12Renderer`) — potwierdzony w grze, stabilny.
- Overlay ImGui + Feature Registry (scaffold, 105 pozycji) — gotowa struktura do zawieszania
  rzeczywistych funkcji, bez logiki gameplayowej.
- Mechanizm kradzieży aktywacji/menu toggle — potwierdzony w grze, da się na nim bezpiecznie
  budować UI funkcji bez ryzyka utraty kontroli nad kamerą.
- `src/engine/` (PE, AOB, RTTI, `genv.cpp`) — realna, nietrywialna infrastruktura do odnajdywania
  `gEnv`/obiektów silnika (79 linii, nie stub) — ale **nieużywana jeszcze przez żadną funkcję
  gameplayową i niepotwierdzona wprost w grze przeciwko aktualnej wersji KCD2**.

**Co NIE jest gotowe:**
- Feature Registry: **105 pozycji, 0 zaimplementowanych i przetestowanych funkcji gameplay.** To
  lista planowana, nie działająca funkcjonalność — nie wolno prezentować jej jako gotowej.
- `src/data/data_source.hpp` — warstwa danych SP/MP to **czyste stuby** (`DataSourceStatus::
  NotImplemented` dla obu backendów, bez żadnej logiki odczytu/zapisu pamięci gry).
- `ResizeBuffers1`/exclusive fullscreen/wielokrotne swap chainy — nieprzetestowane w grze (patrz
  wyżej) — Stage 2B budujący UI funkcji na tym samym overlayu odziedziczyłby to samo ryzyko.

**Blokujące zależności przed realnym rozpoczęciem Stage 2B:**
1. Wynik testu w grze dot. zmiany rozdzielczości/trybu (patrz "Audyt finałowy" wyżej) — bez niego
   nie wiadomo, czy `ResizeBuffers1`/`is_exclusive_fullscreen()` wymagają naprawy przed dodaniem
   kolejnej warstwy kodu na tym samym rendererze.
2. Wybór i potwierdzenie konkretnego, realnego sposobu odczytu/zapisu pamięci gry dla PIERWSZEJ
   funkcji (np. offset konkretnej statystyki) — `kcd2_layout.hpp` dziś nie ma żadnych realnych
   offsetów KCD2, tylko infrastrukturę do ich odnajdywania.

**Ryzyka do rozważenia:** każda funkcja gameplay dotyka pamięci/stanu gry bezpośrednio (inaczej niż
Stage 2A, które dotyka tylko własnego renderera/okna) — nieporównywalnie większe ryzyko crasha gry
lub (przy multiplayer) wykrycia przez античheat; wymaga osobnej, ostrożniejszej metodyki testowania
niż Stage 2A.

**Elementy architektoniczne do ponownego użycia:** Feature Registry jako jedyny punkt wejścia UI
dla nowych funkcji (nie omijać go); `src/engine/` do odnajdywania adresów; wzorzec "honestly
NotImplemented" z `src/data/data_source.hpp` (nie udawać działania, którego nie ma).

**Proponowane kryteria akceptacji dla Stage 2B (do zatwierdzenia przez użytkownika, nie ustalone
jednostronnie):** każda nowa funkcja gameplay wymaga: (a) testu jednostkowego logiki czytelnej bez
realnej gry, (b) potwierdzenia w prawdziwej grze przed oznaczeniem jako "działająca", (c) wpisu w
`KNOWN_ISSUES.md`, jeśli test w grze się nie powiedzie, zamiast cichego porzucenia.

## Infrastruktura testowa (stan na 2026-12-22)

162 testy natywne (`tests/native/`, `kt_v2_native_tests.exe`), `check_distribution.sh` zawsze
musi przejść. Trzy niezależne czyste buildy tej samej gałęzi są standardem przy każdej rundzie
(implementator → niezależny recenzent → kontroler) — nie ufać liczbie testów podanej przez kogoś
innego bez własnego przebiegu.

## Hashe SHA256 aktualnego builda (2026-12-22, czysty build kontrolera po 4 poprawkach Minor +
korektach z recenzji)

```
KCD2Trainer-V2.exe: d3614a39037908a1e8a7546b7d848dfefb119bbd8248b474767ddc260e77d1a8
KCD2Trainer-V2.dll: f7b2fa8737a2b06b939e2fdd6db5595b401242a29108d0668847b631fe35a7e8
```
