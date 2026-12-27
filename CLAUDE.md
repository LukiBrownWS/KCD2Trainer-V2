# CLAUDE.md

Wskazówki dla Claude Code w tym repozytorium. Czytaj to na początku każdej sesji dotyczącej KCD2Trainer-V2.

## Co to jest

KCD2Trainer-V2: budowany od zera, natywny trainer C++ dla Kingdom Come: Deliverance II (Windows x64; Steam/GOG/Game Pass). Modelowany architektonicznie na BSP_KCD2, nie na binariach. Oddzielny od `KCD2Trainer-SP` (dalej: V1) — ukończonego, działającego trenera 1.0.0 w `C:\Users\lukib\Documents\KCD2Trainer-SP`.

**V1 jest wyłącznie punktem odniesienia. Nigdy go nie modyfikuj, nie formatuj, nie commituj, nie zmieniaj niezacommitowanej pracy użytkownika.** Wolno go czytać.

Kod i komentarze w kodzie: po angielsku. Raporty, UI, dokumenty projektowe: po polsku.

## Zanim zaczniesz jakiekolwiek zadanie

Użyj skilla `project-continuity` (`.claude/skills/project-continuity/`) — mówi dokładnie, co przeczytać przed podjęciem pracy, żeby nie powtarzać już wykonanej analizy.

## Build / test

MSYS2 UCRT64:
```sh
export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH
cmake -S . -B build -G Ninja
ninja -C build -j1
./scripts/test.sh        # testy natywne + check_distribution.sh
```
`check_distribution.sh` musi przejść zawsze przed oddaniem builda — sprawdza brak zależności od runtime MinGW (`libgcc_s`/`libstdc++`/`libwinpthread`/...).

## Architektura — skrót (pełny opis: skill `kcd2trainer-architecture`)

- `src/loader` → `KCD2Trainer-V2.exe` (wstrzykiwacz)
- `src/dll` → `KCD2Trainer-V2.dll` (ładunek wstrzyknięty w grę)
- `src/render` → hook D3D12/DXGI (`dx12_hook`), stan renderera (`dx12_renderer`), wejście Win32 (`win32_input`), przełącznik menu (`input_toggle`)
- `src/engine` → PE, AOB, RTTI, `gEnv`
- `src/features` → Feature Registry
- `src/data` → warstwa danych (SP/MP)
- `src/injector`, `src/core`, `src/loader` → infrastruktura

## Zasady, które łatwo złamać

- Nigdy nie commituj do V1. Dla V2 bezpośrednie commity na `main` są autoryzowane (ustalone w trakcie sesji ze Stage 2A — nie trzeba pytać ponownie, ale nie wykonuj destrukcyjnych operacji Git bez pytania).
- Nigdy nie deklaruj, że coś działa w prawdziwej grze na podstawie samych testów jednostkowych. Realne potwierdzenie = test użytkownika w KCD2, nie coś innego.
- Niezależna recenzja kodu = recenzja zlecona PRZEZ KONTROLERA, nigdy przez samego implementatora sobie samemu (zlecenie sobie recenzji to wada procesu, nie gwarancja jakości).
- Każda runda poprawek: TDD (RED→GREEN), pełna regresja, czysty build (`rm -rf build`), `check_distribution`, niezależna recenzja, commit, SHA256 finalnego builda.
- Zobacz `docs/KNOWN_ISSUES.md` przed próbą naprawy czegokolwiek związanego z wejściem (input capture) — tam są udokumentowane nieudane podejścia, żeby ich nie powtarzać bez nowych dowodów.

## Pliki pamięci projektu

- `docs/PROJECT_STATE.md` — aktualny stan (co działa, co nie, co w toku)
- `docs/DECISIONS.md` — decyzje architektoniczne i ich uzasadnienie
- `docs/KNOWN_ISSUES.md` — błędy, ograniczenia, **nieudane podejścia** (z wynikami, nie tylko opisem błędu)
- `docs/WORKLOG.md` — chronologiczny dziennik prac
- `docs/V1_V2_COMPARISON.md` — porównanie mechanizmów V1/V2, co przeniesiono i dlaczego

