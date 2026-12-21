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
**Rozwiązanie (w toku):** okno-pułapka w `win32_input.cpp` + `Dx12Renderer::is_exclusive_fullscreen()`
jako zabezpieczenie przed regresem w trybie wyłącznego pełnego ekranu (ryzyko, którego V1 nigdy nie
miał, bo nie hookuje realnego swap chaina gry).
**Status:** zlecone implementatorowi, wynik i wpis uzupełniający — patrz kolejny wpis / `PROJECT_STATE.md`.
