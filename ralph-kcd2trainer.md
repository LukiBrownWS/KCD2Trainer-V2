---
status: blocked
---

# KCD2Trainer-V2 — przebudowa architektury na natywny trainer kliencki

Stan docelowy, nie plan kroków. Kierunek zatwierdzony przez użytkownika 2026-12-23 („ARCHITECTURE RESET”) i
zastępuje poprzednią specyfikację (historia w Git). Dokumenty i UI po polsku, kod i komentarze po angielsku.

Runda ma **najwyżej 5 iteracji** (`scripts/ralph-limited.sh`). Porządkuj i poprawiaj w repozytorium; sam plan nie
jest wynikiem. W 5. iteracji: pełna weryfikacja, raport, `status: closed` (albo `blocked` z listą w „Open
Questions”). Kończ iterację przez `kill $PPID` po commicie. Iteracja działa w trybie `claude -p`: buildy, testy i
przeglądy Codex uruchamiaj na pierwszym planie (koniec sesji ubija zadania w tle).

## PRIORYTET UŻYTKOWNIKA (2026-12-24): URUCHOMIĆ NADAWANIE PRZEDMIOTÓW W KCD:MP

Ma pierwszeństwo przed pozostałymi pracami i przed wcześniejszymi zapisami, z którymi jest sprzeczny. Treść od
użytkownika:

> Doprowadź do działającego dodawania przedmiotów w multiplayerze.
>
> 1. `grant.enabled = true` w dostarczanej konfiguracji `kt_settings.lua`.
> 2. Zmień ograniczenie `who = "admins"` tak, aby zwykli gracze również mogli dodawać przedmioty.
> 3. Wykorzystaj automatyczne powiązanie Trainer–Companion–Player bez `/kt_link`.
> 4. Nie wymagaj uprawnień administratora.
> 5. Sprawdź cały przepływ: Trainer → Companion → właściwa postać → nadanie przedmiotu → potwierdzenie wyniku.
> 6. Zachowaj walidację żądań i kontrolę poprawności identyfikacji postaci. Nie przypisuj operacji do gracza
>    wyłącznie na podstawie niejednoznacznego IP.
> 7. Dodaj lub popraw testy i dokumentację.
> 8. Nie kończ na zmianie konfiguracji. Zaimplementuj funkcję w kodzie i zweryfikuj jej działanie.
>
> Pracuj w aktualnej architekturze V2. Nie cofaj istniejących zmian. Jeśli napotkasz ograniczenie SDK, znajdź
> najlepsze dostępne rozwiązanie i udokumentuj konkretną przeszkodę.
>
> **Kryterium sukcesu:** zwykły gracz może dodać przedmiot w lokalnej sesji KCD:MP, a przedmiot trafia do jego
> właściwej postaci. Nie raportuj sukcesu bez dowodu z testu.

Uwaga od asystenta: gracz wirtualny (`scripts/live_companion.sh`) dowodzi tylko przepływu po stronie serwera.
Kryterium sukcesu wymaga prawdziwego gracza z klientem zgodnym z protokołem 128; bez niego zapisz je jako
niespełnione i ustaw `status: blocked` z dokładną procedurą testu dla użytkownika.

## Desired State

V2 to **natywny trainer kliencki w procesie gry** z własnym menu, w którym są wszystkie jego funkcje. Jego
architektura odpowiada architekturze BSP (punkt odniesienia) i wymaganiom poniżej — nie odwrotnie.

### Warstwy (zależności tylko w dół, wymuszone podziałem na targety CMake)

- **A. Native Core** — logika aplikacji, rejestr funkcji, konfiguracja, stan. Bez Lua, sieci i ImGui.
- **B. Native UI** — menu, katalogi, konfiguracja, prezentacja. Zależy od interfejsów A, nie od dostawców.
- **C. Game Data Providers** — dane gry z jednoznacznym statusem dostępności (dostępne / niedostępne + powód).
  Natywne (pamięć gry, pliki gry) tam, gdzie sygnatury są zweryfikowane na `WHGame.dll`.
- **D. Lua Integration** — opcjonalny dostawca. Jej brak, błąd albo milczące `kt_out` nie blokuje startu, menu ani
  funkcji, które jej nie potrzebują.
- **E. Multiplayer Integration** — wyłącznie udokumentowane i autoryzowane interfejsy. Companion opcjonalny:
  trainer bez niego startuje i pokazuje wszystko, co od niego nie zależy, bez błędów i wezwań.

### Wymagania użytkownika