Każde zakończone zadanie musi zaktualizować odpowiednie z powyższych.


# GŁÓWNE POLECENIE PROJEKTOWE — KCD2TRAINER
## PRIORYTET: PRZEBUDOWA I DZIAŁAJĄCY PROGRAM

Od tej chwili obowiązuje nowa koncepcja projektu KCD2Trainer.

Jestem właścicielem projektu, podejmuję decyzje dotyczące jego kierunku i zakresu. Claude Code, Ralph, Codex oraz wszyscy inni agenci pracujący nad projektem mają respektować moje decyzje i realizować polecenia. Nie mają bez końca kwestionować przyjętej koncepcji, wracać do zamkniętych dyskusji ani samodzielnie zmieniać założeń projektu.

## 1. JEDEN PROGRAM — JEDNA KONCEPCJA

Tworzymy jeden KCD2Trainer.

Zapomnij o dotychczasowym podziale projektu na:
- Single Player,
- Multi Player,
- osobne profile funkcjonalne dla tych trybów,
- osobne wersje programu,
- osobne koncepcje interfejsu.

Nie projektujemy dwóch produktów. Nie rozwijamy dwóch odrębnych gałęzi funkcjonalnych.

Budujemy jeden spójny program, jeden interfejs, jeden system funkcji, jedną konfigurację i jedną architekturę.

Nie przywracaj dawnego podziału pod innymi nazwami. Nie twórz kolejnych warstw abstrakcji tylko po to, żeby zachować starą architekturę.

## 2. MOJE DECYZJE SĄ WIĄŻĄCE

Nie chcę kolejnych dyskusji o tym, czy warto realizować przyjętą koncepcję.

Zabronione jest:
- ciągłe zadawanie tych samych pytań;
- odrzucanie poleceń wyłącznie dlatego, że wcześniejsza architektura zakładała coś innego;
- samowolne ograniczanie zakresu funkcji;
- dodawanie niezamówionych blokad, ostrzeżeń i ograniczeń;
- pozostawianie funkcji jako atrap z komunikatem „NotImplemented” zamiast pracy nad implementacją;
- tworzenie zadań dla Ralpha, które tylko analizują problem, ale nie prowadzą do jego rozwiązania;
- zatrzymywanie pracy na kolejnych raportach, planach i dokumentacji, kiedy można już modyfikować kod.

Jeżeli występuje rzeczywisty problem techniczny, wskaż konkretny plik, funkcję, przyczynę i możliwe rozwiązanie. Następnie kontynuuj pracę nad pozostałymi elementami. Nie traktuj trudności jako powodu do porzucenia całego zadania.

## 3. ŚRODOWISKO TESTOWE — OBOWIĄZKOWA ŚCIEŻKA

Wszystkie testy, uruchomienia, testy integracyjne i testy manualne programu wykonuj z wykorzystaniem:

`C:\Users\lukib\Desktop\KCD2MULTIPLAYER`

To jest docelowe środowisko testowe tego projektu.

Nie zastępuj go:
- lokalnym serwerem deweloperskim;
- własnym serwerem testowym;
- mockami udającymi rzeczywiste działanie gry;
- innymi instalacjami gry;
- przypadkowymi katalogami testowymi.

Mocki i testy jednostkowe mogą uzupełniać weryfikację, ale nie mogą zastępować testów w docelowym środowisku.

Najpierw sprawdź zawartość wskazanego katalogu i ustal rzeczywistą strukturę środowiska. Nie usuwaj istniejących danych, nie nadpisuj plików gry i nie wykonuj destrukcyjnych operacji bez mojej zgody.

Repozytorium źródłowe:

`C:\Users\lukib\Documents\KCD2Trainer-V2`

## 4. NIE ZAKŁADAJ ZALEŻNOŚCI OD MOJEGO SERWERA

Nie projektuj rozwiązania, które wymaga, żebym hostował serwer, instalował dodatkowe moduły serwerowe, zmieniał konfigurację serwera lub prosił operatorów innych serwerów o instalowanie naszego oprogramowania.

KCD2Trainer ma być samodzielnym programem klienckim.

