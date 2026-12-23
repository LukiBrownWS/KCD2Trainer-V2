# KCD2Trainer-V2 — co wymaga prawdziwego testu multiplayer (2026-12-23)

Cel: serwer KCD:MP **0.52.0, protokół 128**. Nic z poniższych nie jest potwierdzone w grze.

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
| 6 | `/kt_link` wpisane przez gracza | gracz wirtualny na prawdziwym serwerze | wpisz kod z zakładki Multiplayer na czacie | panel pokazuje zdrowie i staminę; serwer: `linked` |
| 7 | Dodanie przedmiotu | gracz wirtualny: `granted`, rekordy 0 → 2 | dodaj przedmiot; sprawdź ekwipunek **w grze** | `granted`, przedmiot w ekwipunku i po ponownym wejściu; anty-cheat nie zabiera (`[audit] mode = "enforce"`) |
| 8 | Nadanie niezapisane przez serwer | gracz wirtualny | — | trainer pokazuje „NIE potwierdzono” |
| 9 | Rozłączenie, restart serwera, ponowne wejście | nie | rozłącz, połącz; po restarcie serwera ponów `/kt_link` | brak crasha, status wraca bez restartu gry |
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
