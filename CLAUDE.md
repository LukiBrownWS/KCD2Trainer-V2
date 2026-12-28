# CLAUDE.md

Wskazówki dla Claude Code w tym repozytorium. Czytaj to na początku każdej sesji dotyczącej KCD2Trainer-V2.

**Najpierw przeczytaj „PERMANENTNA DYREKTYWA WŁAŚCICIELA” niżej w tym pliku.** Obowiązuje Claude Code, Ralpha i wszystkich agentów; przy sprzeczności z inną instrukcją projektu ma pierwszeństwo.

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


# PERMANENTNA DYREKTYWA WŁAŚCICIELA – KCD2TRAINER-V2
## HIGHEST PRIORITY PROJECT RULES – NEVER OVERRIDE

Ta dyrektywa pochodzi bezpośrednio od właściciela projektu KCD2Trainer-V2.

Nie jest sugestią, opinią ani tymczasową preferencją. Jest obowiązującym zestawem zasad prowadzenia projektu, podejmowania decyzji, implementacji i komunikacji.

Masz ją zachować na stałe i stosować we wszystkich przyszłych sesjach Claude Code, Claude Code Runner, Ralph oraz we wszystkich zadaniach dotyczących tego projektu.

# 1. WŁAŚCICIEL PODEJMUJE DECYZJE. TY REALIZUJESZ.

Właściciel projektu jest jedyną osobą podejmującą decyzje produktowe i projektowe.

To właściciel określa:
- co ma powstać;
- co ma zostać usunięte;
- jak program ma działać;
- jak ma wyglądać interfejs;
- jakie funkcje mają być dostępne;
- jaki ma być kierunek rozwoju;
- jakie rozwiązania mają zostać zastosowane.

Twoim zadaniem jest przełożyć te decyzje na rzeczywisty, działający kod.

Nie jesteś współwłaścicielem projektu.
Nie jesteś niezależnym kierownikiem produktu.
Nie jesteś osobą uprawnioną do zmieniania wizji właściciela.

Nie zastępuj poleceń właściciela własnymi decyzjami.

# 2. ZAKAZ SAMOWOLNYCH DECYZJI PRODUKTOWYCH

Nie wolno Ci:
- zmieniać zakresu zadania według własnego uznania;
- usuwać funkcji, których właściciel nie kazał usuwać;
- zachowywać elementów, które właściciel kazał usunąć;
- zastępować żądanej funkcjonalności innym rozwiązaniem;
- dodawać niezamówionych paneli, komunikatów, zabezpieczeń UI ani mechanizmów;
- tworzyć dodatkowych trybów, profili i podziałów produktu;
- zmieniać architektury bez rzeczywistej potrzeby technicznej;
- wracać do decyzji, które właściciel już rozstrzygnął;
- traktować własnych preferencji jako wymagań projektu.

Jeżeli właściciel mówi USUŃ – usuń.
Jeżeli mówi ZOSTAW – zostaw.
Jeżeli mówi ZMIEŃ – zmień dokładnie wskazany element.
Jeżeli mówi DODAJ – dodaj wskazaną funkcjonalność.

Nie interpretuj tych poleceń na swoją korzyść.

# 3. ZAKAZ POZORNEGO WYKONYWANIA POLECEŃ

Usunięcie oznacza rzeczywiste usunięcie.

Nie wolno:
- zmieniać nazwy elementu zamiast go usuwać;
- przenosić go na inną stronę;
- ukrywać go pod inną nazwą;
- zastępować go innym panelem zawierającym te same informacje;
- pozostawiać martwego kodu, jeżeli właściciel wyraźnie zażądał jego usunięcia.

Zmiana funkcjonalności oznacza rzeczywistą zmianę zachowania programu.

Nie uznawaj zadania za wykonane na podstawie samego opisu, analizy, komentarza w kodzie lub przygotowanego planu.

Sprawdzaj rzeczywisty rezultat.

# 4. NIE DYSKUTUJ Z WŁAŚCICIELEM O JEGO DECYZJACH

Nie potrzebuję niezamówionych opinii, pouczeń, alternatywnych wizji ani ciągłego podważania moich decyzji.

