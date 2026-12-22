# KNOWN_ISSUES.md — błędy, ograniczenia, i NIEUDANE PODEJŚCIA (z wynikami)

Zasada tego pliku: zapisujemy nie tylko błąd, ale też co już PRÓBOWALIŚMY i jaki był wynik — żeby nie
powtarzać eksperymentu bez nowych dowodów. Patrz skill `input-capture-debugging` po pełny kontekst.

## GŁÓWNY, NIEROZWIĄZANY PROBLEM (stan na 2026-12-21): kamera obraca się przy otwartym menu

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

### Pytania, które rozstrzygnie WYŁĄCZNIE test w prawdziwej grze (nie da się ich osądzić statyczną analizą kodu)

Zebrane przez niezależną recenzję portu — każde poniżej to konkretny, nazwany sposób, w jaki
mechanizm mógłby mimo wszystko nie zadziałać w realnym KCD2, mimo że kod jest poprawny i
przetestowany jednostkowo:

1. Czy `MA_NOACTIVATE` faktycznie powstrzymuje Windows przed oddaniem aktywacji wątkowi gry, gdy
   kliknięcie trafia w okno należące do INNEGO wątku niż to, które aktualnie ma aktywację (okno
   gry i okno-pułapka są teraz na dwóch różnych wątkach) — to najwyższe ryzyko cichego powrotu
   błędu Critical z pierwszej rundy (utrata klawiatury).
2. Czy ukryte, niewidoczne okno 0×0 (`WS_POPUP`, nigdy nie pokazywane) faktycznie przejmuje
   realną aktywację/fokus klawiatury w faktycznych trybach okna KCD2 (pełny ekran/bez ramki/okno).
3. Czy KCD2 ogranicza lub zatrzymuje własne wywołania `Present()`, gdy jego okno traci aktywację —
   istotne specyficznie dla V2 (menu rysuje się wewnątrz `Present()` samej gry), czego V1 nie ma
   (jego nakładka prezentuje się sama, niezależnie od aktywacji okna gry).
4. Czy odbity do gry, "osierocony" `WM_KEYUP` dla ESC (naciśnięcie trafia do okna-pułapki,
   zwolnienie może trafić do okna gry już po oddaniu aktywacji) powoduje jakąkolwiek widoczną
   reakcję w KCD2.
5. Czy klawisz trzymany w momencie kradzieży aktywacji (np. W — ruch do przodu) kiedykolwiek
   dostaje swoje zwolnienie dostarczone z powrotem do gry, czy zostaje "zawieszony" w stanie
   wciśniętym do następnego realnego naciśnięcia tego klawisza.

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
