---
status: active
---

# KCD2Trainer-V2 — specyfikacja pętli Ralph

Stan docelowy, nie plan kroków. Każda iteracja sama ocenia rzeczywistość i wybiera, co dać największą wartość.
Dokumenty i UI po polsku, kod i komentarze po angielsku.

**Status w nagłówku.** `active` = pętla pracuje. Gdy wszystkie pozostałe braki wymagają działania użytkownika
(sekcja „Open Questions”), ustaw `status: blocked` i wypisz tam dokładnie, co ma zrobić. Gdy kryteria ukończenia
są spełnione, ustaw `status: closed`. Runner zatrzymuje się przy obu.

## Desired State

KCD2Trainer-V2 to **trainer kliencki działający w procesie gry**. Stabilnie ładuje się do KCD2 (SP oraz KCD:MP),
działa przez całą sesję multiplayer na serwerze 0.52.0 (protokół 128) i realizuje wszystkie technicznie dostępne,
autoryzowane funkcje klienckie. Panel administracyjny serwera ani komendy admina **nie zastępują** funkcji
klienckich.

### Priorytety (w tej kolejności)

1. **Ładowanie:** loader → wykrycie gry → DLL → moduły → overlay, także przy uruchomieniu gry przez launcher KCD:MP,
   przed i po dołączeniu do serwera. Każdy etap zostawia w `trainer.log` jednoznaczny wpis sukcesu albo przyczynę.
2. **Sesja multiplayer:** wykrycie sesji i stanu połączenia, komunikacja Trainer–Companion, błąd 12002,
   rozłączenie i ponowne połączenie bez restartu gry, stabilność w trakcie rozgrywki.
3. **Funkcje V2:** każda pozycja `docs/FEATURE_MATRIX.md` ma ustalone działanie w SP, po załadowaniu w KCD:MP i po
   połączeniu, używane dane i interfejsy, ograniczenia oraz jeden ze statusów: *wykonalna i przetestowana*
   (dowód z gry), *wykonalna, wymaga implementacji*, *wymaga dodatkowego interfejsu lub zależności*, *niewykonalna
   z udokumentowanego powodu*. „Niewykonalna” dopiero po analizie (kod, API, prototyp), z zapisanym dowodem.
   Szukaj też nowych możliwości i dopisuj je do macierzy.
4. **Naprawa potwierdzonych błędów:** DLL, komunikacja, Companion, overlay, synchronizacja stanu, pamięć, wyjątki,
   stabilność przy połączeniu. Przyczyna z dowodem przed poprawką.
5. **Rozszerzalność pod gamemode:** tryb serwera (pole `gamemode` z `http_status`) i możliwości zadeklarowane przez
   serwer wybierają w trainerze, które moduły i funkcje są dostępne. Nowy moduł dodaje się bez przerabiania
   `trainer_entry.cpp` dla każdego z osobna.

### Kryteria ukończenia (mierzalne)

Automatyczne — muszą przechodzić po każdej iteracji:

- [ ] `./scripts/test.sh --build-dir <pusty katalog>` kończy się `ALL TEST SUITES PASSED` i `check_distribution: OK`.
- [ ] Testy na żywo (`KT_LIVE_KCDMP_STATUS`, `KT_LIVE_KTVITALS_PORT`) przechodzą przeciw lokalnemu
      `KcdMp.Server` 0.52.0 z bieżącym companionem.
- [ ] Każda poprawka błędu ma test, który bez niej zawodzi.
- [ ] Każda pozycja `FeatureRegistry` ma wiersz w `docs/FEATURE_MATRIX.md`; zero wierszy „do zbadania”.
- [ ] `git -C ../KCD2Trainer-SP status --porcelain` i `diff HEAD` bez zmian względem początku iteracji.
- [ ] Niezależny przegląd Codex każdej zmiany kodu: 0 otwartych Critical i Important.

