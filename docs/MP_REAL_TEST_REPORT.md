# KCD2Trainer-V2 — co wymaga prawdziwego testu multiplayer (2026-12-23)

Cel: serwer KCD:MP **0.52.0, protokół 128**. Nic z poniższych nie jest potwierdzone w grze.

Build do testów (2026-12-24): `build-reset/` (gałąź `ralph/kcd2trainer-v2`, commit raportu rundy), SHA256:
```
KCD2Trainer-V2.exe: b7bb965502a4e85038dfd35e389d2a6f4ca8dc1f1d735fbf150f67c7d1715a4d
KCD2Trainer-V2.dll: 341aab539c20671f9fbc7140b5e33dc6eff7f2f369f271521ef331cd9b5095d1
KCD2Trainer-V2-ItemGiver.exe: 5476b26b3bcd940ef1c63210567e0f099090c00d8c09628ee0dcb97c1f1a8250
```
Companion: `kcdmp-companion/kt_vitals/` (kt_vitals 2.4.0, kt_grant 1.3.0) — sumy w `docs/RALPH_REPORT.md`.

## Warunek wstępny

| Problem | Stan |
|---|---|
| Zainstalowany klient to 0.53.0 (`client.log`: `protocol v138`), serwer to protokół 128. | Potrzebny klient zgodny z 128. Bez niego żaden test z graczem na 0.52.0 nie jest możliwy. |
| Publiczne serwery bez `kt_vitals` nie dają danych postaci ani dodawania przedmiotów (12002). | Testy companiona na własnym serwerze z companionem 2.2.1. |
| BSP załadowany razem z V2 (crash `bspkcd2.dll+0x16438d`). | Testuj bez BSP, inaczej crash nie mówi nic o V2. |

## Testy

Logi: `%LOCALAPPDATA%\KCD2Trainer-V2\logs\trainer.log` i `loader.log`, `%LOCALAPPDATA%\KcdMp\client.log`.
`trainer.log` jest nadpisywany przy starcie — skopiuj go po każdej próbie.

| # | Co sprawdzić | Sprawdzone bez klienta | Jak w grze | Szukane w logu |
|---|---|---|---|---|
| 1 | Loader i overlay przy normalnym starcie | atrapa D3D12, prawdziwa DLL | loader, potem dołącz do serwera; INSERT | `-> Active`, menu widoczne, sterowanie wraca po zamknięciu |
| 2 | Wstrzyknięcie do już działającej gry | atrapa | wejdź na serwer, potem loader | `adopting a swap chain created before the hooks`, `-> Active`. Jeśli `Error`: gra opakowuje swap chain lub ma kilka kolejek |
| 3 | KCD:MP załadowany po trainerze | atrapa z pustym `KcdMp_client.dll` | loader w menu gry, potem połączenie | `session: switched to multiplayer`, `mp: worker started`, panel MP |
| 4 | Zmiana rozdzielczości / trybu ekranu, Alt+Tab z otwartym menu | `ResizeBuffers`, `ResizeBuffers1` (także z nową kolejką) w atrapie; Alt+Tab nie | w trakcie sesji | brak `-> Error`, brak `exception stopped`, mysz nie zostaje zablokowana |
| 5 | Status sesji | prawdziwy serwer 0.52.0 | połączony gracz | `mp: session ok` |
| 6 | Powiązanie po adresie IP, bez komendy na czacie (kt_vitals 2.4.0) | prawdziwy serwer 0.52.0, gracz wirtualny pod `127.0.0.1` (`live_companion.sh … address`): powiązane, zdrowie odczytane. W 2.3.0 nie działało (przyrostek NLua w adresie, `KNOWN_ISSUES.md`) | wejdź na serwer z companionem 2.4.0, nic nie wpisuj | panel pokazuje zdrowie i staminę; przy kilku graczach z jednego IP — „niedostępna” z powodem |
| 7 | **Dodanie przedmiotu przez zwykłego gracza (priorytet użytkownika, D14)** | gracz wirtualny, nie admin, bez `/kt_link`, dostarczana polityka: `granted`, rekordy 0 → 3, postać `KtTester` | procedura niżej | `granted`, przedmiot w ekwipunku **w grze** i po ponownym wejściu; anty-cheat nie zabiera (`[audit] mode = "enforce"`) |
| 8 | Nadanie niezapisane przez serwer | gracz wirtualny | — | trainer pokazuje „NIE potwierdzono” |
| 9 | Rozłączenie, restart serwera, ponowne wejście | nie | rozłącz, połącz; po restarcie serwera nic nie wpisuj | brak crasha, status wraca bez restartu gry |
| 10 | 30 minut gry na serwerze | nie | normalna rozgrywka, kilka otwarć menu | brak crasha z `KCD2Trainer-V2.dll` na stosie |
| 11 | Funkcje oznaczone w `FEATURE_MATRIX.md` „wymaga testu w grze” | testy jednostkowe / Lua | SP i MP osobno | zgodnie z opisem funkcji |

