# CLI kolejki zadań Ralph

Polecenia właściciela do kolejki zadań, którą opróżnia runner (`scripts/ralph-limited.sh`). Implementacja:
`scripts/ralph.py`; uruchamianie: `ralph <polecenie>` (`ralph` w powłoce sh, `ralph.cmd` w cmd). Testy:
`tests/ralph/test_ralph.py` (`python -m unittest tests.ralph.test_ralph`; Python z MSYS2, zob. `KNOWN_ISSUES.md`).

## Gdzie jest stan

Kolejka: `<główne repozytorium>/.ralph/queue.json` (wspólna dla wszystkich worktree; `RALPH_HOME` zmienia katalog).
Obok niej: `reports/<id>.md` (raport zadania), `reports/<id>.verify.log` (log testów runnera), `tasks/<id>.prompt.md`
(polecenie wysłane agentowi). Każdy zapis kolejki: blokada systemowa, plik tymczasowy, `fsync`, `os.replace` —
albo cała zmiana, albo żadna.

## Stany zadania

`oczekuje` (pending) → `w toku` (running) → `wykonane` (done) lub `błąd` (failed); `anulowane` (cancelled) z
oczekującego.

## Polecenia właściciela

| Polecenie | Działanie |
|---|---|
| `ralph task [--priority high\|normal\|low] <tekst>` | dodaje zadanie (domyślnie `normal`) |
| `ralph tasks` | lista zadań ze stanem, błędem, commitami i ścieżką raportu |
| `ralph status` | czy runner działa, czy kolejka jest wstrzymana, liczba zadań w każdym stanie |
| `ralph pause` / `ralph resume` | wstrzymuje / wznawia pobieranie nowych zadań (dodawanie dalej działa) |
| `ralph cancel <id>` | anuluje zadanie **oczekujące**; inne stany są odrzucane |
| `ralph delete <id> [-y]` | usuwa z kolejki zadanie **wykonane** lub **z błędem** |
| `ralph clear-failed [-y]` | usuwa z kolejki wszystkie zadania **z błędem** |

### `ralph delete` i `ralph clear-failed`

- **Co usuwają:** wyłącznie wpis w `queue.json`. Raporty (`reports/`), logi testów i polecenia (`tasks/`) zostają na
  dysku, a historia Git (commity zadania) nie jest ruszana — polecenia w ogóle nie wywołują Gita. Dane innych
  zadań, licznik identyfikatorów (`next_id`) i flaga wstrzymania pozostają bez zmian, więc identyfikator usuniętego
  zadania nie zostanie nadany ponownie (raport `reports/<id>.md` nie pomyli się z nowym zadaniem).
- **Co odmawiają:** zadania **w toku** — nigdy, także z `--yes` (należy do runnera; przy restarcie runnera wraca do
  kolejki). Zadania oczekujące (najpierw `ralph cancel <id>`) i anulowane też nie są usuwane: usuwać można tylko
  stan `wykonane` i `błąd`. Nieistniejący identyfikator: błąd, kolejka bez zmian.
- **Potwierdzenie:** polecenie wypisuje, co usunie, i pyta `[t/N]`. Usuwa tylko po odpowiedzi `t`, `tak`, `y` lub
  `yes`; każda inna odpowiedź albo brak odpowiedzi (zamknięte wejście, np. wywołanie ze skryptu) = odmowa, kod
  wyjścia 1, „nic nie usunięto”. `-y` / `--yes` pomija pytanie (do skryptów); nie omija zakazu usuwania zadania w
  toku. `clear-failed` bez zadań z błędem wypisuje „Brak zadań z błędem.” i niczego nie pyta ani nie zapisuje.
- **Atomowość i wyścigi:** blokada kolejki nie jest trzymana, gdy polecenie czeka na odpowiedź, więc runner i `ralph
  task` nie są zatrzymywane. Po potwierdzeniu stan sprawdzany jest ponownie pod blokadą: `delete` odmówi, jeśli
  zadanie przestało być wykonane/z błędem; `clear-failed` usuwa tylko te zadania z błędem, które pokazał właścicielowi
  — zadanie, które zakończyło się błędem w trakcie pytania, zostaje w kolejce. Zapis idzie przez ten sam
  mechanizm co reszta kolejki (plik tymczasowy + `os.replace`); nieudany zapis zostawia `queue.json` bez zmian.

## Polecenia runnera (nie dla właściciela)

`ralph next`, `ralph finish <id> [--exit <kod>]`, `ralph recover` i `ralph guard` wywołuje `scripts/ralph-loop.sh`.
Przy działającym runnerze ręczne `next`/`finish`/`recover` są odrzucane („runner działa; to polecenie należy do
niego”). `ralph next` kończy się kodem 3, gdy nie ma czego robić (kolejka wstrzymana albo pusta).
