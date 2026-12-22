# WORKLOG.md — chronologiczny dziennik prac KCD2Trainer-V2

Format wpisu: data, cel, przeanalizowane pliki, zmienione pliki, przyczyna zmiany, rozwiązanie,
wyniki testów, wyniki review, commit, pozostałe problemy. Wpisy poniżej rekonstruowane retrospektywnie
2026-12-21 z historii sesji (Stage 2A) — od tego punktu wpisy pisane na bieżąco.

---

## 2026-12-19/20 — Stage 2A, zadania 1-10 (plan subagent-driven-development)

**Cel:** zaimplementować rdzeń renderera D3D12/DXGI + overlay ImGui wg planu
`docs/superpowers/plans/2026-12-19-kcd2trainer-v2-stage2a-d3d12-renderer-core.md`.
**Rozwiązanie:** hook `CreateSwapChainForHwnd`/`Present`/`ResizeBuffers`, `Dx12Renderer` jako maszyna
stanów, `win32_input.*` (WndProc subclass), `MenuToggle`, Feature Registry, attach summary.
**Wyniki:** wszystkie 10 zadań ukończone, każde z osobną recenzją zadania.
**Pozostałe problemy:** żadne na tym etapie — przegląd całej gałęzi niżej.

## 2026-12-20 — przegląd całej gałęzi (final review) + jedna fala poprawek

