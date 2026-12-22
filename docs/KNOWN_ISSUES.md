# KNOWN_ISSUES.md — błędy, ograniczenia, i NIEUDANE PODEJŚCIA (z wynikami)

Zasada tego pliku: zapisujemy nie tylko błąd, ale też co już PRÓBOWALIŚMY i jaki był wynik — żeby nie
powtarzać eksperymentu bez nowych dowodów. Patrz skill `input-capture-debugging` po pełny kontekst.

## GŁÓWNY PROBLEM — ROZWIĄZANY, POTWIERDZONY W PRAWDZIWEJ GRZE (2026-12-22): kamera obracała się przy otwartym menu

**REAL-GAME TEST PASSED — Single Player (2026-12-22).** Użytkownik potwierdził bezpośrednio: INSERT
otwiera menu; kamera przestaje reagować na ruch myszy przy otwartym menu; menu można obsługiwać;
menu można wielokrotnie otwierać/zamykać bez degradacji; sterowanie wraca natychmiast po zamknięciu
menu; renderer D3D12 przechodzi do `Active`; overlay działa w rzeczywistym procesie gry. Log
potwierdzający: `Dx12Renderer: status NotImplemented -> Active`, `independent Present observed
within 10s`, `menu opened ... foreground is now the focus-trap window as expected`. Sekcja poniżej
(historia przed rozwiązaniem) zachowana w całości — nie usuwamy historii nieudanych podejść.

### Historia problemu (przed rozwiązaniem, stan na 2026-12-21)

### Zgłoszony przez użytkownika, potwierdzony w prawdziwym KCD2 (nie tylko testy jednostkowe)

Po naciśnięciu INSERT menu ImGui wyświetla się poprawnie, kursor jest dostępny, kliknięcia w menu
działają — ale ruch myszą nadal obraca kamerę Henryka. Po zamknięciu menu sterowanie wraca do normy.

### Nieudane podejścia (chronologicznie) — NIE powtarzać bez nowych dowodów

