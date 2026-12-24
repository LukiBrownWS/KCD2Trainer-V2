# Test manualny — Stage 5: Item Grant („Add to inventory”) w KCD:MP

> **Nieaktualne od 2026-12-24 (D14).** Nie kopiuj i nie wpisuj `/kt_link`: zwykły gracz dodaje przedmioty
> przy powiązaniu po adresie IP (dostarczany `kt_settings.lua`, kt_grant 1.3.0). Kroki z `/kt_link`
> poniżej dotyczą tylko starych wersji. Aktualna procedura: `docs/MP_REAL_TEST_REPORT.md`, „Procedura
> testu 7”.

Status: **procedura, jeszcze NIE uruchomiona z prawdziwym graczem.** Wymaga serwera KCD:MP, na którym
operator zainstalował pakiet `kcdmp-companion-kt_vitals-2.0.0.zip` i włączył `kt_grant`.

**Co już sprawdzono automatycznie i na prawdziwym procesie serwera** (lokalny KcdMp.Server 0.52.0,
bez gracza):
- obecność API;
- zgodność 5604/5604 GUID-ów z katalogiem serwera;
- odmowy `not_linked` i 413;
- instalacja z pakietu.

Nie sprawdzono serwera 0.54.0 ani faktycznego nadania przedmiotu.

## Przygotowanie (operator)

1. Instalacja według `README.md` z pakietu. W `KtVitalsInit` ustaw na czas testu
   `grant = { enabled = true, who = "everyone", max_amount = 50, per_minute = 10 }` albo `who = "admins"`
   i nadaj sobie admina.
2. Log serwera:
   - **musi** zawierać `[kt_grant] 1.0.0: grants ON for everyone, max 50 per request`;
   - **musi** zawierać `[kt_vitals] listening on TCP 0.0.0.0:<port>`;
   - **nie może** zawierać `server_api_missing`. Jeśli zawiera, zapisz pełną linię: to dowód
     niezgodności API serwera 0.54.
3. Serwer ma katalog przedmiotów (eksport tabel): w logu startu `item catalogue: N item classes`.

## Przygotowanie (gracz)

1. `%LOCALAPPDATA%\KCD2Trainer-V2\mp.ini`: `companion_port = <port>`.
2. Uruchom trener i wejdź na serwer. W `trainer.log` powinny pojawić się:
   - `session: multiplayer (KCD:MP) ...`;
   - `grant: item grants via the kt_grant companion are configured ...`.
3. INSERT, potem panel „Multiplayer (KCD:MP)”: skopiuj `/kt_link KOD` i wklej w czat. Serwer
   odpowiada `[kt_vitals] linked: ...`.

## Przypadki testowe

Wszystkie wykonuje się w Item Browser, w sekcji „Add to inventory” w szczegółach przedmiotu.
W każdym przypadku zanotuj komunikat panelu i porównaj go z ekwipunkiem w grze.