W prawdziwej grze — wyłącznie z logów i relacji użytkownika (`trainer.log`, `history.json`, `KcdMp/client.log`);
build, testy i mocki ich nie zastępują:

- [ ] DLL, overlay i INSERT działają po dołączeniu do serwera 0.52.0 (`Dx12Renderer: ... -> Active`, menu, powrót
      sterowania).
- [ ] `mp: session ok` i odpowiedź companiona (linked) na serwerze z `kt_vitals`.
- [ ] Co najmniej jedno dodanie przedmiotu w sesji MP z wynikiem `granted` i przedmiotem w ekwipunku.
- [ ] Rozłączenie i ponowne połączenie bez restartu gry i bez crasha.
- [ ] 30 minut gry na serwerze bez crasha z modułem trainera na stosie.
- [ ] Każda funkcja oznaczona *wykonalna i przetestowana* ma wpis, kiedy i w której sesji ją potwierdzono.

## Zakres i ograniczenia

- **KCD:MP zostaje w wersji 0.52.0 (protokół 128).** Nie aktualizuj serwera ani zainstalowanego klienta.
- **Autoryzowane mechanizmy.** Nie obchodzimy zabezpieczeń klienta KCD:MP, autorytetu serwera ani anty-cheatu, nie
  wykonujemy natywnie tego, czego guard zabrania skryptom, i nie pokazujemy przewagi nad innymi graczami
  (`visuals.player_esp`). Powód: to oszukiwanie innych osób; decyzje D7/D9. Taka pozycja dostaje w macierzy status
  „nie realizowana” z powodem, nie „niemożliwa”.
- Na cudzych serwerach tylko to, na co pozwala ich operator. Testy wyłącznie na lokalnym serwerze
  (`[master] url = ""`, nasłuch na `127.0.0.1`), na kopii katalogu serwera.
- `../KCD2Trainer-SP` tylko do odczytu.
- Git: praca i commity na gałęzi `ralph/kcd2trainer-v2`; bez push, bez zmian `main`, bez destrukcyjnych operacji.
- Loader i sposób wstrzykiwania V2 zostają, chyba że dowód pokaże w nich błąd.
- Nie pytaj o rutynowe decyzje; zapisuj je w `docs/DECISIONS.md`.

## Context

- Zasady: `CLAUDE.md`. Stan i nieudane podejścia: `docs/PROJECT_STATE.md`, `docs/KNOWN_ISSUES.md`,
  `docs/WORKLOG.md`, `docs/DECISIONS.md`. Inwentaryzacja: `docs/FEATURE_MATRIX.md`.
- Ładowanie: `src/loader/`, `src/injector/`, `src/dll/entry.cpp`, `src/dll/trainer_entry.cpp`.
  Overlay i wejście: `src/render/`. Silnik i SP: `src/engine/`. Multiplayer: `src/data/`, `src/net/`,
  `kcdmp-companion/kt_vitals/`. Granica wyjątków: `src/core/guard.hpp`.
- KCD:MP SDK i serwer 0.52.0: `C:/Users/lukib/Downloads/kcdmp-sdk/` (definicje `KcdMp.d.lua`,
  `KcdMp-client.d.lua`, `llms-small.txt`; serwer w `server/windows/`). Nie zmieniaj tego katalogu, kopiuj go.
- Lokalny serwer testowy: kopia `server/windows` + pliki `kt_*.lua` w `gamemodes/`, `server.toml` ze
  `script = "gamemodes/kt_host_example.lua"`, własnym portem i `log_file`; w `kt_settings.lua` `bind =
  "127.0.0.1"`. Jeden proces na port.
