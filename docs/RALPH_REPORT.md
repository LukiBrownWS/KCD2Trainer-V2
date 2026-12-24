# Raport rundy Ralph — reset architektury KCD2Trainer-V2 (2026-12-23 … 2026-12-24)

Gałąź `ralph/kcd2trainer-v2`, 5 iteracji. Spec: `ralph-kcd2trainer.md`. Wynik: **`status: blocked`** —
kod i testy automatyczne gotowe; kryterium sukcesu użytkownika (prawdziwy gracz w KCD:MP) wymaga klienta
zgodnego z protokołem 128, którego nie ma na tej maszynie.

## Commity rundy

| Commit | Co |
|---|---|
| `17d7005` | spec rundy, runner ograniczony do 5 iteracji |
| `3ae4778` | runner przez `claude -p` |
| `7da539f` | kontrakty wydzielone z dostawców; `check_layers.sh` sprawdza warstwy A–E przy każdym include |
| `70b79b4` | kontrakt nadań w warstwie A, licznik obiektów ESP, test „macierz = rejestr” |
| `1edf1e1` | powiązanie z companionem po adresie IP zamiast `/kt_link` (wtedy tylko do odczytu) |
| `6fe2700` | katalog przedmiotów z interfejsem w A; build: jedna biblioteka na warstwę (`check_targets.sh`) |
| `aa0a63f` | każda strona menu mówi, dlaczego jest niedostępna; testy z atrapami dostawców |
| `19092ac` | **nadawanie przedmiotów zwykłym graczom przy powiązaniu po adresie (D14)**; poprawka adresu z NLua |
| (ten commit) | dokumentacja, raport, `status: blocked` |

## Kryteria ukończenia

| Kryterium | Stan | Dowód |
|---|---|---|
| Warstwy A–E w kodzie i targetach CMake; A i B bez Lua/sieci/companiona | spełnione | `check_layers: OK (0 known exception(s) left)`, `check_targets: OK` (graf `cmake --graphviz`) |
| Bez companiona i Lua menu się otwiera, niedostępne funkcje mają powód | spełnione | `test_menu_model.cpp` (atrapy, milczące `kt_out`), `DLL SMOKE PASSED` |
| `/kt_link` niewymagany | spełnione | powiązanie po adresie; testy panelu i serwisu sprawdzają brak `/kt_link` w tekstach |
| ESP w SP z testami; w MP niedostępne z powodem | spełnione dla dostawcy Lua | `test_esp.cpp`, licznik obiektów i powód; natywny dostawca (kamera/encje z silnika) — niezrobiony, sygnatury niezweryfikowane |
| `ARCHITECTURE.md` i `FEATURE_MATRIX.md` zgodne z kodem i rejestrem | spełnione | test `feature_matrix_matches_the_registry` |
| Czysty build Release i pełna regresja do `build-reset/`; `check_distribution: OK` | spełnione | patrz „Weryfikacja” |
| Przegląd Codex całości rundy: 0 otwartych P1/P2 | spełnione | patrz „Przeglądy” |
| Raport | ten plik | — |

## Priorytet użytkownika: nadawanie przedmiotów w KCD:MP

| Punkt | Stan |
|---|---|
| 1. `grant.enabled = true` w dostarczanym `kt_settings.lua` | zrobione |
| 2. `who` dla zwykłych graczy | `who = "everyone"` |
| 3. automatyczne powiązanie bez `/kt_link` | `allow_address_link = true`; poprawiony błąd, przez który powiązanie po adresie nie działało na prawdziwym serwerze (NLua `tostring(IPAddress)` = `"127.0.0.1: <hash>"`) |
| 4. bez uprawnień admina | test na żywo: gracz `IsPlayerAdmin() == false` |
| 5. przepływ Trainer → Companion → postać → nadanie → potwierdzenie | prawdziwy `KcdMp.Server` 0.52.0 + prawdziwy stos HTTP trenera + gracz wirtualny: `Dodano 3× Cuman shield – postać KtTester – potwierdzone w rejestrze ekwipunku serwera (0 → 3)` |
| 6. walidacja i identyfikacja postaci, bez niejednoznacznego IP | jeden gracz na adres sprawdzany przy każdym nadaniu (`ambiguous_address`), przypięcie do gracza i adresu, polityka, `request_id`, potwierdzenie z `GetPlayerInventory`, ostrzeżenie przy innej postaci niż `-KcdMp_name` |
| 7. testy i dokumentacja | Lua +25 sprawdzeń, natywne +3 testy, test na żywo w trybie `address`; README/CHANGELOG companiona, D14, KNOWN_ISSUES, FEATURE_MATRIX, MP_REAL_TEST_REPORT |
| 8. zweryfikowane działanie | po stronie serwera tak (gracz wirtualny); **w grze nie** |
| **Kryterium sukcesu** | **niespełnione** — brak klienta zgodnego z protokołem 128 (zainstalowany 0.53.0, `protocol v138`) |