- Żaden krok nie wymaga `/kt_link`, `/give`, komend na czacie ani schowka. Jeśli coś z companionem da się powiązać
  bez udziału gracza (np. adres żądania HTTP porównany z `GetPlayerIP(pid)`, odmowa przy niejednoznaczności),
  zbadaj to i wdroż tylko, gdy nie pozwala przejąć cudzej postaci. Jeśli się nie da, funkcja jest po prostu
  niedostępna z powodem w menu.
- Operacja niepotwierdzona nigdy nie jest pokazana jako sukces; brak danych nie jest pokazany jako zero.
- **ESP / wallhack** działa w Single Player: rysuje przez ściany to, co dostawca danych naprawdę zwraca, ma
  widoczny licznik obiektów i powód, gdy nic nie ma. Stan docelowy to natywny dostawca (kamera i lista encji z
  silnika); dopóki sygnatury nie są zweryfikowane, dostawca Lua zostaje jako opcjonalny. Obliczenia rzutowania
  mają testy.
- Funkcje podzielone wg rzeczywistych możliwości: `docs/FEATURE_MATRIX.md` i rejestr mówią to samo.

## Zakres i ograniczenia

- **W sesji KCD:MP nie ma ESP ani innych funkcji dających przewagę nad graczami**, nie omijamy zabezpieczeń
  klienta, autorytetu serwera ani anty-cheatu, nie uruchamiamy tam skryptów klienta (D7, D9). Menu pokazuje to jako
  niedostępne z powodem. To decyzja asystenta o tym, czego nie robi; nie zmieniaj jej w pętli.
- **BSP**: źródło pomysłów na architekturę i zachowanie (`~/Desktop/KCD2MULTIPLAYER/BSP_KCD2/bspkcd2.dll`,
  `~/Documents/BSP/KCD2/` — `log.txt`, `lang/`, `settings.json`, `default.json`; zrzuty i D12/D13 w
  `docs/DECISIONS.md`). Analiza statyczna, bez uruchamiania i bez modyfikacji. **Nie kopiuj kodu ani zasobów BSP**;
  sygnatura może posłużyć jako trop, który weryfikujesz samodzielnie na `WHGame.dll`.
- Serwer KCD:MP 0.52.0 / protokół 128: nie aktualizuj. `../KCD2Trainer-SP` tylko do odczytu.
- Git: gałąź `ralph/kcd2trainer-v2`, małe commity, każdy buduje się i przechodzi testy. Bez `reset`, `clean`,
  destrukcyjnego `checkout`, bez push i zmian `main`. `build-verify.log` zostaw. `build-ralph/` z poprzedniej rundy
  zostaw; nowy build idzie do `build-reset/`.
- Nie usuwaj działającej funkcji bez zastąpienia i nie gub testów: liczba testów spada tylko wraz z usuniętym
  kodem, z wpisem w `WORKLOG.md`.
- **Użytkownik może w tej chwili grać.** Jeśli działa `KingdomCome.exe`: nie wstrzykuj niczego, nie zamykaj
  procesów, ustaw `KT_NO_SMOKE=1` (smoke otwiera okna) i zapisz, że smoke został pominięty; uruchom go, gdy gra
  nie działa. Zabijaj tylko procesy, które sam uruchomiłeś.

## Context

- Zasady: `CLAUDE.md`. Stan: `docs/PROJECT_STATE.md`, `KNOWN_ISSUES.md` (nieudane podejścia!), `WORKLOG.md`,
  `DECISIONS.md`, `FEATURE_MATRIX.md`, `MP_REAL_TEST_REPORT.md`, `V1_V2_COMPARISON.md`.
- Punkt startu do sprawdzenia: `src/dll/trainer_entry.cpp` składa wszystko ręcznie z globali; `CMakeLists.txt` ma
  `kt_v2_portable` wspólny dla silnika, sieci, danych i części UI. Zależności od Lua:
  `grep -rl "IScriptChannel\|exec_lua" src`; od `kt_out`: `grep -rn "kt_out\|write_out" src`; od companiona:
  `src/data/`, `kcdmp-companion/`.
- Na początku powstaje `docs/ARCHITECTURE.md`: co natywne, co przez Lua, co przez `kt_out`, co przez companiona, co
  z UI działa samo, co zbędne / zduplikowane / źle rozdzielone — i od razu zaczyna się porządkowanie.
- KCD:MP SDK: `C:/Users/lukib/Downloads/kcdmp-sdk/` (tylko czytaj i kopiuj).

## Skills

`/project-continuity`, `/kcd2trainer-architecture`, `/superpowers:test-driven-development`,
`/superpowers:systematic-debugging`, `/testing-and-release`, `/v1-reference-porting`, `/cheat-engineering`,
`/input-capture-debugging` gdy dotyczy. `/superpowers:brainstorming` pomiń — kierunek jest ustalony.

