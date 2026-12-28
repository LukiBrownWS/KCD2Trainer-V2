---
status: active
---

# KCD2Trainer-V2 — migracja do KCD:MP 0.54.0 (protocol 138)

> **Pierwszeństwo:** „PERMANENTNA DYREKTYWA WŁAŚCICIELA” w `CLAUDE.md` (2026-12-28). Gdy ta specyfikacja mówi co innego, np. o Companionie albo własnym serwerze jako celu, obowiązuje dyrektywa i treść zadania. Granica zakresu (ochrona klienta i autoryzacja serwerów) pozostaje bez zmian.

Zmiana kierunku zatwierdzona przez użytkownika 2026-12-24, zastępuje poprzednią rundę (status `blocked` w
historii Git, commit `dd1fb00`). Nie kontynuuj prac ukierunkowanych na 0.52.0/128. Dokumenty i UI po polsku, kod
i komentarze po angielsku.

Runda ma **najwyżej 5 iteracji** (`scripts/ralph-limited.sh`). Każda iteracja kończy się rzeczywistą zmianą w
kodzie, kompilacją, testami, poprawą znalezionych błędów i krótkim raportem — nie samą analizą. Jeśli napotkasz
przeszkodę (brakujący element SDK), zbadaj alternatywy i pracuj dalej nad pozostałymi modułami; nie zatrzymuj
całej migracji z jej powodu. Kończ iterację przez `kill $PPID` po commicie (tryb `claude -p`: gdy to się nie uda,
iteracja i tak kończy się razem z sesją — nie szukaj innego procesu do zabicia).

## Zadanie (polecenie użytkownika)

Przeprowadź rzeczywistą migrację KCD2Trainer-V2 do współpracy z KCD:MP 0.54.0 — implementacja, nie kolejny
dokument z planem. Docelowe środowisko: KCD:MP Client/Launcher 0.54.0, KCD:MP Dedicated Server 0.54.0, protocol
138. Nie aktualizuj do wersji pośredniej.

**Najpierw zabezpiecz stan:** `git status`, HEAD, historia commitów; zachowaj istniejące zmiany; bez
`git reset --hard`, `git clean` ani innej operacji destrukcyjnej; osobna gałąź migracyjna od aktualnego stanu,
jeśli to uzasadnione (zapisz decyzję w `DECISIONS.md`); zachowaj dotychczasową implementację jako punkt
odniesienia; nie usuwaj działających modułów tylko dlatego, że wymagają dostosowania.

**Audyt kompatybilności 0.54.0**, samodzielnie, z oficjalnych materiałów: zmiany protokołu sieciowego, SDK
serwera, API Lua, API C/C++, komunikacji klient–serwer, struktury gamemode, obsługi ekwipunku i przedmiotów,
identyfikacji postaci i sesji gracza, integracji Companion, wymagań uruchamiania/ładowania modułów. Nie zakładaj,
że API z 0.52.0 działa identycznie. Materiały 0.54.0 prawdopodobnie trzeba znaleźć online (`docs.kcd-mp.com`,
wydania projektu) — zanotuj źródło i datę każdego dokumentu w `DECISIONS.md`. Nie wymyślaj nieistniejących
funkcji ani interfejsów.

**Migracja kodu — wykonuj zmiany**, zachowując podział na warstwy A–E, kontrakty i granice zależności z
poprzedniej rundy (`scripts/check_layers.sh`, `check_targets.sh`); żadnych obejść architektury tylko po to, żeby
szybciej skompilować:
- *Native Trainer:* loader, EXE, DLL, moduły komunikacji, wykrywanie procesu i klienta, UI, moduły funkcjonalne,
  obsługa błędów/statusów.
- *Companion:* komunikacja TCP, identyfikacja gracza, powiązanie sesji, obsługa żądań, walidacja danych, obsługa
  odpowiedzi serwera.
- *Multiplayer Game Mode:* integracja z 0.54.0, obsługa ekwipunku, nadawanie przedmiotów, synchronizacja danych,
  obsługa zdarzeń gracza, obsługa błędów i logowania.