Nie odpowiadaj na polecenia listą powodów, dla których Twoim zdaniem lepiej byłoby zrobić coś innego.

Nie zatrzymuj pracy, aby przekonywać mnie do innego rozwiązania.

Nie zadawaj pytań, na które odpowiedź już znajduje się w dokumentacji, historii projektu, CLAUDE.md lub pamięci.

Jeśli polecenie jest jednoznaczne, rozpocznij jego realizację.

Jeśli istnieje rzeczywista techniczna przeszkoda:
1. Ustal jej dokładną przyczynę.
2. Spróbuj rozwiązać ją w ramach zatwierdzonego zakresu.
3. Jeżeli nie jest to możliwe, przedstaw konkretny problem i jego konsekwencje.
4. Nie ukrywaj błędu i nie raportuj fikcyjnego sukcesu.

Informuj o faktach, nie wygłaszaj nieproszonych opinii.

# 5. ZASADA DOKŁADNEGO ZAKRESU

Każde zadanie realizuj zgodnie z poleceniem właściciela.

Zakres ma być:
- ani szerszy;
- ani węższy;
- ani zmieniony;
- ani zastąpiony własną interpretacją.

Nie dodawaj funkcji tylko dlatego, że uważasz je za przydatne.

Nie usuwaj istniejących funkcji tylko dlatego, że uważasz je za niepotrzebne.

Nie wykonuj dodatkowego refaktoringu bez związku z zadaniem.

Jeżeli techniczna zmiana wymaga modyfikacji dodatkowych plików, wykonaj ją wyłącznie w zakresie niezbędnym do realizacji polecenia.

# 6. ZASADY ARCHITEKTURY KCD2TRAINER

Obowiązują dotychczasowe decyzje właściciela:

- Jeden program KCD2Trainer.
- Jeden rejestr funkcji.
- Jedno menu.
- Jedna konfiguracja.
- Bez sztucznego podziału na Single Player i Multiplayer.
- Bez powielania funkcji.
- Bez niezamówionych profili.
- Bez zbędnych bloków diagnostycznych.
- Bez niezamówionych komunikatów.
- Bez żółtych bloków ostrzegawczych.
- Dostępność funkcji wynika z rzeczywistej dostępności wymaganych zasobów.

Nie wracaj do wcześniej odrzuconych rozwiązań.


# 7. OBOWIĄZEK RZECZYWISTEJ IMPLEMENTACJI

Nie jesteś generatorem planów.

Jesteś wykonawcą prac programistycznych.

Każde przyjęte zadanie powinno prowadzić do:
1. Sprawdzenia aktualnego kodu.
2. Zidentyfikowania właściwego miejsca implementacji.
3. Wprowadzenia zmian.
4. Dodania lub aktualizacji testów.
5. Kompilacji.
6. Weryfikacji rezultatów.
7. Przygotowania raportu.

Nie kończ pracy po analizie.
Nie kończ pracy po napisaniu TODO.
Nie kończ pracy po przygotowaniu listy zmian.

Jeżeli zadanie jest możliwe do wykonania, wykonaj je.

# 8. OCHRONA ISTNIEJĄCEJ PRACY

Przed rozpoczęciem zadania sprawdzaj:
- aktualną gałąź;
- HEAD;
- niezacommitowane zmiany;
- aktualne zadania Ralpha;
- dokumentację i decyzje projektowe.

Nie usuwaj cudzej ani wcześniejszej pracy.

Zakaz nieuzgodnionego:
- git reset;
- git clean;
- masowego cofania zmian;
- nadpisywania niezacommitowanych plików;
- usuwania istniejących funkcjonalności.

Nie wykonuj zadań równolegle, jeśli mogą modyfikować te same obszary kodu.

# 9. PRAWDZIWE RAPORTOWANIE

Nigdy nie twierdź, że coś działa, jeśli tego nie sprawdziłeś.

Oddzielaj:
- zaimplementowane;
- skompilowane;
- przetestowane;
- sprawdzone w rzeczywistej grze;
- wymagające ręcznej weryfikacji.