| # | Krok | Oczekiwany wynik |
|---|---|---|
| 1 | Po linku kliknij „Refresh server rules” | `Server allows: every player, up to 50 per request, quality, condition` |
| 2 | Wybierz jabłko (Food), ilość 1, „Add to inventory” → „Add” | zielony `Added 1x <nazwa> to <Twoja postać> - confirmed by the server's inventory records (a -> a+1)`; w grze +1 jabłko; czat `[kt] added 1x ...`; log serwera `[kt_grant] <postać> (pid N) <- 1x apple ...` |
| 3 | Miecz, ilość 3, jakość III, stan 80% | `Added 3x ...`; w ekwipunku 3 sztuki jakości III i stanu około 80% |
| 4 | **Zgodność definicji:** porównaj ID z panelu z przedmiotem w grze (nazwa, ikona) | ten sam przedmiot; panel bez ostrzeżenia `WARNING: ... different from the selected definition` |
| 5 | Ilość 51 | przycisk/okno: `amount must be 1..50 (this server's limit)`; nic nie wysłano |
| 6 | Przedmiot z modów serwera (źródło `mod`) | `Added ...` albo `Refused: this server's item catalogue does not know ... [unknown_item]` (zależy od eksportu serwera); bez crasha |
| 7 | Przedmiot `dev` (włącz „Include developer/test tables”) | jak w punkcie 6: wynik albo dokładny powód |
| 8 | Dwa szybkie kliknięcia „Add” | drugie: `a grant is still in progress` albo `please wait a moment`; w ekwipunku tylko jedno nadanie |
| 9 | 11 nadań w minutę (`per_minute = 10`) | 11.: `Refused: server limit: 10 grants / ... [quota]` |
| 10 | Rozłączenie: wyjdź z serwera w trakcie „Sending…” albo zablokuj port companiona na kilka sekund | `No answer yet (attempt n of 6) - re-sending the SAME request...`, potem `Added ...` z adnotacją `(Answer to a repeated request: given once.)` albo `No reliable answer ... check your inventory` |
| 11 | Ponowne połączenie bez `/kt_link` | `Refused: not linked - type the /kt_link command ...`; po `/kt_link` działa dalej |
| 12 | Operator: `enabled = false` i `/reload` | panel: `Refused by the server: the server operator has not enabled item grants [grant_disabled]`; przycisk nieaktywny |
| 13 | Operator: `who = "admins"`, gracz bez admina | `Refused by the server: only server admins may add items here [not_admin]` |
| 14 | Brak `companion_port` w `mp.ini` | sekcja: `Unavailable - companion not configured: set companion_port ...` |
| 15 | Postać w trakcie ładowania lub respawnu | `Refused: your character is not in the world right now [not_in_world]` |

## Runda 2: Item Giver i test akceptacyjny Jaspis ×5

Pakiet: `kcdmp-companion-kt_vitals-2.1.0.zip`. Instalacja i ustawienia: `README.md` z pakietu. W logu
serwera: `[kt_grant] 1.1.0: grants ON ...`.

| # | Krok | Oczekiwany wynik |
|---|---|---|
| J1 | Zanotuj liczbę Jaspisu w ekwipunku i ciężar postaci | punkt wyjścia |
| J2 | Item Browser: „Jaspis” → „Open in Item Giver” | ID `e0db7ff2-cde0-455f-9af8-ce4f39055196`, waga 0,55 |
| J3 | Amount 5, Health 100, „Add to Inventory” → „Add” | `Added 5x Jasper ... (a -> a+5); weight +5 x 0.55 = 2.75` |
| J4 | Sprawdź ekwipunek w grze | Jaspis +5, stan 100%, ciężar +2,75 |
| R1 | „Repeat Last Grant” → ostrzeżenie → „Add again” | kolejne +5 |
| M1 | Zaznacz 3 przedmioty, „Add Multiple (3 checked)” → „Add all” | 3 wyniki po kolei i `Batch: 3 granted, ...` |
| L1 | `/kt_unlink`, potem „Add to Inventory” | `Refused: not linked ...`; po `/kt_link` działa |
| T1 | `link_ttl_minutes = 1`, `/reload`, `/kt_link`, odczekaj 2 min | `Refused: the link expired ...` |
| C1 | Zatrzymany serwer companiona (port zamknięty) | `Not delivered: ... nothing was added` |

## PASS / FAIL

**PASS:**
- przypadki 2–4 dają przedmiot zgodny z wybraną definicją, w wybranej ilości, jakości i stanie;
- każda odmowa ma dokładny powód;
- żaden przypadek nie daje przedmiotu dwa razy;
- nie ma crasha.

**FAIL:**
- przedmiot inny niż wybrany, zła ilość albo podwójne nadanie;
- komunikat „Added” bez przedmiotu w grze (zapisz linię `[kt_grant]` z logu serwera). Komunikat
  „NOT confirmed” bez przedmiotu jest poprawnym, uczciwym wynikiem, a nie FAIL;
- `server_api_missing` na 0.54;
- crash.

## Logi do raportu

- `trainer.log`: linie `grant:` i `mp:`.
- Log serwera: linie `[kt_grant]` i `[kt_vitals]`.

Bez adresu serwera i bez nicków innych graczy.
