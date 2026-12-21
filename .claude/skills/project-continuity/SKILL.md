---
name: project-continuity
description: Use at the start of every new task on KCD2Trainer-V2, before reading any source code or writing any code. Establishes what to check first so work already done isn't repeated and open problems aren't silently re-attempted the same failed way.
---

# Ciągłość projektu - zacznij tu, zanim zrobisz cokolwiek innego

Ten skill jest najważniejszy z pięciu w tym projekcie. Ten projekt jest rozwijany przez wiele
kolejnych sesji - bez tego kroku każda nowa sesja ryzykuje powtórzenie analizy lub nawet
eksperymentu, który już raz zakończył się porażką.

## Kolejność odczytu (w tej kolejności, zawsze)

1. **`CLAUDE.md`** (root repo) - podstawowe zasady, czego nie robić, gdzie szukać reszty.
2. **`docs/PROJECT_STATE.md`** - co faktycznie działa TERAZ (potwierdzone w grze vs. tylko
   zaimplementowane), co jest w toku.
3. **`git log --oneline -15`** i **`git status --short`** - ostatnie commity i czy jest
   niezacommitowana praca (jeśli jest, zapytaj się dlaczego, zanim cokolwiek nadpiszesz).
4. **`docs/WORKLOG.md`** (ostatnie kilka wpisów wystarczy, nie czytaj całości za każdym razem) -
   co było robione ostatnio i jaki był wynik.
5. **`docs/KNOWN_ISSUES.md`** - jeśli zadanie dotyczy obszaru z listą nieudanych podejść (np.
   wejście/input capture), PRZECZYTAJ listę przed zaproponowaniem czegokolwiek nowego.
6. **Ostatni raport** w `.superpowers/sdd/*/`, jeśli zadanie kontynuuje coś z poprzedniej sesji -
   sprawdź, czy jest plik `*-report.md` z czasem nowszym niż ostatni commit, który mógł nie zostać
   jeszcze zintegrowany/zrecenzowany.

## Co to realnie zmienia w podejściu do zadania

- Jeśli `PROJECT_STATE.md` mówi, że coś jest "zaimplementowane, nie potwierdzone w grze" - to
  zadanie polega na POCZEKANIU na test użytkownika, nie na dalszym poprawianiu na podstawie
  domysłów. Nie zaczynaj kolejnej rundy "poprawek" bez nowych dowodów z gry.
- Jeśli `KNOWN_ISSUES.md` wymienia podejście jako już wypróbowane i nieudane - nie proponuj go
  ponownie, chyba że masz nowy, konkretny dowód, którego wcześniej nie było.
- Jeśli `git status` pokazuje niezacommitowaną pracę nienależącą do Ciebie - zbadaj ją (prawdopodobnie
  praca użytkownika w toku), nie nadpisuj ani nie resetuj bez pytania.

## Nie powtarzaj zakończonych prac bez uzasadnienia

"Zakończone" w `WORKLOG.md`/`PROJECT_STATE.md` znaczy: zaimplementowane, przetestowane jednostkowo,
zrecenzowane niezależnie, czysty build. Jeśli chcesz to zrobić inaczej niż już zrobiono - najpierw
wyjaśnij konkretnie, co nowego to uzasadnia (nowy dowód z gry, nowe wymaganie użytkownika, błąd w
poprzedniej implementacji wykryty świeżo) - nie rób tego tylko dlatego, że "można by lepiej".

## Po zakończeniu zadania - zaktualizuj pamięć, zanim zgłosisz że skończone

Zadanie nie jest zakończone, dopóki nie zaktualizowałeś odpowiednich plików: `WORKLOG.md` zawsze,
`PROJECT_STATE.md` jeśli stan się zmienił, `KNOWN_ISSUES.md` jeśli coś nie zadziałało,
`DECISIONS.md` jeśli podjęto decyzję architektoniczną, `V1_V2_COMPARISON.md` jeśli praca dotyczyła
portu z V1. Zobacz skill `testing-and-release` po pełną checklistę przed zgłoszeniem "gotowe".