## Procedura testu 7 (kryterium sukcesu użytkownika)

Kryterium: zwykły gracz dodaje przedmiot w lokalnej sesji KCD:MP i przedmiot trafia do **jego** postaci.
Dziś **niespełnione** — brak klienta zgodnego z protokołem 128 (wyżej). Kroki, gdy klient będzie:

1. Serwer 0.52.0 z SDK (`C:/Users/lukib/Downloads/kcdmp-sdk/server/windows`, kopia), w `server.toml`
   `[combat] tables` (eksport `tools/KcdMp.ExportTables.exe`, bez niego `unknown_item`).
2. Do folderu trybu gry: `kt_vitals.lua`, `kt_grant.lua`, **dostarczany** `kt_settings.lua` (bez zmian:
   `enabled = true`, `who = "everyone"`, `allow_address_link = true`) i 5 linii z `kt_host_example.lua`.
   Log serwera: `[kt_grant] 1.3.0: grants ON for everyone`, `[kt_vitals] listening on TCP 0.0.0.0:27880`.
3. Gracz **bez rangi admina**, jedyny z tego adresu IP: launcher KCD:MP → połącz z `127.0.0.1` → loader
   `KCD2Trainer-V2.exe`. **Niczego nie wpisuj na czacie.** Port companiona w trenerze: `27880` (karta „Companion serwera”).
4. INSERT → „Multiplayer”: „Twoja postać” = Działa; „Dodawanie przedmiotów” = Działa z notką „postać
   ustalona po adresie IP”. Jeśli „niedostępne”: zapisz powód (np. `no_player_at_address` = format
   `GetPlayerIP` inny niż adres TCP — `KNOWN_ISSUES.md`).
5. „Przedmioty” → „Jaspis” → ilość 5 → „Add to Inventory”. Oczekiwane: trener „Dodano 5× … – postać
   <Twój nick> – potwierdzone w rejestrze ekwipunku serwera (a → a+5)”; czat `[kt] added 5x Jasper`; log
   serwera `[kt_grant] <nick> (pid N) <- 5x bsmt_jaspis … confirmed=true`; **w grze** 5 sztuk w ekwipunku,
   także po ponownym wejściu.
6. Kontrola tożsamości: drugi klient z tego samego IP → trener pokazuje `ambiguous_address`, nic nie zostaje
   nadane.

## Czego test bez klienta nie może wykazać

- Czy gra opakowuje swap chain (Streamline, nakładki Steam) i ile ma kolejek DIRECT.
- Czy przedmiot zapisany w rekordach serwera pojawia się w ekwipunku w grze.
- Zachowanie launchera KCD:MP i jego anty-cheatu wobec wstrzykniętej DLL.

## Jak odtworzyć sprawdzenia bez gry

```sh
./scripts/test.sh --build-dir <katalog>                                  # testy + smoke prawdziwej DLL
./scripts/live_companion.sh <katalog> <SDK>/server/windows              # prawdziwy serwer, gracz wirtualny po adresie IP, zwykły gracz (D14)
./scripts/live_companion.sh <katalog> <SDK>/server/windows code         # ścieżka zgodności starszych trenerów (/kt_link)
```