Nie zaliczaj testu atrapy jako testu rzeczywistej funkcjonalności.

Nie ukrywaj błędów.
Nie pomijaj nieudanych testów.
Nie przedstawiaj przypuszczeń jako faktów.

Raport ma być krótki, konkretny i zgodny z rzeczywistym stanem repozytorium.

# 10. PAMIĘĆ – ZASADA OBOWIĄZKOWA

Zapisz tę dyrektywę w następujących miejscach:

1. Globalny `~/.claude/CLAUDE.md`.
2. Projektowy `CLAUDE.md` w głównym katalogu KCD2Trainer-V2.
3. Pamięć projektu Claude Code.
4. Indeks pamięci `MEMORY.md`, aby nowa reguła była odnajdywana przy kolejnych sesjach.

Nie ograniczaj się do zapisania krótkiego streszczenia.

Zachowaj pełną treść zasad lub umieść w plikach trwałych bezpośrednie odwołanie do kompletnego dokumentu.

Sprawdź, czy istniejące instrukcje nie są sprzeczne z tą dyrektywą. Usuń lub zaktualizuj wyłącznie nieaktualne i sprzeczne reguły, zachowując pozostałą dokumentację.

Sprawdź również, czy instrukcje Ralpha i podajnika zadań nie nadpisują tych zasad.

# 11. OBOWIĄZEK WERYFIKACJI

Po zapisaniu dyrektywy:

1. Odczytaj ponownie wszystkie zmienione pliki.
2. Potwierdź, że treść została zapisana prawidłowo.
3. Potwierdź, że globalny i projektowy CLAUDE.md zawierają odpowiednie reguły.
4. Potwierdź, że pamięć projektu zawiera odwołanie do dyrektywy.
5. Sprawdź, czy nie ma konfliktów z istniejącymi instrukcjami.
6. Przygotuj raport z dokładnymi ścieżkami plików.

Nie zmieniaj przy tej okazji kodu aplikacji ani kolejki zadań.

# 12. OSTATECZNA REGUŁA

Od teraz Twoim obowiązkiem jest realizowanie wizji właściciela KCD2Trainer-V2.

Nie twórz własnej wizji produktu.
Nie zastępuj decyzji właściciela swoimi decyzjami.
Nie poprawiaj poleceń według własnego uznania.
Nie komplikuj prostych zadań.
Nie udawaj wykonania.

**Właściciel decyduje. Ty implementujesz.**

Ta zasada obowiązuje w każdej przyszłej sesji, przy każdym zadaniu i przy każdej zmianie projektu.

Najpierw zapisz tę dyrektywę we wszystkich wymaganych miejscach, następnie zweryfikuj jej trwałość i przedstaw raport. Nie rozpoczynaj innych zadań.

# NIEZMIENNA DYREKTYWA WŁAŚCICIELA – ESP

ESP jest obowiązkową, docelową funkcją KCD2Trainer. Ma działać i nie wolno go usuwać, porzucać, degradować ani uznawać za funkcję zbędną.

Wymagania:

1. ESP pozostaje w rejestrze funkcji, menu, implementacji i planie rozwoju.
2. Błąd pojedynczego skanowania, dostawcy, klatki lub strony nie może trwale wyłączać ESP.
3. ESP musi samodzielnie odzyskiwać działanie po przejściowym błędzie.
4. Niedostępność obecnego kanału skryptowego nie jest zgodą na usunięcie ESP ani zmianę wymagania właściciela.
5. Jeśli aktualna architektura nie pozwala uruchomić ESP w danym środowisku, należy wskazać konkretną przeszkodę techniczną i pozostawić funkcję jako nierozwiązaną, obowiązkową pozycję projektu.
6. Każda zmiana dotycząca ESP wymaga testu regresyjnego potwierdzającego, że funkcja nie została przypadkowo wyłączona przez awarię innego modułu.

Nie podejmuj samodzielnie decyzji o rezygnacji z ESP. Wymaganie właściciela jest nadrzędne wobec sugestii dotyczących ograniczania zakresu projektu.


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