- Dowody z gry: `%LOCALAPPDATA%\KCD2Trainer-V2\` (`logs\trainer.log`, `logs\loader.log`, `history.json`),
  `%LOCALAPPDATA%\KcdMp\` (`client.log`, `crash-*.txt`). `trainer.log` jest nadpisywany przy starcie — skopiuj go,
  zanim uruchomisz coś, co pisze do tego samego katalogu.
- W crashach sprawdzaj, czy stos prowadzi do `bspkcd2.dll` (BSP, inny trainer) — taki crash nie obciąża V2 bez
  dalszych dowodów, a sesje z BSP nie dowodzą stabilności.
- Loader wstrzykuje DLL ze swojego katalogu: do testu w grze uruchamiaj loader z **najnowszego** buildu i zapisz
  jego SHA256 w `WORKLOG.md`.

## Skills

`/project-continuity` przed pracą; `/ralph-loops`; `/superpowers:systematic-debugging` przy błędach;
`/superpowers:test-driven-development` przy kodzie; `/testing-and-release` przed oddaniem;
`/input-capture-debugging`, `/kcd2trainer-architecture`, `/v1-reference-porting` gdy dotyczą; `/confer` do Codex.

Codex: `codex exec -s read-only -o <plik> "<zadanie>"`, w tle (audyt całości trwał ok. 25 min). Brak odpowiedzi:
sprawdź proces i log; jeśli log nie rośnie przez 10 minut, zapisz to w `WORKLOG.md` i pracuj dalej, a zmianę
oznacz jako nieprzejrzaną.

## Evidence

```sh
# MSYS2 UCRT64
export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH:/c/Users/lukib/AppData/Local/Programs/Lua/bin
./scripts/test.sh --build-dir <pusty katalog poza build/>
KT_LIVE_KCDMP_STATUS=127.0.0.1:<port> KT_LIVE_KTVITALS_PORT=<port> <build>/kt_v2_native_tests.exe
git status --short; git log --oneline main..HEAD
grep -c "do zbadania" docs/FEATURE_MATRIX.md
grep -nE "Active|session ok|linked|grant:|exception stopped|12002" "$LOCALAPPDATA/KCD2Trainer-V2/logs/trainer.log"
```

`git status` może pokazać jako zmienione pliki identyczne z `HEAD` (nieświeży indeks, `autocrlf`); sprawdź
`git diff --stat`, zanim uznasz, że ktoś je edytował.
Używaj Git for Windows: z `/c/msys64/usr/bin` na początku `PATH` uruchamia się `git` z MSYS2 (bez `autocrlf`), który
pokazuje cudze pliki jako zmienione w całości. Zmienne `KT_LIVE_*` nie przechodzą przez `test.sh` — testy na żywo
uruchamiaj bezpośrednio plikiem `kt_v2_native_tests.exe`.

## Testy w prawdziwej grze

Lista otwartych testów w grze: `docs/MP_REAL_TEST_REPORT.md`. Bez klienta: `scripts/dll_smoke.sh` (prawdziwa DLL w
atrapie D3D12, część `test.sh`) i `scripts/live_companion.sh` (prawdziwy serwer, gracz wirtualny).

Pętla nie gra sama. Przygotowuje build, lokalny serwer i krótką procedurę (`docs/MANUAL_SMOKE_TEST_*.md`), a po
sesji użytkownika czyta logi i zapisuje, co zostało potwierdzone. Bez nowych logów nie poprawiaj „na domysł”.

## Open Questions

- **Klient 0.52.** Zainstalowany jest klient KCD:MP 0.53.0 (w `client.log` `protocol v138`), a serwer docelowy to
  0.52.0 (protokół 128). Test z graczem wymaga klienta zgodnego z protokołem 128. Potrzebne od użytkownika: taki
  klient albo decyzja, jak go pozyskać. Do tego czasu kryteria „w grze” dla MP pozostają niespełnione.
- **Serwer bez `kt_vitals`.** Publiczne serwery bez companiona nie dają trainerowi danych postaci ani dodawania
  przedmiotów; 12002 na porcie 27880 to właśnie ten przypadek. Funkcje zależne od companiona testuj lokalnie.
- **Start runnera.** `scripts/ralph` przekazuje prompt do `claude` przez here-string (stdin nie jest terminalem);
  tego zachowania nie sprawdzono, bo runner nie był uruchamiany.
