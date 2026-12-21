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
