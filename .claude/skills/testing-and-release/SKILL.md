---
name: testing-and-release
description: Use for any task in KCD2Trainer-V2 that ends in a build, a test run, a code review, or handing a build to the user for a real-game test - TDD discipline, regression suite, clean build, independent review, check_distribution, SHA256, and the distinction between unit-test-confirmed and real-game-confirmed. Read before declaring any task done.
---

# Testowanie i wydawanie buildów - KCD2Trainer-V2

## TDD - obowiązkowe dla każdej zmiany zachowania

Failing test first → potwierdź RED → implementacja → potwierdź GREEN → pełna regresja. Nie pisz
testu po fakcie "żeby było" - test napisany po implementacji nie dowodzi, że implementacja była
potrzebna.

## Reguła, która się tu wielokrotnie sprawdziła: nigdy nie ufaj cudzej liczbie testów

Implementator podaje liczbę testów → **nie wystarczy**. Przy każdej rundzie w historii tego projektu
(od 2026-12-19) ten sam wzorzec się powtarzał: kontroler robi WŁASNY `rm -rf build` od zera i własny
przebieg testów, zanim cokolwiek zostanie uznane za potwierdzone - zarówno po implementacji, jak i po
niezależnej recenzji (w niektórych rundach to oznaczało 3-4 niezależne czyste buildy tej samej
gałęzi). To nie jest przesada - kilkukrotnie ujawniło to realne rozbieżności (zły branch, stare
hashe, drzewo robocze niezacommitowane mimo twierdzenia że jest gotowe).

```sh
export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH
rm -rf build && cmake -S . -B build -G Ninja && ninja -C build -j1 && ./scripts/test.sh
```
`./scripts/test.sh` uruchamia testy natywne ORAZ `check_distribution.sh` - oba muszą przejść.
`check_distribution.sh` sprawdza brak zależności od runtime MinGW (`libgcc_s`/`libstdc++`/
`libwinpthread`/`libssp`/`libatomic`/`libquadmath`) - to jest wymóg dystrybucji, nie tylko testów.

## Niezależny code review - kto może go zlecić

**Implementator NIGDY nie zleca sam sobie recenzji swojej pracy.** To się wydarzyło kilka razy w
historii tego projektu i za każdym razem zostało potraktowane jako wada procesu, nie jako dodatkowa
gwarancja - "niezależna" recenzja zlecona przez tego samego agenta, który napisał kod, nie liczy się
jako niezależna. Kontroler (Ty, w głównej sesji) zawsze zleca recenzję osobno, na innym modelu niż
domyślny sesyjny gdy to możliwe (opus dla recenzji ryzykownych zmian), z pełnym, konkretnym pakietem
(diff, raport implementatora, dokładne punkty do sprawdzenia) - nigdy "sprawdź czy jest ok" bez
konkretów.

Każde znalezisko Critical/Important musi zostać naprawione i ponownie zweryfikowane (scoped
re-review wystarczy dla małej poprawki) zanim zadanie jest uznane za zakończone. Minor można odłożyć
świadomie, z jawną notatką w `KNOWN_ISSUES.md`, nie po cichu.

## Rozróżnienie: potwierdzone testami jednostkowymi vs. potwierdzone w grze

**Nigdy nie deklaruj, że coś "działa" w prawdziwym KCD2 na podstawie testów jednostkowych, clean
builda, czy recenzji kodu.** Te trzy rzeczy potwierdzają, że kod robi to, co test mówi, że ma robić -
nie że gra faktycznie zachowuje się tak, jak się spodziewamy. Jedyne potwierdzenie "działa w grze" to
realny test użytkownika w prawdziwym KCD2, zgłoszony przez użytkownika. Formułuj to wprost w każdym
raporcie: "zaimplementowane i przetestowane jednostkowo; nie potwierdzone w grze do czasu Twojego
testu."

## Checklist przed oddaniem builda użytkownikowi

1. Implementacja + TDD, commit (zawsze commituj - nie zostawiaj gotowej pracy w drzewie roboczym).
2. Pełna regresja, własny czysty build.
3. Niezależna recenzja (zlecona przez kontrolera, nie przez implementatora).
4. Naprawa wszystkich Critical/Important z recenzji + scoped re-review.
5. Jeszcze jeden, finalny, własny czysty build kontrolera po wszystkich poprawkach.
6. `check_distribution: OK`.
7. SHA256 EXE i DLL z TEGO finalnego builda (nie z wcześniejszego - hashe implementatora/recenzenta
   stają się nieaktualne po każdej kolejnej poprawce).
8. `git status`/`git diff` - potwierdź, że V1 (`KCD2Trainer-SP`) pozostaje nietknięte.
9. Jasna instrukcja testu manualnego w grze + jawna lista tego, co pozostaje niepotwierdzone.

## Aktualizacja pamięci projektu

Po zakończeniu zadania: `docs/WORKLOG.md` (wpis chronologiczny), `docs/PROJECT_STATE.md` (jeśli stan
się zmienił), `docs/KNOWN_ISSUES.md` (jeśli coś nie zadziałało - z wynikiem, nie tylko opisem).