Codex (niezależny przegląd każdej zmiany kodu, tylko odczyt; nie edytuj plików, które czyta):
`codex exec -s read-only -o <plik> "<zadanie>" < /dev/null` — bez `< /dev/null` zawisa. Limit czasu 20 minut; brak
odpowiedzi odnotuj i oznacz zmianę jako nieprzejrzaną.

## Evidence

```sh
export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH:/c/Users/lukib/AppData/Local/Programs/Lua/bin
./scripts/test.sh --build-dir <katalog> [--no-smoke]  # warstwy, testy, Lua, check_distribution, smoke DLL
# KT_NO_SMOKE=1 nie zawsze dociera do test.sh — przy działającej grze używaj --no-smoke
./scripts/live_companion.sh <katalog> /c/Users/lukib/Downloads/kcdmp-sdk/server/windows
git status --short; git log --oneline main..HEAD
```

Git for Windows, nie `git` z MSYS2 (ten pokazuje fałszywe zmiany). Atrapa (`dll_smoke.sh`) i gracz wirtualny to
nie jest test w grze.

## Kryteria ukończenia

- [ ] Warstwy A–E w kodzie i targetach CMake; A i B budują się bez nagłówków Lua, sieci i companiona (dowód:
      lista linkowania i `grep`).
- [ ] Bez companiona i bez działającego Lua menu otwiera się, a każda niedostępna funkcja ma powód (test
      automatyczny z atrapą dostawców i smoke).
- [ ] `/kt_link` nie jest wymagany w żadnej ścieżce ani tekście UI jako krok konieczny.
- [ ] ESP w SP: opisane wyżej, z testami; w MP niedostępne z powodem.
- [ ] `docs/ARCHITECTURE.md` i `FEATURE_MATRIX.md` zgodne z kodem i rejestrem.
- [ ] Czysty build Release i pełna regresja do `build-reset/`; `check_distribution: OK`.
- [ ] Przegląd Codex całości rundy: 0 otwartych P1/P2.
- [ ] Raport `docs/RALPH_REPORT.md`: commity, problemy, co wymaga testu w grze, ścieżki i SHA256 plików.

## Decyzja użytkownika (2026-12-24): nadawanie przy powiązaniu po adresie IP — WŁĄCZONE

Odpowiedź na pytanie z iteracji 3: „Włącz”. Operator ma mieć opcję w `kt_settings.lua`, która pozwala
`kt_grant` nadawać przedmioty przy powiązaniu po adresie; w dostarczanym `kt_settings.lua` jest włączona, a brak
klucza w konfiguracji oznacza wyłączoną. Użytkownik zna skutek: ktoś z tego samego publicznego adresu może w
pewnych warunkach nadać przedmioty cudzej postaci. Pozostałe zabezpieczenia (jeden gracz na adres, przypięcie
do gracza i adresu, polityka `kt_grant`, potwierdzenie z ekwipunku serwera) zostają. TDD, przegląd Codex, wpis w
`DECISIONS.md` (D14), `KNOWN_ISSUES.md`, `FEATURE_MATRIX.md` i README companiona; teksty w UI zgodne z
ustawieniem serwera. To ma pierwszeństwo przed porządkami.

## Open Questions

- ~~(iteracja 3) Czy powiązanie po adresie ma pozwalać na nadania?~~ Odpowiedziane „Włącz” — wdrożone w
  iteracji 5 (`19092ac`, `allow_address_link`).
- **Blokada (iteracja 5) — kryterium sukcesu priorytetu użytkownika niespełnione:** nie ma prawdziwego gracza
  z klientem zgodnym z protokołem 128 (zainstalowany klient 0.53.0 = protokół 138, serwer 0.52.0 nie wolno
  aktualizować). Dowiedzione tylko po stronie serwera (prawdziwy `KcdMp.Server` + gracz wirtualny, 0 → 3).
  Do zrobienia przez użytkownika: test 7 w `docs/MP_REAL_TEST_REPORT.md` („Procedura testu 7”).
  Niesprawdzone bez niego: format `GetPlayerIP` prawdziwego gracza vs adres TCP trenera, zapis w ekwipunku
  w grze, zachowanie anty-cheatu. Raport: `docs/RALPH_REPORT.md`.
- Natywny dostawca ESP (kamera i lista encji z `WHGame.dll`) niezrobiony — sygnatury niezweryfikowane;
  ESP w SP działa przez opcjonalnego dostawcę Lua, z licznikiem i powodem.