1. **Klasyfikacja `WM_INPUT` wg typu (mysz/klawiatura) + blokowanie przy "hover" (`WantCaptureMouse`).**
   Wynik: nie naprawiło problemu (nie przetestowane osobno w grze przed kolejną iteracją — patrz #2).
   Dlaczego się nie powiodło (ustalone post factum): `WantCaptureMouse` to flaga "hover" ImGui,
   prawdziwa tylko gdy kursor OS jest fizycznie nad widgetem ImGui w danej klatce — gra re-centruje/
   przypina kursor niezależnie od menu, więc ta flaga praktycznie nigdy nie staje się `true` w realnej
   rozgrywce.

2. **Blokowanie `WM_INPUT` myszy zawsze, gdy menu otwarte (nie tylko przy hover), z wyjątkiem
   zwolnienia przycisku.** Diagnostyka z dwóch realnych sesji: `raw mouse: 0 received` w OBU — gra w
   ogóle nie generuje `WM_INPUT` dla myszy w tym kontekście. **Ten eksperyment był więc od początku
   skazany na brak efektu obserwowalnego (nie dlatego, że logika była zła, tylko dlatego, że kanał,
   który blokowaliśmy, nigdy nie był używany).** Diagnostyka telemetryczna (`MouseCaptureDiagnostics`,
   `src/render/win32_input.cpp`) została dodana właśnie po to, by to wykryć zamiast zgadywać dalej.

3. **To samo podejście zastosowane do `WM_MOUSEMOVE`/przycisków/kółka (legacy mouse), zamiast
   bramkowania po `WantCaptureMouse` — blokowanie zawsze, gdy menu otwarte, z wyjątkiem zwolnienia
   przycisku.** Diagnostyka: `legacy mouse: 339/134 received, 0 swallowed` w DWÓCH sesjach, kamera
   kręciła się cały czas. Przyczyna: dokładnie ten sam błąd co #1 (hover nigdy nie trafiał `true`),
   tym razem potwierdzony dla legacy mouse. **Poprawka (blokowanie po stanie menu, nie po hover)
   została wdrożona (`is_legacy_mouse_capture_active()`, commit `ef9a0d0`), ale do 2026-12-21 WCIĄŻ
   NIE POTWIERDZONA w realnej grze** — audyt V1 (patrz niżej) sugeruje, że nawet ta poprawka może nie
   wystarczyć, jeśli gra czyta kamerę przez kanał całkowicie niewidoczny dla komunikatów Win32
   (DirectInput, `GetRawInputBuffer`).

### Dlaczego żadne z powyższych nie mogło zadziałać niezależnie od szczegółów implementacji

Audyt V1 (`KCD2Trainer-SP`, 2026-12-21, patrz `V1_V2_COMPARISON.md`) ujawnił, że V1 w ogóle nie
rozwiązuje tego na poziomie klasyfikacji komunikatu. V1 kradnie aktywację okna gry
(`SetForegroundWindow`) na rzecz własnego okna, gdy menu jest otwarte. Okno, które nie jest aktywnym
oknem pierwszoplanowym, nie dostaje wejścia od Windows **niezależnie od mechanizmu, przez który gra by
je czytała** — `WM_INPUT`, `WM_MOUSEMOVE` czy DirectInput. To wyjaśnia, dlaczego wszystkie trzy
powyższe próby (wszystkie na poziomie komunikatów, na oknie które nigdy nie traciło aktywacji) nie
mogły rozwiązać problemu, niezależnie od tego, jak dokładnie były napisane.

**Port tego mechanizmu do V2 (`is_exclusive_fullscreen()` + kradzież aktywacji + okno-pułapka na
dedykowanym wątku) zaimplementowany i zrecenzowany (3 rundy, wszystkie znaleziska naprawione) na
2026-12-22 — zobacz `PROJECT_STATE.md` po aktualny status i `WORKLOG.md` po pełną historię rund.**

### Pytania, które mogła rozstrzygnąć WYŁĄCZNIE test w prawdziwej grze (nie dało się ich osądzić statyczną analizą kodu)

Zebrane przez niezależną recenzję portu. Stan na 2026-12-22, po pierwszym udanym teście w grze:

1. **Czy `MA_NOACTIVATE` faktycznie powstrzymuje Windows przed oddaniem aktywacji wątkowi gry —
   ODPOWIEDŹ: TAK, potwierdzone.** Użytkownik zgłosił, że menu dało się obsługiwać (klikać) przy
   otwartym menu i kamera pozostawała zablokowana — gdyby `MA_NOACTIVATE` nie działał
   międzywątkowo, pierwsze kliknięcie oddałoby aktywację z powrotem do gry, co użytkownik by
   zauważył (kamera odblokowałaby się od razu po kliknięciu). To się nie stało.
2. **Czy ukryte okno 0×0 faktycznie przejmuje realną aktywację/fokus — ODPOWIEDŹ: TAK, potwierdzone**
   wprost logiem `foreground is now the focus-trap window as expected`.
3. Czy KCD2 ogranicza/zatrzymuje własne `Present()` przy utracie aktywacji — **nie zaobserwowano
   problemu** w potwierdzonej sesji (overlay i gra działały płynnie przez cały test), ale nie było
   to mierzone bezpośrednio (np. licznikiem FPS) — traktować jako wstępnie rozwiane, nie formalnie
   zmierzone.
4. Czy "osierocony" `WM_KEYUP` dla ESC powoduje widoczną reakcję w KCD2 — **nie zgłoszono żadnego
   problemu**, ale użytkownik nie był proszony o sprawdzenie tego konkretnie (np. czy ESC po
   zamknięciu menu przez trainer nie otwiera też własnego menu pauzy gry). **Do sprawdzenia przy
   następnym teście.**
5. Czy klawisz trzymany w momencie kradzieży aktywacji (np. W) dostaje swoje zwolnienie z powrotem
   do gry, czy zostaje zawieszony — **nie zgłoszono problemu z zawieszonym ruchem**, ale nie był to
   celowy test tego konkretnego scenariusza (trzymać klawisz, otworzyć menu, zwolnić klawisz, czy
   postać faktycznie przestaje się ruszać). **Do sprawdzenia przy następnym teście**, razem z
   Alt+Tab, exclusive fullscreen i wieloma swap chainami (patrz `PROJECT_STATE.md`).

### Niespójność logu powrotu fokusu (2026-12-22, obserwacja z sesji testowej, NIE naprawiana bez dowodu błędu funkcjonalnego)

W części sesji po zamknięciu menu trainer.log pokazał:
```
win32_input: menu closed - attempted to return foreground activation to the game window;
SetForegroundWindow reported success, foreground is now NOT the game window - the return may not
have taken effect
```
W innych sesjach (i w tej samej sesji innym razem) ta sama operacja zalogowała oczekiwany wynik:
`foreground is now the game window as expected`.

**Analiza (bez zmiany mechanizmu — zgodnie z zasadą "nie dowieziono błędu funkcjonalnego, nie
dotykamy działającego kodu"):**

- Ten log pochodzi z `execute_foreground_action()` (`win32_input.cpp`, gałąź `kReturnToGame`):
  woła `SetForegroundWindow(return_to_hwnd)`, a zaraz potem, **bez żadnego opóźnienia, na tym samym
  wątku**, `GetForegroundWindow()` do weryfikacji.
- **Kluczowy fakt:** w obecnej architekturze (od rundy 1 poprawek) przejście zamknięcia menu jest
  zwykle wykrywane na wątku okna-pułapki (gdy to ONO odbiera INSERT/ESC), więc `SetForegroundWindow`
  jest wołane z WĄTKU OKNA-PUŁAPKI, celując w okno gry należące do INNEGO wątku (ten sam proces,
  różne wątki). Udokumentowana semantyka Win32 (`SetForegroundWindow`) mówi, że zwrócenie `TRUE`
  oznacza, że żądanie zostało przyjęte — nie gwarantuje, że globalny wskaźnik "okno pierwszoplanowe"
  jest już zaktualizowany w momencie powrotu z funkcji, szczególnie przy aktywacji między wątkami w
  obrębie tego samego procesu, gdzie część przetwarzania (przełączenie kolejki wejścia, dostarczenie
  `WM_ACTIVATE`) może dokończyć się odrobinę później niż zwrot z samego wywołania.
- **Dowód, że to NIE jest błąd funkcjonalny:** użytkownik potwierdził wprost w TEJ SAMEJ sesji, że
  "sterowanie wraca po zamknięciu menu" za każdym razem, włącznie z sesjami, w których ten log się
  pojawił. Gdyby aktywacja faktycznie nie wróciła do gry, kamera/klawiatura pozostałyby martwe —
  czego użytkownik nie zgłosił. To wskazuje na **różnicę czasową w odczycie, nie na rzeczywiste
  niepowodzenie powrotu aktywacji**.
- **Decyzja: NIE zmieniamy mechanizmu `focus-trap`** (dokładnie jak wymaga zadanie) — nie ma dowodu
  błędu użytkowego, tylko niespójność w samej diagnostyce odczytu. Jeśli w przyszłości pojawi się
  realny dowód (np. zgłoszenie "kamera/klawiatura nie wróciła po zamknięciu menu"), rozważyć
  nieinwazyjną poprawkę diagnostyki: odczyt `GetForegroundWindow()` z małym opóźnieniem (np. przy
  następnym komunikacie/klatce) zamiast natychmiast, żeby odróżnić realne niepowodzenie od zwykłego
  wyścigu w odczycie. **Nie zaimplementowane — to tylko zanotowana opcja na przyszłość, nie zadanie
  do wykonania teraz.**

## Inne znane ograniczenia (nie błędy per se, świadome kompromisy)

- Zwolnienie przycisku myszy (raw input i legacy) zawsze przechodzi do gry, nawet gdy menu otwarte —
  świadomy kompromis chroniący przed zawieszonym przyciskiem; skutek uboczny: gra może zobaczyć
  "release" bez pasującego "press" (oceniono jako niskie ryzyko, nieweryfikowalne wprost bo KCD2 jest
  closed-source).
- `WM_LBUTTONDBLCLK`/`RBUTTONDBLCLK`/`MBUTTONDBLCLK`, `WM_XBUTTONDOWN/UP`, `WM_MOUSEHWHEEL` nie są
  klasyfikowane przez `is_mouse_message()` i nie są objęte żadnym blokowaniem — nieistotne dla ruchu
  kamery, ale warto wiedzieć przy dalszej pracy nad input managerem.
- Diagnostyka `MouseCaptureDiagnostics` liczy tylko to, co dotarło do naszego hooka — `N == 0` nie
  dowodzi jednoznacznie DirectInput/`GetRawInputBuffer`; jest też zgodne z obsługą `WM_INPUT`
  bezpośrednio w pętli komunikatów gry (przed dispatchem) albo z innym `hwndTarget` rejestracji raw
  inputu. Nie przedstawiać tego jako rozstrzygnięty dowód.