Przeszkoda: serwer 0.52.0 (nie wolno aktualizować) przyjmuje tylko protokół 128. Gracz wirtualny nie
dowodzi formatu `GetPlayerIP` prawdziwego gracza ani zapisu w ekwipunku w grze. Procedura dla
użytkownika: `docs/MP_REAL_TEST_REPORT.md`, „Procedura testu 7”.

## Problemy napotkane w rundzie

- Powiązanie po adresie z 2.3.0 nie działało na żadnym prawdziwym serwerze (przyrostek NLua) — testy na
  mockach tego nie widziały; znalezione dopiero przez `live_companion.sh … address`.
- Test Lua „shipped defaults: grants off, admins only” przeczył decyzji użytkownika — zastąpiony testem
  wartości domyślnych modułu (brak klucza = wyłączone).
- Hook sesji blokuje długie polecenia powłoki — skrypty i opisy przez pliki tymczasowe.

## Wymaga testu w grze

- Test 7 (wyżej) i pozostałe z `docs/MP_REAL_TEST_REPORT.md` (overlay w KCD:MP, rozłączenia, 30 min gry).
- Funkcje „wymaga testu w grze” z `docs/FEATURE_MATRIX.md`, w tym ESP w SP.

## Weryfikacja (2026-12-24, gra nie działała — smoke wykonany)

```
rm -rf build-reset; cmake -S . -B build-reset -G Ninja -DCMAKE_BUILD_TYPE=Release
./scripts/test.sh --build-dir build-reset
  check_layers: OK (0 known exception(s) left); check_targets: OK
  458 tests, 0 failures; Lua: 95, 123, 14, 9, 50, 57 checks, 0 failures
  check_distribution: OK; DLL SMOKE PASSED
./scripts/live_companion.sh build-reset <SDK>/server/windows address   -> 458 tests, 0 failures (0 -> 3)
./scripts/live_companion.sh build-reset <SDK>/server/windows code      -> 458 tests, 0 failures (0 -> 2)
```

## Pliki i SHA256

| Plik | SHA256 |
|---|---|
| `build-reset/KCD2Trainer-V2.exe` | `b7bb965502a4e85038dfd35e389d2a6f4ca8dc1f1d735fbf150f67c7d1715a4d` |
| `build-reset/KCD2Trainer-V2.dll` | `341aab539c20671f9fbc7140b5e33dc6eff7f2f369f271521ef331cd9b5095d1` |
| `build-reset/KCD2Trainer-V2-ItemGiver.exe` | `5476b26b3bcd940ef1c63210567e0f099090c00d8c09628ee0dcb97c1f1a8250` |
| `kcdmp-companion/kt_vitals/kt_vitals.lua` (2.4.0) | `16994d7aef3d40f7a2c9d2fc48c7b295e18fcbc3983e976f9f73bf8273312be6` |
| `kcdmp-companion/kt_vitals/kt_grant.lua` (1.3.0) | `23838945d53a2529b0a975de3dfb0a08c7c98d645f8f5beb35276c96de81f12a` |
| `kcdmp-companion/kt_vitals/kt_settings.lua` | `9832bcda96c069b572dbebb517a2c6b7934611f4357abf9eaeff26fefe104c70` |
| `kcdmp-companion/kt_vitals/kt_host_example.lua` | `41a3f903039fd5c2cccbe28e8d5c8a355aa0d1e9a8903d53a1dd5c37802c53bd` |

## Przeglądy

- Zmiana D14 (`19092ac` przed commitem): 0×P1, 1×P2 (README companiona przeczył konfiguracji) i 1×P3 —
  poprawione; ponowny przegląd `19092ac`: „no P1/P2”, 2×P3 — poprawione w commicie raportu.
- Cała runda (`17d7005..19092ac`): 0×P1, 2×P2, 1×P3 — wszystkie poprawione w commicie raportu:
  P2 wyszukiwarka menu pokazywała trafienia ze stron niedostępnych bez powodu (`main_window.cpp`,
  `draw_search` — karta trafień pokazuje teraz powód z `page_availability`; rysowanie bez testu
  automatycznego, logika `page_availability` ma testy); P2 domyślny tryb `live_companion.sh` i stare
  procedury ręczne opierały się na `/kt_link` (domyślnie `address`, procedury oznaczone jako
  nieaktualne); P3 wersja companiona w opisie `mp.own_inventory_browser`.
- Ponowny przegląd poprawek: „Both P2 findings are resolved … No P1/P2”. **Otwartych P1/P2: 0.**
- Po poprawkach: czysty build + `test.sh` (458/458, Lua OK, `check_distribution: OK`, `DLL SMOKE PASSED`)
  i `live_companion.sh` (domyślnie `address`): 0 → 3, 458/458. Sumy SHA256 wyżej są z tego buildu.