**Przeanalizowane:** cała gałąź Stage 2A.
**Znaleziska:** 2 Critical (C1: wyścig ImGui context vs. input subclass; C2: ImGui dotykane z dwóch
niezsynchronizowanych wątków), 4 Important (imgui.ini zapisywany w folderze gry; brak hooka legacy
`CreateSwapChain`; brak logowania przejść stanu/backoff; present/resize niefiltrowane do bound chain),
11 Minor.
**Rozwiązanie:** jedna połączona fala poprawek (zgodnie z regułą skilla "jedna fala, nie jedno
zlecenie na znalezisko"), rozdział wątków Present/Window (D3, `DECISIONS.md`).
**Re-review:** 6 znalezisk ADDRESSED + 2 nowe Important (nieograniczona kolejka wejścia; fałszywa
teza w dokumentacji o naprawie late injection) — zgodnie z regułą "brak drugiej fali" jedno naprawione
od razu (czysto tekstowa korekta), drugie przekazane użytkownikowi.
**Commit:** `5a6c650` i kolejne w tej rundzie.

## 2026-12-20 — zadanie stabilności zlecone przez użytkownika (bounded queue, synchronizacja)

**Cel:** naprawić nieograniczoną kolejkę wejścia + synchronizację ResizeBuffers/Present +
obsługę niepowiązanych swapchainów + czyszczenie `pending_swap_chains_`.
**Dwie pełne rundy:** runda 1 recenzja znalazła 1 Critical (C-1: erase-on-consume złamał legalne
odzyskanie po transient failure) + 5 Important. Runda 2 naprawiła wszystko, re-review czyste poza
4 Minor odłożonymi świadomie.
**Wyniki:** 119 testów, `check_distribution: OK`.
**Commit:** `5f0e4a4` → `47d4a06`.

## 2026-12-20 — przygotowanie builda do pierwszego testu w prawdziwej grze

**Cel:** zweryfikować aktualny build (commit, czystość drzewa, SHA256) bez zakładania, że istniejące
artefakty są aktualne.
**Rozwiązanie:** pełny `rm -rf build` od zera, nie zaufanie istniejącym plikom mimo pasujących dat.
**Wyniki:** 119/119, `check_distribution: OK`.

## 2026-12-20 — PIERWSZY realny test w KCD2 (Single Player)

**Wynik potwierdzony przez użytkownika:** overlay widoczny nad realnym obrazem gry, licznik klatek
rośnie, realny SwapChain przechwycony — pierwsze w historii projektu częściowe potwierdzenie
działania w prawdziwej grze. Jednocześnie 3 problemy: (A) mysz nadal obraca kamerę mimo otwartego
menu; (B) fałszywy `Error` przy starcie (self-healing po ~4s); (C) tekst diagnostyki myli `Error` z
`NotImplemented`.

## 2026-12-20 — naprawa Problemów A/B/C (2 rundy implementacji + recenzji)

**Przyczyna B:** `handle_resize_buffers()` traktował "oczekujący, nigdy niezbindowany" swap chain jak
zbindowany. **Przyczyna C:** `build_attach_summary()` zlewał `Error`/`NotImplemented` w identyczny
tekst. **Przyczyna A (runda 1):** `WM_INPUT` nigdy nieklasyfikowany jako mysz.
**Runda 1:** `WM_INPUT` zaczyna być blokowany przy `want_capture_mouse` (hover). Recenzja: 3 Important
(brak rozróżnienia typu raw input mysz/klawiatura; brak wymaganego `DefWindowProc`; **bramkowanie po
hover prawdopodobnie nie zadziała, bo `WM_INPUT` nie niesie pozycji ekranowej** — to był pierwszy
sygnał tego, co później potwierdził audyt V1).
**Runda 2:** poprawiono wszystkie 3 + zmieniono projekt na blokowanie zawsze przy otwartym menu (nie
hover). 129 testów. Re-review czysty.
**Commit:** `477874d`/`9c01083`/`7794d93` (runda 1), `d20fd76`/`d24a7d3`/`3de1471` (runda 2).

## 2026-12-21 — diagnostyka telemetryczna (`MouseCaptureDiagnostics`) + naprawa zawieszonego przycisku

**Cel:** zamiast zgadywać czwartą poprawkę `WM_INPUT`, dodać dowody. Naprawiono też realny, odłożony
wcześniej błąd (przycisk myszy raw input mógł zawiesić się w grze).
**Wyniki:** 142 testy. Recenzja: 0 Critical/Important (1 Important doc-only w raporcie implementatora,
poprawione bezpośrednio).
**Commit:** `32a95b9`/`0299915`/`8a7f15d`.
**Rezultat kluczowy:** pierwsze realne dane z gry — `raw mouse: 0 received` w DWÓCH sesjach,
`legacy mouse: 339/134 received, 0 swallowed`. Patrz `KNOWN_ISSUES.md`.

## 2026-12-21 — naprawa legacy mouse capture (na podstawie danych telemetrycznych)

**Przyczyna:** `is_legacy_mouse_capture_active()` bramkowana po `want_capture_mouse` (hover), który
nigdy nie staje się `true` w realnej rozgrywce — ten sam mechanizm zawodności co dla raw inputu.
**Rozwiązanie:** bramkowanie po samym stanie menu + ochrona zwolnienia przycisku.
**Wyniki:** 147 testów. Recenzja: 0 Critical/Important w kodzie; 1 Important poprawiona (raport
nadinterpretował dane jako dowód, a nie tylko spójną z nimi hipotezę — poprawiono wprost).
**Commit:** `ef9a0d0` (poprawka), `ac08601` (korekta sformułowań po recenzji).
**Status:** zaimplementowane, **nie potwierdzone w grze** w chwili dodania tego wpisu.

## 2026-12-21 — AUDYT V1 + PORT mechanizmu kradzieży aktywacji okna

**Cel (zlecony wprost przez użytkownika):** przestać eksperymentować z wariantami przechwytywania bez
sprawdzenia sprawdzonego, działającego rozwiązania V1.
**Przeanalizowane (tylko odczyt, V1 nietknięte):** `KCD2Trainer-SP/src/trainer/overlay/overlay.cpp`,
`src/trainer/core/app.cpp`, historia Git (jeden baseline commit, brak historii iteracji).
**Ustalenie:** V1 zatrzymuje kamerę przez `SetForegroundWindow`/`ClipCursor(nullptr)` — kradzież
aktywacji okna gry, nie klasyfikację komunikatu. Pełny opis: `V1_V2_COMPARISON.md`.
**Rozwiązanie:** okno-pułapka w `win32_input.cpp` + `Dx12Renderer::is_exclusive_fullscreen()`
jako zabezpieczenie przed regresem w trybie wyłącznego pełnego ekranu (ryzyko, którego V1 nigdy nie
miał, bo nie hookuje realnego swap chaina gry).

**Implementacja + 3 rundy niezależnej recenzji (2026-12-21/22):**

- **Runda 0 (pierwsza implementacja, commity `6036fad`/`1786285`, 157 testów):** okno-pułapka +
  `ClipCursor`/`SetForegroundWindow` + `WM_MOUSEACTIVATE` pominięte + zabezpieczenie
  exclusive-fullscreen. Recenzja (opus): **1 Critical** — okno-pułapka tworzone na wątku
  Present/render, który nigdy nie pompuje komunikatów → po kradzieży aktywacji klawiatura (w tym
  INSERT/ESC) znika bez śladu, menu nie da się zamknąć. **2 Important** — brak obsługi
  `WM_MOUSEACTIVATE` (kliknięcie w menu prawdopodobnie oddaje aktywację z powrotem do gry, gasząc
  ochronę); zabezpieczenie exclusive-fullscreen domyślnie zwracało "bezpiecznie kraść" w obu
  niepewnych przypadkach (brak zbindowanego swap chaina; `GetFullscreenState()` samo zawodzi) —
  odwrotny kierunek niż bezpieczny. Werdykt: nie gotowe.
- **Runda 1 poprawek (commity `96922c2`/`79656f5`, 158 testów):** okno-pułapka dostało własny,
  dedykowany wątek (`std::thread`) z prawdziwą pętlą `GetMessageW`/`DispatchMessageW`; wspólna
  funkcja obsługi klawiatury (`process_message_and_detect_transition`) użyta przez oba WndProc
  (gry i pułapki); `WM_MOUSEACTIVATE` → `MA_NOACTIVATE` gdy menu otwarte; oba domyślne przypadki
  zabezpieczenia fullscreen odwrócone na "nie wiem → traktuj jako exclusive → pomiń kradzież";
  logowanie z realnym sprawdzeniem `SetForegroundWindow`/`GetForegroundWindow`. Scoped re-review
  (opus): wszystkie 5 wcześniejszych znalezisk potwierdzone naprawione, ale **nowy Critical**
  wprowadzony przez samą poprawkę — moduł-globalny, wciąż-joinable `std::thread` przy wyjściu z
  procesu woła `std::terminate()` (ponieważ `entry.cpp` celowo pomija teardown przy prawdziwym
  zakończeniu procesu) — **empirycznie odtworzone** przez recenzenta tym samym toolchainem/flagami
  linkera. Plus 1 Important — podsumowanie diagnostyczne sesji menu przestawało się logować w
  normalnym przypadku (przejście zamknięcia wykrywane teraz na wątku pułapki, nie na wątku gry).
  Werdykt: nie gotowe.
- **Runda 2 poprawek (commit `e9f9ccf`, 161 testów; implementator padł raz w trakcie z powodu
  przejściowego błędu sieci API, bez utraty pracy, wznowiony):** `std::thread` zastąpiony surowym
  `HANDLE` z `CreateThread` (bez destruktora RAII, który mógłby wywołać `terminate`); osobna,
  czysto-logiczna funkcja wykrywania przejścia diagnostyki (`diagnostics_action_for_transition`) z
  własnym, lokalnym dla wątku gry stanem "ostatnio widziany stan menu", niezależnym od pary
  `was_open`/`is_open_now` napędzającej kradzież aktywacji. Scoped re-review (opus): recenzent
  **sam odtworzył** stary crash (`std::terminate`, kod wyjścia 127) i **potwierdził jego zniknięcie**
  w nowej wersji (20 cykli start/stop bez wycieku, `ExitProcess` kończy się kodem 0). Diagnostyka
  potwierdzona poprawna. Jedno znalezisko Minor (nieaktualny komentarz, bez wpływu na działanie) —
  poprawione bezpośrednio przez kontrolera (commit `07fb4f3`), bez kolejnej rundy. **Werdykt: gotowe
  do testu w grze na poziomie kodu/buildu.**

**Wyniki końcowe:** 161 testów, `check_distribution: OK`, 3 niezależne, czyste buildy (implementator
+ 2× recenzent) + 1 własny build kontrolera po finalnej poprawce.
**Status:** zaimplementowane, zrecenzowane, **nie potwierdzone w prawdziwej grze** — patrz
`KNOWN_ISSUES.md` po 5 konkretnych pytań, które rozstrzygnie tylko realny test w KCD2.
