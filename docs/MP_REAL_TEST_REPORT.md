# KCD2Trainer-V2 — co wymaga prawdziwego testu multiplayer (2026-12-23)

Cel: serwer KCD:MP **0.52.0, protokół 128**. Nic z poniższych nie jest potwierdzone w grze.

Build do testów: `build-ralph/` (commit `b0f53d7`), SHA256:
```
KCD2Trainer-V2.exe: 2e281773eb91b5c9bdb28325da1846f0d77df556832aed2276c3d286b4e597ee
KCD2Trainer-V2.dll: 2d0216e55af9207ac0371e5d74ed6ff65bcc440451ed573abfba44d48be5162b
KCD2Trainer-V2-ItemGiver.exe: fc66e6c547f425b1ccc59cf9655eb051a492326d41bec36a3989175fd3e52926
```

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
| 6 | Powiązanie po adresie IP, bez komendy na czacie (kt_vitals 2.3.0) | prawdziwy serwer 0.52.0: odmowa `no_player_at_address` (gracz wirtualny nie ma adresu); samo powiązanie z adresu tylko w testach Lua na atrapie | wejdź na serwer z companionem 2.3.0, nic nie wpisuj | panel pokazuje zdrowie i staminę; przy kilku graczach z jednego IP — „niedostępna” z powodem |
| 7 | Dodanie przedmiotu | gracz wirtualny: `granted`, rekordy 0 → 2 | dodaj przedmiot; sprawdź ekwipunek **w grze** | `granted`, przedmiot w ekwipunku i po ponownym wejściu; anty-cheat nie zabiera (`[audit] mode = "enforce"`) |
| 8 | Nadanie niezapisane przez serwer | gracz wirtualny | — | trainer pokazuje „NIE potwierdzono” |
| 9 | Rozłączenie, restart serwera, ponowne wejście | nie | rozłącz, połącz; po restarcie serwera nic nie wpisuj | brak crasha, status wraca bez restartu gry |
| 10 | 30 minut gry na serwerze | nie | normalna rozgrywka, kilka otwarć menu | brak crasha z `KCD2Trainer-V2.dll` na stosie |
| 11 | Funkcje oznaczone w `FEATURE_MATRIX.md` „wymaga testu w grze” | testy jednostkowe / Lua | SP i MP osobno | zgodnie z opisem funkcji |

## Czego test bez klienta nie może wykazać

- Czy gra opakowuje swap chain (Streamline, nakładki Steam) i ile ma kolejek DIRECT.
- Czy przedmiot zapisany w rekordach serwera pojawia się w ekwipunku w grze.
- Zachowanie launchera KCD:MP i jego anty-cheatu wobec wstrzykniętej DLL.

## Jak odtworzyć sprawdzenia bez gry

```sh
./scripts/test.sh --build-dir <katalog>                                  # testy + smoke prawdziwej DLL
./scripts/live_companion.sh <katalog> <SDK>/server/windows              # prawdziwy serwer, gracz wirtualny
```
