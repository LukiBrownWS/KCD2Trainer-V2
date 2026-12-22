# Test manualny — Stage 3: Item Browser

Status: **procedura, jeszcze NIE uruchomiona w grze.** Logika danych jest przetestowana
automatycznie, także na prawdziwych plikach gry na tym komputerze. Okno ImGui, czcionka, kopiowanie
do schowka i eksport z gry wymagają testu użytkownika.

Działa tak samo w Single Player i w sesji KCD:MP: dane pochodzą z plików na dysku, bez attach
silnika.

## Kroki

1. Uruchom `build\KCD2Trainer-V2.exe`, potem grę (SP albo KCD:MP).
2. `trainer.log` (`%LOCALAPPDATA%\KCD2Trainer-V2\logs\`), kilka sekund po `attaching`:
   - `ui_font: Segoe UI loaded (Latin, Latin-1, Latin Extended-A)` — po pierwszym kadrze z menu;
   - `items: loading (Tables.pak, English_xml.pak, Polish_xml.pak, N KCD:MP server mod folder(s))`;
   - `items: 6541 items from 29 table files (1045 from 13 server mods, 108 overriding base items); K data note(s)`.

   Liczby dotyczą Twojej instalacji z 2026-12-22 i zmienią się, jeśli serwer zmieni mody.
3. W grze naciśnij INSERT i otwórz okno **„KCD2Trainer-V2 - Item Browser”**.
   - Linia statusu zgadza się z logiem.
   - „Data notes” wymienia nieczytelne paki i informacje o modach, jeśli są.
4. **Wyszukiwanie:**
   - `miecz` z językiem „Polski” pokazuje miecze;
   - `sword` z „English” daje ten sam zestaw;
   - wklejony GUID (np. z „Copy ID”) daje dokładnie jeden wynik, na pierwszym miejscu;
   - dwa słowa (`lniana tunika`) zwracają tylko rekordy zawierające oba.
5. **Kategorie i filtry:**
   - odznacz wszystko („None”), zaznacz tylko „Potions”: lista mikstur (np. „Saviour Schnapps” /
     „Sznaps Zbawiciela”);
   - „Food” i „Materials” działają analogicznie;
   - „Source: KCD:MP server mods” pokazuje tylko kolumnę `mod`/`mod*`;
   - „Include developer/test tables” dodaje rekordy `dev`;
   - „Include NPC tools” dodaje narzędzia NPC.
6. **Szczegóły:** kliknij przedmiot.
   - Prawa kolumna pokazuje nazwę, ID, kategorię, typ, źródło (np. `Tables.pak/Libs/Tables/item/item.xml`
     albo pak moda) oraz cenę i wagę.
   - Brakujące wartości są pomarańczowe: `(not in the item data)`.
   - Dla `mod*` widać „Overrides: the definition from Tables.pak”.
7. **Polskie litery:** nazwy z ą, ę, ł, ś, ż wyświetlają się poprawnie, bez znaków „?”.
8. **Schowek:** „Copy ID”, „Copy definition (XML)”, „Copy JSON”, a potem wklej do Notatnika.
   - XML: `<Kind Attr="..." ... />`.
   - JSON: obiekt z `id`, `category`, `attributes`.
9. **Eksport:** zaznacz kilka checkboxów albo „Select all results” po filtrze, potem „Export JSON”
   lub „Export XML”.
   - Komunikat: `exported N item(s) to %LOCALAPPDATA%\KCD2Trainer-V2\exports\items_RRRRMMDD_GGMMSS.json`.
   - Plik istnieje i otwiera się.
   - Log: `items: exported N item(s) ...`.
10. **Płynność:** przy pisaniu w polu wyszukiwania gra nie przycina się wyraźnie. Szukanie działa
    w pamięci; około 6,5 tys. rekordów.

## PASS / FAIL

**PASS:**
- linie logu z punktu 2;
- okno się otwiera;
- wyszukiwanie, filtry, szczegóły, schowek i eksport działają;
- polskie litery są widoczne;
- nie ma crasha, a overlay i INSERT/ESC działają jak w Stage 2A.

**FAIL:**
- `items: item browser unavailable - ...` (zapisz pełną linię);
- liczba przedmiotów wyraźnie inna bez zmiany modów;
- znaki „?” zamiast polskich liter;
- puste schowki lub brak pliku eksportu;
- przycinanie gry przy pisaniu;
- crash.