**Funkcjonalność:** trainer ma działać z KCD:MP 0.54.0, komunikując się z własnym Companion na **własnym,
lokalnym serwerze autorytatywnym** przez jego udokumentowane API — kontynuacja D9/D14 z poprzedniej rundy,
przeniesiona na 138. Nadawanie przedmiotów ma obsługiwać zwykłych graczy bez obowiązkowego wymogu administratora,
gdy funkcja jest tak skonfigurowana. Zachowaj walidację żądań i kontrolę jednoznaczności identyfikacji postaci
(nie przypisuj operacji do gracza wyłącznie na podstawie niejednoznacznego adresu). Nie usuwaj funkcji trainera
bez uzasadnienia technicznego. Gdy coś nie jest możliwe przez udokumentowane, autoryzowane API: wskaż konkretną
przyczynę w `FEATURE_MATRIX.md`/`KNOWN_ISSUES.md` i zaimplementuj najlepszy dostępny interfejs, zamiast milczącego
pominięcia.

**Testy** po każdej istotnej zmianie: kompilacja, testy natywne, testy Lua, granice architektury, zgodność
kontraktów, logi błędów, integracja Companion–Game Mode. Zachowaj testy poprzedniej wersji jako regresję i dodaj
testy specyficzne dla 0.54.0. Nie deklaruj testu z prawdziwym klientem jako zaliczonego bez przeprowadzenia go.
Użytkownikowi zależy na testach przez `KcdMp_launcher.exe` — przygotuj dla nich dokładną, odtwarzalną procedurę
(pliki serwera, ustawienia, co sprawdzić w logu i w grze), nawet jeśli sama pętla nie klika w launcherze.

**Końcowy rezultat:** zaktualizowany kod V2, kompatybilny Companion, kompatybilny Game Mode, build Release,
testy i raport wyników, lista funkcji działających / niedziałających / wymagających testu z prawdziwym
klientem, dokumentacja zmian, gotowy pakiet testowy dla 0.54.0. Każda istotna zmiana możliwa do prześledzenia w
Git.

## Granica zakresu (decyzja asystenta, nie do ponownego rozstrzygania w pętli)

Migracja używa wyłącznie udokumentowanych, autoryzowanych interfejsów KCD:MP i działa tylko na serwerze, który
użytkownik sam obsługuje (lokalna kopia SDK, `[master] url = ""`, nasłuch `127.0.0.1`). Nie omijaj zabezpieczeń
klienta gry ani autoryzacji serwerów, których użytkownik nie jest operatorem — ani w tej rundzie, ani jako
rozwiązanie na brak dostępu do jakiegoś API. Gdy funkcja wymagałaby takiego obejścia: status w macierzy to
„niedostępna z udokumentowanego powodu”, nie próba obejścia.

## Zakres i ograniczenia (z poprzedniej rundy, nadal obowiązują)

- `../KCD2Trainer-SP` tylko do odczytu, bez modyfikacji.
- Git: praca na `ralph/kcd2trainer-v2` (albo nowej gałęzi migracyjnej od niej), małe commity, każdy buduje się i
  przechodzi testy, bez `reset`, `clean`, destrukcyjnego `checkout`, bez push, bez zmian `main`.
- **Jeśli działa `KingdomCome.exe` lub `KcdMp_launcher.exe`:** nie wstrzykuj niczego do nich, nie zamykaj
  procesów użytkownika; używaj `--no-smoke` przy `test.sh` i zapisz, że smoke został pominięty. Zabijaj tylko
  procesy, które sam uruchomiłeś (np. własny testowy `KcdMp.Server.exe`).
- Nie usuwaj testów bez zastąpienia; liczba testów spada tylko wraz z usuniętym kodem, z wpisem w `WORKLOG.md`.

## Context

- Stan po poprzedniej rundzie: warstwy A–E, `docs/ARCHITECTURE.md`, `docs/FEATURE_MATRIX.md`,
  `docs/RALPH_REPORT.md` (commit `dd1fb00`), companion `kt_vitals` 2.4.0 / `kt_grant` 1.3.0 w
  `kcdmp-companion/kt_vitals/`, build poprzedniej rundy w `build-reset/` (zostaw; nowy build do `build-054/`).
- Zasady: `CLAUDE.md`. Historia: `docs/PROJECT_STATE.md`, `KNOWN_ISSUES.md`, `WORKLOG.md`, `DECISIONS.md`,
  `V1_V2_COMPARISON.md`, `MP_REAL_TEST_REPORT.md`.
