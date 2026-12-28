# KCD2Trainer-V2 — test w prawdziwej grze: KCD:MP 0.54.0 (protocol 138) przez `KcdMp_launcher.exe`

Cel: klient i serwer **0.54.0, protokół 138**. **Potwierdzone w grze 2026-12-25 17:12 (`trainer.log`, zdalny
serwer bez companiona): kroki 3 i 4 oraz `mp: session ok` z kroku 6. Kroki 7 i 8 — nie: na tym serwerze companion nie odpowiada
(12002); potrzebny jest własny serwer z pakietu testowego.** Test z graczem
wirtualnym na serwerze 0.54.0 (`live_companion.sh`, `prepare_054_test_package.sh`) dowodzi transportu i companiona, nie
klienta; tego dokumentu nie wolno uznać za zaliczony bez przeprowadzenia kroków 1–8 niżej. Stan na 2026-12-24
(iteracja 2 migracji; decyzje: `DECISIONS.md` D15, D16).

## 0. Stan wyjściowy (sprawdzone 2026-12-24)

| Element | Stan | Jak sprawdzić |
|---|---|---|
| Zainstalowany klient | **0.54.0** (`FileVersion` `KcdMp_client.dll`, zmieniony 2026-12-24 16:58 przez samoaktualizację launchera) | `(Get-Item C:\Users\lukib\Desktop\KCD2MULTIPLAYER\KcdMp_client.dll).VersionInfo.FileVersion` |
| `client.log` | od 2026-12-25 z sesji **0.54.0** (`protocol v138`) | pierwsza linia: `KcdMp_client 0.54.0 loaded into pid …` i `protocol v138` |
| Serwer | `KcdMp.Server 0.54.0 (protocol 138)` z `C:\Users\lukib\Downloads\kcdmp-server-054\srv\windows` (zip `0d8dc558…`) | konsola serwera, pierwsza linia |
| Companion | `kt_vitals` 2.4.2, `kt_grant` 1.3.0, gamemode `kt_freeroam.lua` (stock `freeroam` + 4 wywołania companiona) | log serwera, niżej |
| BSP z V2 | crash `bspkcd2.dll+0x16438d` (znany) | **testuj bez BSP**, inaczej crash nic nie mówi o V2 |
| Anty-cheat klienta (0.53.0: „snow … reported by the anti-cheat as edited game memory”) | zachowanie wobec wstrzykniętej DLL trenera **nieznane** | krok 5; zapisz wszystko, co launcher/klient powie; nie omijaj niczego |

## 1. Pakiet testowy (budowa i kontrola bez gry)

```sh
export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH
./scripts/test.sh --build-dir build-054 --no-smoke        # lub bez --no-smoke, gdy nie działa gra ani launcher
./scripts/prepare_054_test_package.sh build-054 \
    /c/Users/lukib/Downloads/kcdmp-server-054/srv/windows \
    --tables "C:\XboxGames\Kingdom Come- Deliverance II\Content"
```

Skrypt: kopiuje trenera (`KCD2Trainer-V2.exe`, `.dll`, `-ItemGiver.exe`) i serwer 0.54.0 do `build-054/pkg-054/`,
dodaje `kt_freeroam.lua`, `kt_vitals.lua`, `kt_grant.lua`, `kt_settings.lua` (dostarczane ustawienia: `enabled = true`,
`who = "everyone"`, `allow_address_link = true`; jedyna zmiana: `bind = "127.0.0.1"`), zapisuje `server.toml`
(`[master] url = ""` — serwer nigdzie się nie ogłasza, port gry `127.0.0.1:7777`, companion `127.0.0.1:27880`,
`level = "klaster"`, `[client] scripts = "gamemodes/freeroam/client"`), eksportuje katalog przedmiotów własnym
`tools/KcdMp.ExportTables.exe` z Twojej kopii gry (tylko odczyt; bez `--tables` pakiet przyjmuje przedmioty niezweryfikowane)
i **uruchamia kopię serwera na innych portach**, sprawdzając: wersję 0.54.0, protokół 138, tryb `freeroam`, linie
`[kt_vitals] listening` / `[kt_grant] … grants ON for everyone`, odpowiedź `/kt/v1/capabilities`, brak błędów Lua.
Oczekiwany koniec: `headless check: OK`. Sumy kontrolne: `build-054/pkg-054/SHA256SUMS.txt`.

