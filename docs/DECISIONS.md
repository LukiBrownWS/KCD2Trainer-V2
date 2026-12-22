# DECISIONS.md — decyzje architektoniczne KCD2Trainer-V2 i ich uzasadnienie

Chronologicznie. Każdy wpis: decyzja → dlaczego → co by kosztowało, gdyby była zła.

## D1 — Hook D3D12/DXGI na realnym swap chainie gry, nie osobne okno nakładki

**Decyzja:** renderer ImGui rysuje bezpośrednio do backbuffera gry przez hook `IDXGISwapChain::Present`/`ResizeBuffers` + `CreateSwapChain(ForHwnd)` (`src/render/dx12_hook.*`, `dx12_renderer.*`).
**Dlaczego:** współdzielony kontekst D3D12 z grą, bez osobnego urządzenia/okna, spójna skala DPI/rozdzielczość bez dodatkowej logiki.
**Koszt błędnej decyzji:** V1 (osobne okno + własne urządzenie D3D11 + `UpdateLayeredWindow`) unika całej klasy problemów synchronizacji wątków Present/Window i nie ma ryzyka exclusive fullscreen przy kradzieży fokusu (patrz D5) — ale wymaga osobnego procesu kompozycji obrazu. Decyzja V2 podtrzymana mimo odkrytych kosztów (D5), bo cofnięcie się do architektury V1 oznaczałoby w praktyce przepisanie renderera od zera.

## D2 — WndProc subclass na oknie gry zamiast osobnego okna

**Decyzja:** `install_win32_input()` podpina własny WndProc na **tym samym** HWND co swap chain gry (`IDXGISwapChain::GetDesc().OutputWindow`).
**Dlaczego:** spójne z D1 — nie ma osobnego okna, które mogłoby przejąć wejście.
**Koszt:** to właśnie ten wybór uniemożliwił rozwiązanie problemu obracającej się kamery metodami stosowanymi do grudnia 2026 — patrz `KNOWN_ISSUES.md`, sekcja "Nieudane podejścia", i `V1_V2_COMPARISON.md`.

## D3 — Present-thread / window-thread separacja dla ImGui (Finding C2, przegląd całej gałęzi)

**Decyzja:** `subclass_wndproc()` (wątek okna) nigdy nie woła bezpośrednio żadnej funkcji ImGui. Zamiast tego kolejkuje surowe komunikaty (`InputMessageQueue`), a `drain_input_queue_for_imgui()` (wątek Present, tuż przed `NewFrame()`) je odtwarza.
**Dlaczego:** CryEngine/KCD2 prezentuje z dedykowanego wątku renderującego, różnego od wątku okna — bezpośrednie wywołania ImGui z obu wątków jednocześnie to realny, stale występujący wyścig (potwierdzone w pierwszym pełnym przeglądzie gałęzi, Critical C2).
**Koszt błędnej decyzji:** losowe uszkodzenia stanu ImGui / crashe w realnej grze, trudne do odtworzenia.

## D4 — Ograniczona (bounded) kolejka wejścia, nie nieograniczona

**Decyzja:** `InputMessageQueue::kCapacity = 256`, z koalescencją `WM_MOUSEMOVE`, ochroną komunikatów "krytycznych" (release/focus) przed wywłaszczeniem, i odrzucaniem przeterminowanych wpisów przy `drain()`.
**Dlaczego:** nieograniczona kolejka rosła w nieskończoność, gdy renderer przestawał odtwarzać (błąd, zminimalizowanie, powtarzające się nieudane reinicjalizacje) — zgłoszone przez użytkownika jako wymóg naprawy stabilności.
**Koszt błędnej decyzji:** nieograniczony wzrost pamięci + odtworzenie zaległego backlogu naraz po wznowieniu rysowania.

## D5 — Kradzież aktywacji okna (`SetForegroundWindow`) jako mechanizm przechwytywania wejścia, z zabezpieczeniem przed exclusive fullscreen

**Decyzja (2026-12-21, port z V1):** gdy menu się otwiera, trainer tworzy niewidoczne okno-pułapkę i wywołuje na nim `SetForegroundWindow`, odbierając aktywację oknu gry; `ClipCursor(nullptr)` zwalnia ewentualny clip kursora gry. Przy zamknięciu menu aktywacja wraca do okna gry. **Przed kradzieżą aktywacji sprawdzane jest, czy gra nie jest w trybie DXGI exclusive fullscreen** (`Dx12Renderer::is_exclusive_fullscreen()`) — jeśli tak, kradzież jest pomijana (log ostrzeżenia), a wejście jest nadal filtrowane wyłącznie na poziomie komunikatów (mechanizm z poprzednich rund, zachowany jako warstwa zapasowa).
**Dlaczego:** audyt V1 wykazał, że to WŁAŚNIE ten mechanizm, a nie klasyfikacja konkretnego komunikatu Win32, zatrzymuje kamerę w V1 — okno, które traci aktywację/fokus pierwszoplanowy, przestaje otrzymywać wejście od Windows niezależnie od tego, czy gra czyta je przez `WM_INPUT`, `WM_MOUSEMOVE` czy DirectInput. Każda wcześniejsza próba w V2 (raw input, legacy mouse — patrz `KNOWN_ISSUES.md`) działała na poziomie komunikatów na oknie, które nigdy nie traciło aktywacji, więc nie mogła zadziałać niezależnie od tego, który mechanizm gra faktycznie czyta.
**Koszt błędnej decyzji / ryzyko:** V1 nigdy nie hookuje realnego swap chaina gry, więc nie ma tego ryzyka. V2 je ma: odebranie aktywacji oknu w trybie exclusive fullscreen może wymusić zmianę trybu DXGI lub utratę urządzenia — regres poważniejszy niż sam problem kamery. Stąd obowiązkowe sprawdzenie `is_exclusive_fullscreen()` przed każdą próbą kradzieży, domyślnie zwracające "nie wiem → traktuj jako exclusive fullscreen → pomiń kradzież" w obu niepewnych przypadkach (brak zbindowanego swap chaina; `GetFullscreenState()` samo zawodzi) — pierwsza wersja miała to odwrócone (domyślnie "bezpiecznie kraść"), złapane dopiero przez niezależną recenzję.

**Status na 2026-12-22: zaimplementowane i zweryfikowane w 3 rundach recenzji (patrz `WORKLOG.md`), oczekuje na potwierdzenie w prawdziwej grze.** Doświadczenie z portu: okno-pułapka samo w sobie nie wystarczyło — V1 działa, bo jego okno z aktywacją JEST też oknem z własną pętlą komunikatów (ten sam wątek). V2 musiało dodać oknu-pułapce *własny, dedykowany wątek z prawdziwą pętlą komunikatów* (`CreateThread`, nie `std::thread` — moduł-globalny `std::thread` wciąż-joinable przy wyjściu z procesu woła `std::terminate()`, co zostało empirycznie odtworzone przez recenzenta), żeby klawiatura (w tym INSERT/ESC) w ogóle gdziekolwiek docierała po kradzieży fokusu. To koryguje wcześniejszą notatkę w `V1_V2_COMPARISON.md` sugerującą, że cała logika przejścia może żyć wyłącznie w `subclass_wndproc()` na wątku okna gry — nieprawda, gdy to okno traci aktywację.