- Materiały 0.52.x lokalnie: `C:/Users/lukib/Downloads/kcdmp-sdk/` (`KcdMp.d.lua`, `KcdMp-client.d.lua`,
  `llms-small.txt`, `server/windows/`), `~/Downloads/KcdMp-0.51.0-win-x64*`, `KcdMp-0.52.1-win-x64*`. Materiały
  0.54.0 pobrane 2026-12-24 (iteracja 1, źródła i SHA256 w `DECISIONS.md` D15): dokumentacja i definicje Lua w
  `C:/Users/lukib/Downloads/kcdmp-054-docs/`, serwer w `C:/Users/lukib/Downloads/kcdmp-server-054/srv/windows`
  (`KcdMp.Server 0.54.0 (protocol 138)`); gałąź migracyjna `ralph/kcd2trainer-v2-054`, build `build-054/`.
  Klienta 0.54.0 (`KcdMp-0.54.0-win-x64.zip` z kcd-mp.com/download) pętla nie pobiera ani nie instaluje.
- Zainstalowany klient: `C:\Users\lukib\Desktop\KCD2MULTIPLAYER\` — od 2026-12-24 16:58 **0.54.0** (`FileVersion`
  `KcdMp_client.dll`, D16; samoaktualizacja launchera). `client.log` jest jeszcze z sesji 0.53.0/138; pierwszą sesją
  0.54.0 będzie test użytkownika. Test przez `KcdMp_launcher.exe` wobec własnego serwera ma pierwszeństwo nad graczem
  wirtualnym: pakiet `scripts/prepare_054_test_package.sh` → `build-054/pkg-054/`, procedura krok po kroku w
  `docs/MP_REAL_TEST_REPORT.md` (iteracja 2). Git: `C:\Program Files\Git\cmd\git.exe` (nie `git` z MSYS2).

## Skills

`/project-continuity`, `/kcd2trainer-architecture`, `/superpowers:test-driven-development`,
`/superpowers:systematic-debugging`, `/testing-and-release`, `/v1-reference-porting`, `/cheat-engineering`,
`/input-capture-debugging` gdy dotyczy.

Codex (niezależny przegląd, tylko odczyt): `codex exec -s read-only -o <plik> "<zadanie>" < /dev/null` — bez
`< /dev/null` zawisa. Limit czasu 20 minut; brak odpowiedzi odnotuj, oznacz zmianę jako nieprzejrzaną, pracuj
dalej.

## Evidence

```sh
export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH:/c/Users/lukib/AppData/Local/Programs/Lua/bin
./scripts/test.sh --build-dir build-054 [--no-smoke]
./scripts/live_companion.sh build-054 <kopia serwera 0.54.0> address
git status --short; git log --oneline ralph/kcd2trainer-v2..HEAD   # jeśli gałąź migracyjna osobna
```

Git for Windows, nie `git` z MSYS2 (fałszywe zmiany). Gracz wirtualny i atrapa D3D12 to nie jest test w grze.

## Kryteria ukończenia

- [ ] Audyt różnic 0.52.0→0.54.0 (protokół, SDK, Lua, C/C++) spisany w `docs/DECISIONS.md` ze źródłami.
- [ ] Companion (`kt_vitals`/`kt_grant`) działa na serwerze 0.54.0 lokalnym (dowód: log serwera + test na żywo).
- [ ] Trainer wykrywa i obsługuje sesję KCD:MP 0.54.0 (moduł klienta, protokół, co się zmieniło).
- [ ] Nadawanie przedmiotów zwykłym graczom działa pod 0.54.0 tak jak pod 0.52.0 (powiązanie bez `/kt_link`,
      kontrola jednoznaczności, potwierdzenie z ekwipunku) — albo udokumentowany, konkretny powód, czego nie da
      się przenieść.
- [ ] Warstwy A–E, kontrakty i granice zależności zachowane (`check_layers`, `check_targets` nadal `OK`).
- [ ] Czysty build Release i pełna regresja do `build-054/`; `check_distribution: OK`.
- [ ] Przegląd Codex każdej zmiany kodu: 0 otwartych P1/P2 na koniec rundy.
- [ ] `FEATURE_MATRIX.md` zgodny z kodem; lista działających/niedziałających/wymagających testu z prawdziwym
      klientem.
- [ ] Procedura testu przez `KcdMp_launcher.exe` opisana krok po kroku w `docs/MP_REAL_TEST_REPORT.md`.
- [ ] Raport końcowy w `docs/RALPH_REPORT.md`: commity, problemy, co wymaga testu w grze, ścieżki i SHA256.

## Open Questions