## 2. Przygotowanie (raz)

1. W launcherze (Options): wpisz nick (np. `BonifacyBrown`), **nie** będziesz adminem — stock `freeroam` awansuje tylko nazwy z
   zmiennej środowiskowej `KCDMP_ADMINS` serwera, a w pakiecie jej nie ma (nie ustawiaj jej w oknie, z którego
   startujesz serwer). Wyłącz BSP/inne mody ładowane razem z V2.
2. Skopiuj `build-054/pkg-054/trainer/*` w stałe miejsce (np. `C:\KCD2Trainer-V2-054\`). Loader szuka `KCD2Trainer-V2.dll`
   obok siebie.
3. Zamknij grę i serwery, które nie są testem. Logi sprzed testu: zachowaj `%LOCALAPPDATA%\KcdMp\client.log` jako
   `client.pre054.log`, żeby sesja 0.54.0 była odróżnialna.

## 3. Procedura (każdy krok ma dowód w logu)

| Krok | Czynność | Dowód / czego szukać |
|---|---|---|
| 1 | `build-054\pkg-054\server\start-server.cmd` (Zapora Windows może zapytać o dostęp: tylko sieć prywatna / odmów — testujesz na tej maszynie) | konsola: `KcdMp.Server 0.54.0 (protocol 138) starting`, `[kt_grant] 1.3.0: grants ON for everyone`, `[kt_vitals] listening on TCP 127.0.0.1:27880`, `freeroam on klaster` |
| 2 | `KcdMp_launcher.exe` → **Direct connect** → `127.0.0.1:7777` → Connect (pierwsze ładowanie dłuższe) | serwer: `<nick> connected`, `client.log`: `KcdMp_client 0.54.0`, `protocol v138`, `-KcdMp_connect 127.0.0.1:7777` w `cmdline:` |
| 3 | Gdy postać stoi w świecie: **nic nie wpisuj na czacie**; uruchom `KCD2Trainer-V2.exe` | `%LOCALAPPDATA%\KCD2Trainer-V2\logs\loader.log` i `trainer.log`: injekcja, `-> Active` |
| 4 | `trainer.log` — linia sesji | `session: multiplayer (KCD:MP) (KcdMp_client.dll loaded: yes, version 0.54.0, protocol 138, -KcdMp_connect address: present)` |
| 5 | Anty-cheat/launcher: czy po wstrzyknięciu gra działa, nie wyrzuca, nie raportuje „edited game memory”? | `client.log` po wstrzyknięciu (szukaj `anti-cheat`, `memory`, `disconnect`, `kick`), konsola serwera; **zapisz dosłownie** |
| 6 | INSERT → karta **Multiplayer** | „Klient KCD:MP: 0.54.0 (protokół 138)”, „Wersja serwera: 0.54.0 (protokół 138)”, brak żółtej uwagi o różnicy protokołów; `mp: session ok` w `trainer.log` |
| 7 | „Twoja postać” | Działa: zdrowie/stamina z serwera (powiązanie po adresie IP `127.0.0.1`, jedyny gracz z adresu) |
| 7a | **Interfejs bez żółtych bloków (UI-1)**: przejrzyj strony Obrażenia, Przetrwanie, ESP, Świat, Przedmioty (zakładka „Mój ekwipunek”), Multiplayer | Niedostępne funkcje są wyszarzone i mają jedno słowo „niedostępne”; **żadnego** żółtego bloku „companion nie odpowiada…”, „to sesja KCD:MP…”, „ESP i znaczniki łupów niedostępne…”, „Przedmioty można dodać tylko…”, „KCD:MP nie udostępnia zmiany pola widzenia…”. Celownik na stronie ESP działa. Stan zgadza się z rzeczywistością (np. „Dodawanie przedmiotów: działa” tylko, gdy krok 8 się udaje) |
| 7b | Strona **Status** → „Diagnostyka: dlaczego coś jest niedostępne” | Każdy powód raz (np. jedna linia „Obrażenia, Przetrwanie, Postęp, Rzemiosło, Świat: to sesja KCD:MP – postać i świat prowadzi serwer…”, jedna „ESP: w sesji KCD:MP ESP jest wyłączone…”, jedna „Pole widzenia kamery: KCD:MP nie udostępnia…”); te same powody w `trainer.log` (`session: player, world and ESP functions unavailable - …`) |
| 8 | **Dodawanie przedmiotu (priorytet użytkownika, D14)**: „Przedmioty” → „Jaspis” → ilość 5 → „Add to Inventory” | trener: „Dodano 5× … – postać `<nick>` – potwierdzone w rejestrze ekwipunku serwera (a → a+5)”; czat `[kt] added 5x Jasper`; serwer: `[kt_grant] <nick> (pid N) <- 5x bsmt_jaspis … confirmed=true`; **w grze** 5 sztuk w ekwipunku, także po ponownym wejściu na serwer |

Kryterium sukcesu użytkownika: zwykły gracz (bez admina, bez `/kt_link`) dodaje przedmiot do **swojej** postaci w sesji
0.54.0, a przedmiot jest w ekwipunku w grze. Jeśli któryś krok się nie powiedzie — zapisz numer kroku i dokładny tekst
powodu ze strony Status → Diagnostyka (`no_player_at_address` = format `GetPlayerIP` prawdziwego gracza inny niż adres TCP, `KNOWN_ISSUES.md`;
`ambiguous_address`; `unknown_item`; `12002` = brak companiona) i dołącz fragmenty `trainer.log`, `client.log`, konsoli serwera.

## 4. Testy dodatkowe

| # | Co sprawdzić | Bez klienta (zrobione) | W grze |
|---|---|---|---|
| A | Loader + overlay przy normalnym starcie | atrapa D3D12, prawdziwa DLL (smoke) | `-> Active`, menu widoczne, sterowanie wraca po zamknięciu |
| B | Wstrzyknięcie do działającej gry | atrapa | `adopting a swap chain created before the hooks`, `-> Active`; przy `Error` gra opakowuje swap chain |
| C | KCD:MP załadowany po trainerze | atrapa z pustym `KcdMp_client.dll` | `session: switched to multiplayer`, `mp: worker started` |
| D | Kontrola tożsamości: drugi klient z tego samego IP | test jednostkowy + Lua | `ambiguous_address`, nic nie zostaje nadane |
| E | Nadanie niezapisane przez serwer | gracz wirtualny (0.54.0) | „NIE potwierdzono” |
| F | Rozłączenie / restart serwera / ponowne wejście | nie | brak crasha, status wraca bez restartu gry |
| G | 30 minut gry, kilka otwarć menu | nie | brak crasha z `KCD2Trainer-V2.dll` na stosie |
| H | Funkcje „wymaga testu w grze” z `FEATURE_MATRIX.md` | jednostkowe / Lua | SP i MP osobno, zgodnie z opisem funkcji |
| I | Dodawanie przedmiotów na serwerze **bez** `kt_grant` (D18): uruchom serwer bez `kt_vitals.lua` w trybie gry (albo z `grant.enabled = false`) | test jednostkowy `grant_on_a_server_without_the_companion_names_the_operator_as_the_only_way` | Przycisk „Add to Inventory” nieaktywny, obok „niedostępne” (UI-1: bez bloku z powodem); na stronie Status → Diagnostyka powód z portem TCP w jednej linii i zdanie „Przedmioty można dodać tylko na serwerze, na którym operator zainstalował i włączył companion kt_vitals z modułem kt_grant…” w drugiej (albo „serwer: …” przy `grant_disabled`); nic nie trafia do ekwipunku |
| J | **Diagnostyka sieci (ITEM-NET-1)**: po wpisaniu adresu companiona i odczekaniu kilku cykli odpytywania | test jednostkowy `tests/native/test_net_diagnostics.cpp` | `trainer.log`: linia `net: diagnostics - N calls, … ok, … http-error, … no-answer, last … ms` (najwyżej raz na 60 s) i pod nią jedna wymiana `net: GET/POST 127.0.0.1:<port><ścieżka> -> HTTP <status> (… B), … ms`. Przy niedostępnym companionie: `no-answer` rośnie i `last-err <numer WinHTTP>` (np. 12029 brak połączenia, 12002 timeout); przy nieudanym „Add to Inventory” linia nadania kończy się `(err <numer>)`. Żadnej nowej aktywności sieciowej poza tym, co trener i tak wysyła |

## 5. Co robi pętla, a czego nie (granica zakresu)

- Pętla **nie klika** w launcherze, **nie uruchamia** gry ani `KcdMp_launcher.exe` i niczego do nich nie wstrzykuje; kopię
  serwera 0.54.0 uruchamia tylko do kontroli bez klienta i zatrzymuje wyłącznie własny proces.
- Dotychczas dowiedzione bez klienta: serwer 0.54.0 + companion + stock `freeroam` ładują się razem
  (`prepare_054_test_package.sh`), gracz-atrapa pod `127.0.0.1` dostaje przedmiot z potwierdzeniem `0 → 3`
  (`live_companion.sh build-054 <serwer> address|code`; prawdziwy jest proces serwera 0.54.0, jego Lua i gniazda, a
  gracz i jego ekwipunek to atrapy z `tests/integration/live_gamemode.lua` — to dowód transportu i logiki companiona,
  nie prawdziwych `GetPlayerIP`/`GivePlayerItem`/`GetPlayerInventory`), trener czyta wersję klienta i protokół
  (testy jednostkowe).
- Nie dowiedzione: zachowanie klienta 0.54.0 i jego anty-cheatu wobec wstrzykniętej DLL; format `GetPlayerIP` prawdziwego
  gracza (udokumentowany jako `"a.b.c.d"`, ale nie sprawdzony); działanie prawdziwych `GivePlayerItem`/`GetPlayerInventory`
  na graczu; czy swap chain gry jest opakowany; czy przedmiot z rekordów serwera pojawia się w ekwipunku w grze.

## 6. Jak odtworzyć sprawdzenia bez gry

```sh
./scripts/test.sh --build-dir build-054 [--no-smoke]                    # testy + smoke prawdziwej DLL (smoke tylko, gdy nie działa gra ani launcher)
./scripts/live_companion.sh build-054 <serwer 0.54.0> address           # prawdziwy serwer, gracz wirtualny po adresie IP, zwykły gracz (D14)
./scripts/live_companion.sh build-054 <serwer 0.54.0> code              # ścieżka zgodności starszych trenerów (/kt_link)
./scripts/live_companion.sh build-054 <serwer 0.54.0> shipped build-054/pkg-054/server/data/combat/items.json   # dostarczany kt_settings.lua + katalog gry (po prepare_054_test_package.sh --tables)
./scripts/prepare_054_test_package.sh build-054 <serwer 0.54.0> [--tables <gra>]   # pakiet testowy + kontrola serwera
```

Poprzednia procedura (0.52.0/128, gałąź `ralph/kcd2trainer-v2`, `git show dd1fb00:docs/MP_REAL_TEST_REPORT.md`) została
zastąpiona; testy 0.52.0 pozostają w repozytorium jako regresja.

## 7. SPFIX-1 — trzy poprawki do sprawdzenia w grze (Single Player, build-054)

Dotyczy zadania 74 (naprawa usterek z sesji 2026-12-27 04:00–04:49). To test w **grze podstawowej** (Single Player),
nie w KCD:MP: uruchom `KingdomCome.exe`, wczytaj zapis, wstrzyknij trenera (`build-054/KCD2Trainer-V2.exe`), INSERT.
Dowody: `%LOCALAPPDATA%\KCD2Trainer-V2\logs\trainer.log` i okno „Historia operacji”.

1. **Przedmioty z modów serwera (Przedmioty → dodawanie).**
   - Oczekiwane w katalogu: poza sesją KCD:MP lista domyślnie pokazuje tylko klasy z `Tables.pak`; po wybraniu
     „Więcej filtrów” → „Źródło: mody” pojawiają się klasy z `servermods`.
   - Dodaj przedmiot z Tables.pak (np. grosze/jedzenie) → w logu `grant(sp): granted … after>before`, w ekwipunku rośnie.
   - Przełącz „Źródło: mody”, zaznacz kilka klas tylko-modowych, „Dodaj zaznaczone” → każda od razu
     `grant(sp): refused [unknown_mod_item] … – pochodzi z moda serwera (…)`, **bez** ~3 s pauzy i bez „granted”.
     Seria np. 50 takich pozycji kończy się w kilka sekund, nie w kilka minut.
2. **Poziomy atrybutów (Postęp/Gracz → Ustaw atrybut; „Podnieś wszystko”).**
   - „Ustaw atrybut: Siła 30” i „Zwinność 30”: oczekiwane `action(sp): set_stat - done: strength: … → 30`
     (nazwa atrybutu i przed→po w logu). Jeśli postać ma karę do poziomu i gra nie udostępnia odczytu bazy —
     wynik `sent` z informacją, że gra przyjęła polecenie, a poziom efektywny jest obniżony. **Nie** powinno być
     `failed: poziom się nie zmienił`, gdy atrybut faktycznie podniesiono.
   - „Podnieś wszystko do 30”: oczekiwane `done: podniesiono: N` albo `sent: podniesiono: N, bez zmiany: M` —
     **nie** `failed` z powodu jednego atrybutu z karą.
   - Kontrola: po wyjściu z ekranu postaci atrybuty w grze są na 30 (lub tyle, na ile pozwala stan postaci).
3. **Odblokuj wszystkie zdolności (Postęp → przełącznik).**
   - Włącz przełącznik. Oczekiwane: **brak** `player: progress.unlock_abilities wyłączono: gra nie przyjęła zmiany`
     (dawniej 4/4). Sprawdź w drzewku zdolności/perków, czy punkty/zdolności są odblokowane po wydaniu komendy
     `wh_rpg_unlockAll 1`. Jeśli mimo to nic się nie odblokowuje, zanotuj — wtedy funkcja idzie do Unavailable z tym
     dowodem (`KNOWN_ISSUES.md` SPFIX-1), bez dalszych prób omijania.
4. **Odblokuj wszystkie atuty (Postęp → Umiejętności → przycisk „Odblokuj”, zadanie 102).** Funkcja czyta tabelę
   perków z samej gry przez globala `Database` (`LoadTable('perk')`), więc trener nie podaje żadnych GUID-ów.
   - Kliknij „Odblokuj”. Oczekiwane w logu: `action(sp): unlock_all_perks - done: odblokowano atutów: N (już miało: M)`
     (albo `done: wszystkie atuty już odblokowane`, jeśli postać ma już wszystkie). Sprawdź w drzewku atutów/perków, czy
     nowe atuty są faktycznie przyznane.
   - Jeśli log mówi `fail: gra nie udostępnia bazy perków (Database.…)` albo `fail: tabela perków gry jest pusta lub
     niedostępna`, zanotuj dokładny tekst — to znak, że KCD2 0.54.0 nie wystawia globala `Database`/`HasPerk`/`AddPerk`
     tak jak runtime V1; wtedy funkcja idzie do Unavailable z tym dowodem, bez prób omijania.

Żaden z tych wyników nie był jeszcze potwierdzony w grze 0.54.0 (NEEDS HUMAN TEST).

## 8. ESP-1 — ciągłe renderowanie ESP przez całą sesję (Single Player, build-054)

Dotyczy zadania 88. Test w **grze podstawowej** (Single Player; w KCD:MP ESP jest wyłączone, D7): uruchom
`KingdomCome.exe`, wczytaj zapis, wstrzyknij trenera (`build-054/KCD2Trainer-V2.exe`). Dowody: obraz w grze oraz
`%LOCALAPPDATA%\KCD2Trainer-V2\logs\trainer.log`.

1. **ESP działa przy zamkniętym menu i na dowolnej stronie.**
   - INSERT → strona „ESP postaci": włącz ESP postaci i/lub „Łupy i obiekty". Ramki/znaczniki pojawiają się na obrazie.
   - Zamknij menu (INSERT). **Oczekiwane:** znaczniki ESP i linia statusu ESP u góry rysują się dalej i odświeżają
     (podążają za postaciami), mimo zamkniętego menu.
   - Otwórz menu i przejdź na inną stronę (np. Przedmioty, Status). ESP dalej rysuje w tle — nie znika po zmianie strony.
2. **ESP widoczne przez 10 minut ciągłej gry przy zamkniętym menu.**
   - Z włączonym ESP i zamkniętym menu graj ~10 min (chodzenie, walka, wchodzenie do budynków). **Oczekiwane:** ESP ani razu
     nie gaśnie na stałe; pojedyncze zniknięcie na chwilę przy przejściach jest dopuszczalne, ale ma wracać samo.
   - **Oczekiwane w logu:** brak linii o trwałym wyłączeniu rysowania; dopuszczalne pojedyncze
     `esp: the game does not answer the scan … - next try in 5 s` z samoczynnym powrotem.
3. **Odzyskiwanie po wczytaniu zapisu i po zmianie poziomu/lokacji — bez ręcznego przełączania.**
   - Przy włączonym ESP wczytaj inny zapis (albo przejdź przez ładowanie lokacji). **Oczekiwane:** ESP znika na czas
     ładowania (brak postaci) i **wraca samo** po wczytaniu, bez wyłączania i włączania funkcji ręcznie.
4. **Błąd jednej strony nie gasi ESP (granica błędu per strona, D26).**
   - Trudne do wywołania ręcznie bez usterki; kryterium: gdyby któraś strona menu rzuciła wyjątek, w `trainer.log` pojawia
     się `menu: page "<id>" threw - disabled for this session: …`, ta jedna strona pokazuje „Ta strona napotkała błąd i jest
     wyłączona do restartu gry", a ESP, celownik i pozostałe strony działają dalej (menu się nie wyłącza w całości).

Żaden z tych wyników nie był jeszcze potwierdzony w grze 0.54.0 (NEEDS HUMAN TEST).

## 9. FIX-INPUT-FOCUS — stabilne menu INSERT przy utracie i odzyskaniu aktywacji okna (build-054)

Dotyczy zadania 101. Test działa w grze podstawowej (Single Player) i w sesji KCD:MP 0.54.0 — mechanizm wejścia jest
wspólny. Uruchom grę/launcher, wstrzyknij trenera (`build-054/KCD2Trainer-V2.exe`). Dowody: zachowanie kamery w grze oraz
`%LOCALAPPDATA%\KCD2Trainer-V2\logs\trainer.log`. **Uwaga:** test ma sens w trybie okienkowym lub pełnoekranowym
bez wyłączności (borderless) — w trybie DXGI exclusive fullscreen trener celowo **nie** kradnie aktywacji (ryzyko zmiany
trybu/utraty urządzenia), więc Alt+Tab tam zachowa się jak dotąd (log: `skipping the foreground steal …`).

1. **Podstawowe przełączanie INSERT (regresja Stage 2A — ma dalej działać).**
   - INSERT otwiera menu, kursor dostępny, kamera nie reaguje na mysz. Ponowny INSERT (lub ESC) zamyka menu, sterowanie
     wraca natychmiast. W logu po zamknięciu: `win32_input: menu session ended - raw mouse: …`.
2. **Alt+Tab z otwartym menu i powrót do gry — kamera dalej zablokowana.**
   - Otwórz menu (INSERT). Alt+Tab do innej aplikacji, potem Alt+Tab z powrotem do gry, **nie zamykając menu**.
   - **Oczekiwane:** menu dalej widoczne, a kamera **nadal** nie reaguje na ruch myszy (przed tą poprawką zaczynała się
     obracać). W `trainer.log`: `win32_input: game regained foreground while the menu is open - re-asserting the steal …
     foreground is now the focus-trap window as expected`.
3. **Przywrócenie gry z paska zadań kliknięciem w ikonę przy otwartym menu.**
   - Przy otwartym menu zminimalizuj inną drogą (np. klawisz Windows), kliknij ikonę gry na pasku zadań, by ją przywrócić.
   - **Oczekiwane:** jak w kroku 2 — menu widoczne, kamera zablokowana, w logu linia „re-asserting the steal” (to też
     `WM_ACTIVATEAPP`). Kliknięcie **wprost w obraz gry** (nie w ikonę) przy otwartym menu celowo nie reaktywuje gry (D5).
4. **Brak pętli / brak zawieszenia.**
   - Powtórz Alt+Tab tam i z powrotem kilka razy z otwartym menu. **Oczekiwane:** za każdym razem jedna linia
     „re-asserting the steal”, brak zalewu logu, menu dalej sterowalne, zamknięcie INSERT/ESC działa normalnie.

Żaden z tych wyników nie był jeszcze potwierdzony w grze 0.54.0 (NEEDS HUMAN TEST).

## 10. OVERLAY-1 — regulacja celownika: pozycja i grubość (build-054)

Dotyczy zadania 103. Celownik jest `ClientLocal` — rysowany lokalnie przez overlay trenera (ImGui, bez serwera,
companiona ani pamięci gry), więc test działa tak samo w Single Player i w sesji KCD:MP 0.54.0. Uruchom grę/launcher
(`KcdMp_launcher.exe`), wstrzyknij trenera (`build-054/KCD2Trainer-V2.exe`). Dowód: wygląd na ekranie; opcje znajdują
się na stronie **ESP → karta „Celownik”** (menu INSERT).

1. **Włączenie i domyślne położenie.** Włącz „Celownik”. Krzyżyk pojawia się dokładnie na środku ekranu, grubość linii
   jak dawniej (2 px). Zmiana „Styl” (Krzyżyk/Kropka/Okrąg), „Rozmiar” i „Kolor” działa jak wcześniej (regresja).
2. **Grubość (`cross.thickness`).** Zwiększ „Grubość” do 8 — linie krzyża / obrys okręgu wyraźnie grubsze; zmniejsz do 1
   — cienkie. Styl „Kropka” ignoruje grubość (to wypełnione koło), co jest zamierzone.
3. **Pozycja (`cross.offset_x` / `cross.offset_y`).** Ustaw „Przesunięcie w poziomie” i „…w pionie” na wartości dodatnie
   i ujemne — celownik przesuwa się względem środka ekranu o zadaną liczbę pikseli (w prawo/w lewo, w dół/w górę). Zakres
   ±400 px; wartości spoza zakresu są przycinane.
4. **Trwałość.** Ustaw niestandardowe wartości, zamknij i otwórz menu ponownie (lub zrestartuj grę) — wartości się
   zachowują (profil w `%LOCALAPPDATA%\KCD2Trainer-V2`).

Wygląd w grze 0.54.0 nie był jeszcze potwierdzony (NEEDS HUMAN TEST).