Nie buduj kolejnych obowiązkowych komponentów serwerowych i nie uzależniaj całego programu od naszego wcześniejszego projektu companion.

Tam, gdzie funkcja wymaga rzeczywistego interfejsu udostępnianego przez środowisko gry lub serwer, nie udawaj jej dostępności ani nie obchodź zabezpieczeń innych systemów. Zamiast tego znajdź prawidłowy mechanizm klienta i realizuj maksymalny zakres funkcjonalności, który jest faktycznie dostępny.

## 5. PRAWDZIWA IMPLEMENTACJA — NIE ATRAPY

Każda funkcja ma zostać przeanalizowana pod kątem:
- rzeczywistej implementacji;
- poprawnego połączenia z interfejsem programu;
- obsługi błędów;
- poprawnego stanu i zapisu konfiguracji;
- poprawnej komunikacji z odpowiednimi modułami;
- rzeczywistego działania w docelowym środowisku.

Nie uznawaj funkcji za gotową tylko dlatego, że:
- istnieje jej wpis w rejestrze;
- pojawił się przycisk w menu;
- kod się kompiluje;
- test jednostkowy przechodzi;
- mock zwraca oczekiwaną odpowiedź.

Każda funkcja musi mieć potwierdzony rzeczywisty rezultat odpowiedni dla jej przeznaczenia.

Nie oznaczaj testów jako zaliczonych, jeśli nie zostały wykonane.

## 6. SPOSÓB PRACY — KONKRETNIE I BEZ KRĘCENIA SIĘ W KÓŁKO

Pracuj bezpośrednio w repozytorium.

Kolejność:
1. Przeanalizuj aktualny stan kodu i wszystkie niezacommitowane zmiany.
2. Zidentyfikuj pozostałości starej architektury.
3. Przygotuj kolejność przebudowy.
4. Wprowadzaj zmiany bezpośrednio w plikach.
5. Kompiluj program.
6. Uruchamiaj testy.
7. Naprawiaj znalezione błędy.
8. Uruchamiaj program w docelowym środowisku.
9. Weryfikuj rzeczywiste działanie funkcji.
10. Przygotuj końcowy raport z wykonanej pracy.

Nie kasuj istniejących zmian Git. Nie cofaj pracy innych agentów. Nie nadpisuj kopii zapasowych bez potrzeby. Przed każdą większą operacją sprawdź skutki dla istniejącego kodu.

Ralph ma realizować zadania, a nie tylko je analizować. Claude Code i pozostali agenci mają weryfikować oraz naprawiać rzeczywiste problemy, zamiast generować kolejne zadania bez końca.

## 7. PRIORYTET: DZIAŁAJĄCY KCD2TRAINER JESZCZE DZISIAJ

Nie chcę kolejnego tygodnia analizowania architektury.

Celem jest działający program, który mogę uruchomić i przetestować.

Najpierw doprowadź do stabilnego uruchomienia programu i działającego interfejsu. Następnie realizuj funkcje według ich znaczenia i rzeczywistej możliwości implementacji.

Nie deklaruj ukończenia bez testów. Jeżeli coś jest niemożliwe w obecnym środowisku, przedstaw konkretną przyczynę i pracuj dalej nad pozostałymi funkcjami.

## 8. RAPORTOWANIE

Raportuj wyłącznie:
- jakie pliki zmodyfikowano;
- co rzeczywiście zaimplementowano;
- co zostało skompilowane;
- jakie testy wykonano i z jakim wynikiem;
- co rzeczywiście zadziałało w docelowym środowisku;
- jakie konkretne problemy nadal pozostały.

Nie zasypuj mnie ogólnymi analizami i powtarzaniem założeń.

**OSTATECZNA DECYZJA PROJEKTOWA:**

Tworzymy jeden KCD2Trainer. To mój program i ja określam jego kierunek. Stara koncepcja dwóch osobnych trybów produktu przestaje obowiązywać. Priorytetem jest rzeczywisty, działający rezultat, a nie niekończące się dyskusje o architekturze.

Zacznij od audytu aktualnego repozytorium i środowiska `C:\Users\lukib\Desktop\KCD2MULTIPLAYER`. Następnie przejdź bezpośrednio do implementacji.
