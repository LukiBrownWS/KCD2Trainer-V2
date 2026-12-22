---
name: input-capture-debugging
description: Use when diagnosing or fixing anything related to mouse/keyboard input capture in KCD2Trainer-V2 - Win32 WndProc, ImGui input, raw input (WM_INPUT), legacy mouse messages, keyboard capture, window focus, restoring control to the game, or input diagnostics. Read KNOWN_ISSUES.md's failed-approaches list before proposing a new fix.
---

# Diagnostyka przechwytywania wejścia (Win32/ImGui/raw input)

## Zanim zaczniesz - przeczytaj nieudane podejścia

`docs/KNOWN_ISSUES.md` ma pełną listę już wypróbowanych i nieudanych podejść do problemu
"kamera obraca się mimo otwartego menu", z WYNIKAMI, nie tylko opisem. **Nie powtarzaj żadnego z
nich bez nowych, konkretnych dowodów** (np. nowa diagnostyka z realnej gry pokazująca coś innego niż
poprzednio).

## Warstwy wejścia w tej grze/silniku - co wiemy, czego nie wiemy

| Warstwa | Czy V2 to widzi | Jak sprawdzić |
|---|---|---|
| `WM_MOUSEMOVE`/przyciski/kółko (legacy) | tak, przez WndProc subclass | `MouseCaptureDiagnostics` |
| `WM_INPUT` (raw input) | tak, jeśli zarejestrowane na TYM oknie | `MouseCaptureDiagnostics` |
| `GetRawInputBuffer` (buforowany raw input) | **NIE** - OS zdejmuje dane z kolejki przed dispatchem WM_INPUT w ogóle | nie do zdiagnozowania z poziomu WndProc |
| DirectInput (`GetDeviceState`/`GetDeviceData`) | **NIE** - całkowicie poza kolejką komunikatów | nie do zdiagnozowania z poziomu WndProc |
| Aktywacja/fokus okna (`SetForegroundWindow`) | V2: nie wykorzystywane do niedawna; V1: tak, to właśnie to działa | patrz `docs/V1_V2_COMPARISON.md` |

Jeśli diagnostyka pokazuje `0` na danej warstwie mimo ruchu myszą, to dowód, że TA warstwa nie jest
kanałem, ale **nie jest dowodem, KTÓRY inny kanał jest właściwy** - `GetRawInputBuffer`, DirectInput
i inny `hwndTarget` rejestracji wszystkie dają ten sam obserwowalny `0`. Nie przedstawiaj `N == 0`
jako jednoznacznego dowodu konkretnego mechanizmu - tylko jako wykluczenie tego, co MY widzimy.

## `MouseCaptureDiagnostics` - jak czytać log

Linia w `trainer.log` przy zamknięciu menu:
```
win32_input: menu session ended - raw mouse: N received, M swallowed, K button-up-passthrough; legacy mouse: P received, Q swallowed
```
- `M == N - K` zawsze, z definicji kodu (gdy menu otwarte, blokujemy każdy raw mouse bez button-up).
  To nie dowodzi, że blokowanie "zadziałało" w sensie zatrzymania kamery - tylko że kod zrobił to,
  co ma robić.
- `N == 0` → ten hook nie widział żadnego raw inputu myszy. Patrz tabela wyżej po możliwe przyczyny.
- Duże `P`, małe `Q` → kamera może czytać legacy `WM_MOUSEMOVE` - to JEDYNY odczyt wskazujący na coś
  naprawialnego na poziomie komunikatów.
- Sesja bez zamknięcia menu przez INSERT/ESC (np. koniec gry z otwartym menu) nie loguje linii
  podsumowania w ogóle - instruuj użytkownika, by zawsze zamykał menu przed sprawdzeniem logu.

## Mechanizm, który faktycznie działa (port z V1, 2026-12-21)

Kradzież aktywacji okna (`SetForegroundWindow`) + `ClipCursor(nullptr)` przy otwarciu menu, zwrot
aktywacji przy zamknięciu - patrz `docs/DECISIONS.md` D5 i `docs/V1_V2_COMPARISON.md`. To jedyne
podejście w historii tego projektu, które adresuje problem niezależnie od tego, KTÓRY kanał gra
faktycznie czyta - bo działa na poziomie "czy okno jest w ogóle aktywne", nie "który komunikat
klasyfikujemy jak".

**Ryzyko specyficzne dla V2 (V1 go nie ma):** V2 hookuje realny swap chain gry. Kradzież aktywacji
w trybie DXGI exclusive fullscreen może wymusić zmianę trybu/utratę urządzenia. Zawsze sprawdzaj
`Dx12Renderer::is_exclusive_fullscreen()` przed jakąkolwiek operacją, która mogłaby odebrać oknu gry
fokus/aktywację/widoczność.

## Wzorzec ochrony przed zawieszonymi przyciskami (stosowany konsekwentnie w tym pliku)

Przy KAŻDYM nowym mechanizmie blokowania wejścia: zwolnienie przycisku (`*BUTTONUP`, raw i legacy)
musi zawsze przejść, niezależnie od stanu blokady - inaczej gra "myśli", że przycisk wciąż jest
wciśnięty. Ten sam wzorzec dla `WM_KEYUP`/`WM_SYSKEYUP` w `InputMessageQueue::is_critical_message`.
Każda nowa ścieżka blokowania wejścia musi powtórzyć ten wzorzec, nie wymyślać go od nowa inaczej.

**Znany, udokumentowany wyjątek od tej zasady (audyt finałowy Stage 2A, 2026-12-22):**
`focus_trap_wndproc` (okno-pułapka portu V1) połyka KAŻDY `WM_KEYUP` bez wyjątku, w tym dla
klawisza trzymanego w momencie kradzieży aktywacji okna. Nie jest to przeoczenie wzorca - okno-
pułapka istnieje wyłącznie jako cel `SetForegroundWindow`, nie jako kanał wejścia do gry - ale
efekt (czy trzymany klawisz "zawiesza się" w stanie wciśniętym w grze) jest nieprzetestowany w
prawdziwej grze. Patrz `KNOWN_ISSUES.md`, pytanie 5. Nie traktuj tej zasady jako bezwzględnej bez
sprawdzenia tego konkretnego miejsca.

## Granice - czego NIE robić przy diagnozowaniu/naprawianiu wejścia

Nie implementuj hooków DirectInput, przechwytywania `GetRawInputBuffer`, ingerencji w
nieudokumentowane mechanizmy wejścia silnika gry, ani obchodzenia zabezpieczeń klienta KCD:MP.
Pracuj wyłącznie w granicach udokumentowanych, autoryzowanych mechanizmów Win32 (WndProc, raw input
API, aktywacja okna) - dokładnie tak, jak robi to V1.
