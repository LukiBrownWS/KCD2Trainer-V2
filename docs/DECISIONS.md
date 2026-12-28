# DECISIONS.md — decyzje architektoniczne KCD2Trainer-V2 i ich uzasadnienie

Chronologicznie. Każdy wpis: decyzja → dlaczego → co by kosztowało, gdyby była zła.

## D1 — Hook D3D12/DXGI na realnym swap chainie gry, nie osobne okno nakładki

**Decyzja:** renderer ImGui rysuje bezpośrednio do backbuffera gry przez hook `IDXGISwapChain::Present`/`ResizeBuffers` + `CreateSwapChain(ForHwnd)` (`src/render/dx12_hook.*`, `dx12_renderer.*`).
**Dlaczego:** współdzielony kontekst D3D12 z grą, bez osobnego urządzenia/okna, spójna skala DPI/rozdzielczość bez dodatkowej logiki.
**Koszt błędnej decyzji:** V1 (osobne okno + własne urządzenie D3D11 + `UpdateLayeredWindow`) unika całej klasy problemów synchronizacji wątków Present/Window i nie ma ryzyka exclusive fullscreen przy kradzieży fokusu (patrz D5) — ale wymaga osobnego procesu kompozycji obrazu. Decyzja V2 podtrzymana mimo odkrytych kosztów (D5), bo cofnięcie się do architektury V1 oznaczałoby w praktyce przepisanie renderera od zera.

## D2 — WndProc subclass na oknie gry zamiast osobnego okna

**Decyzja:** `install_win32_input()` podpina własny WndProc na **tym samym** HWND co swap chain gry (`IDXGISwapChain::GetDesc().OutputWindow`).
**Dlaczego:** spójne z D1 — nie ma osobnego okna, które mogłoby przejąć wejście.
**Koszt:** to właśnie ten wybór uniemożliwił rozwiązanie problemu obracającej się kamery metodami stosowanymi do grudnia 2026 — patrz `KNOWN_ISSUES.md`, sekcja "Nieudane podejścia", i `V1_V2_COMPARISON.md`.

## D3 — Present-thread / window-thread separacja dla ImGui (Finding C2, przegląd całej gałęzi)

**Decyzja:** `subclass_wndproc()` (wątek okna) nigdy nie woła bezpośrednio żadnej funkcji ImGui. Zamiast tego kolejkuje surowe komunikaty (`InputMessageQueue`), a `drain_input_queue_for_imgui()` (wątek Present, tuż przed `NewFrame()`) je odtwarza.
**Dlaczego:** CryEngine/KCD2 prezentuje z dedykowanego wątku renderującego, różnego od wątku okna — bezpośrednie wywołania ImGui z obu wątków jednocześnie to realny, stale występujący wyścig (potwierdzone w pierwszym pełnym przeglądzie gałęzi, Critical C2).
**Koszt błędnej decyzji:** losowe uszkodzenia stanu ImGui / crashe w realnej grze, trudne do odtworzenia.

## D4 — Ograniczona (bounded) kolejka wejścia, nie nieograniczona

**Decyzja:** `InputMessageQueue::kCapacity = 256`, z koalescencją `WM_MOUSEMOVE`, ochroną komunikatów "krytycznych" (release/focus) przed wywłaszczeniem, i odrzucaniem przeterminowanych wpisów przy `drain()`.
**Dlaczego:** nieograniczona kolejka rosła w nieskończoność, gdy renderer przestawał odtwarzać (błąd, zminimalizowanie, powtarzające się nieudane reinicjalizacje) — zgłoszone przez użytkownika jako wymóg naprawy stabilności.
**Koszt błędnej decyzji:** nieograniczony wzrost pamięci + odtworzenie zaległego backlogu naraz po wznowieniu rysowania.

## D5 — Kradzież aktywacji okna (`SetForegroundWindow`) jako mechanizm przechwytywania wejścia, z zabezpieczeniem przed exclusive fullscreen

**Decyzja (2026-12-21, port z V1):** gdy menu się otwiera, trainer tworzy niewidoczne okno-pułapkę i wywołuje na nim `SetForegroundWindow`, odbierając aktywację oknu gry; `ClipCursor(nullptr)` zwalnia ewentualny clip kursora gry. Przy zamknięciu menu aktywacja wraca do okna gry. **Przed kradzieżą aktywacji sprawdzane jest, czy gra nie jest w trybie DXGI exclusive fullscreen** (`Dx12Renderer::is_exclusive_fullscreen()`) — jeśli tak, kradzież jest pomijana (log ostrzeżenia), a wejście jest nadal filtrowane wyłącznie na poziomie komunikatów (mechanizm z poprzednich rund, zachowany jako warstwa zapasowa).
**Dlaczego:** audyt V1 wykazał, że to WŁAŚNIE ten mechanizm, a nie klasyfikacja konkretnego komunikatu Win32, zatrzymuje kamerę w V1 — okno, które traci aktywację/fokus pierwszoplanowy, przestaje otrzymywać wejście od Windows niezależnie od tego, czy gra czyta je przez `WM_INPUT`, `WM_MOUSEMOVE` czy DirectInput. Każda wcześniejsza próba w V2 (raw input, legacy mouse — patrz `KNOWN_ISSUES.md`) działała na poziomie komunikatów na oknie, które nigdy nie traciło aktywacji, więc nie mogła zadziałać niezależnie od tego, który mechanizm gra faktycznie czyta.
**Koszt błędnej decyzji / ryzyko:** V1 nigdy nie hookuje realnego swap chaina gry, więc nie ma tego ryzyka. V2 je ma: odebranie aktywacji oknu w trybie exclusive fullscreen może wymusić zmianę trybu DXGI lub utratę urządzenia — regres poważniejszy niż sam problem kamery. Stąd obowiązkowe sprawdzenie `is_exclusive_fullscreen()` przed każdą próbą kradzieży, domyślnie zwracające "nie wiem → traktuj jako exclusive fullscreen → pomiń kradzież" w obu niepewnych przypadkach (brak zbindowanego swap chaina; `GetFullscreenState()` samo zawodzi) — pierwsza wersja miała to odwrócone (domyślnie "bezpiecznie kraść"), złapane dopiero przez niezależną recenzję.

**Konsekwencja wprost (dodana po finałowym audycie Stage 2A, 2026-12-22):** w trybie exclusive fullscreen kradzież aktywacji jest ZAWSZE pomijana, a fallback (filtrowanie na poziomie komunikatów) **z założenia NIE blokuje kamery** — `KNOWN_ISSUES.md` dokumentuje wprost, że wszystkie podejścia na poziomie komunikatów wypróbowane przed tym portem nie zatrzymały obrotu kamery. **Należy więc oczekiwać, że w exclusive fullscreen menu trenera nie zablokuje kamery** — to świadomy, udokumentowany kompromis (bezpieczeństwo DXGI > blokada kamery), nie błąd. Nieprzetestowane w prawdziwej grze.

**Status na 2026-12-22: zaimplementowane, zweryfikowane w 3 rundach recenzji + finałowym audycie całej gałęzi (patrz `WORKLOG.md`), POTWIERDZONE W PRAWDZIWEJ GRZE (Single Player, tryb okno/borderless)** — pierwsze pełne potwierdzenie działania w praktyce. **Nadal nieprzetestowane:** tryb exclusive fullscreen, zmiana rozdzielchości/trybu wyświetlania w trakcie sesji (patrz `PROJECT_STATE.md`, sekcja "Audyt finałowy"), Alt+Tab z otwartym menu. Doświadczenie z portu: okno-pułapka samo w sobie nie wystarczyło — V1 działa, bo jego okno z aktywacją JEST też oknem z własną pętlą komunikatów (ten sam wątek). V2 musiało dodać oknu-pułapce *własny, dedykowany wątek z prawdziwą pętlą komunikatów* (`CreateThread`, nie `std::thread` — moduł-globalny `std::thread` wciąż-joinable przy wyjściu z procesu woła `std::terminate()`, co zostało empirycznie odtworzone przez recenzenta), żeby klawiatura (w tym INSERT/ESC) w ogóle gdziekolwiek docierała po kradzieży fokusu. To koryguje wcześniejszą notatkę w `V1_V2_COMPARISON.md` sugerującą, że cała logika przejścia może żyć wyłącznie w `subclass_wndproc()` na wątku okna gry — nieprawda, gdy to okno traci aktywację.

## D6 — Odczyt stanu gracza przez most skryptowy Lua (`ExecuteBuffer`/`kt_out`), nie przez surowy offset pamięci

**Decyzja (2026-12-22, Stage 2B, pierwsza funkcja gameplay):** `player.state_panel` czyta
zdrowie/staminę przez `CScriptSystem::ExecuteBuffer` (wołanie fragmentu Lua w natywnej maszynie
Lua SAMEJ gry, nie osobny interpreter) + kanał zwrotny przez zarejestrowany cvar `kt_out`
(`GameEngine`, port warstwy silnikowej V1-owej klasy `Game`), zamiast szukać/zgadywać offset
struktury gracza w pamięci. Hook na `CharacterManager::Update` (slot vtable, `tick_hook.*` +
`tick_trampoline.S`, port TYLKO trybu vtable-slot z V1-owego `hook.cpp`) zapewnia, że to wołanie
zawsze dzieje się na realnym wątku głównym gry, nigdy z wątku Present/renderera.
**Dlaczego:** `src/engine/` (genv/RTTI/AOB) dziś nie zna żadnej struktury encji gracza — budowa i
weryfikacja takiej struktury od zera byłaby znacznie większym ryzykiem (błędny offset = realny
crash gry lub cichy, błędny odczyt) niż ponowne użycie tego samego mostka Lua, który V1 już ma w
produkcyjnym (choć nigdy niepotwierdzonym w realnej grze) kodzie, i który ma częściowe,
niezależne od V1 potwierdzenie zewnętrzne (`soul:SetState` — publiczna strona kodów do konsoli
KCD2; `soul:GetState`, ścieżka odczytu, NIE ma takiego potwierdzenia — traktowana jako hipoteza,
nie fakt, patrz `PROJECT_STATE.md` sekcja "Stage 2B").
**Koszt błędnej decyzji / ryzyko:** każde wywołanie `ExecuteBuffer` zależy od tego, że gra jest w
aktywnej sesji z realnym obiektem `player` — stąd kod Lua musi sam się bronić (`pcall`, sprawdzenie
typu) zamiast zakładać sukces; błąd tutaj objawia się jako "Unavailable" (bezpieczne), nie jako
wymyślona liczba. **Reguła architektoniczna wymuszona przez tę decyzję:** żaden dostęp do
silnika/skryptów nie może dziać się wewnątrz callbacku rysującego ImGui (`draw_player_state_panel()`
przyjmuje już gotową wartość `PlayerState`) — inaczej dostęp do pamięci/Lua trafiłby na wątek
Present, nie na wątek główny gry, gdzie jedynie V1 (i teraz V2) uznaje taki dostęp za bezpieczny.
**Status na 2026-12-22: zaimplementowane, 184/184 testów, 0 razy potwierdzone w prawdziwej grze.**
Niezależna recenzja (2026-12-22) znalazła i spowodowała naprawę brakującego mechanizmu
`begin_shutdown()`/`wait_for_quiescence()` w `tick_hook.cpp` (ten sam wzorzec, który `dx12_hook.cpp`
już miał dla identycznego zagrożenia) — patrz `WORKLOG.md` po pełny opis rundy recenzji.

## D7 — Multiplayer (KCD:MP) jako osobna warstwa danych po stronie serwera, nie most Lua klienta (Stage 2B MP, 2026-12-22)

**Decyzja:**
- W sesji KCD:MP trener **nie używa** mostka Lua klienta z D6 (`ExecuteBuffer` + `kt_out`) ani hooka
  `CharacterManager::Update`.
- Dane MP pochodzą wyłącznie z dwóch źródeł autoryzowanych po stronie serwera:
  1. **`mp.session_info`**: udokumentowany endpoint KCD:MP `http_status`. W `server.toml`
     `[server] http_status`, domyślnie `true`; serwer „answers http://<host>:<port>/ with the
     server's status as JSON”, TCP na tym samym porcie co gra, a 503 oznacza „nikt nie może teraz
     dołączyć”. Nazwy kluczy wzięto z prawdziwej odpowiedzi lokalnego `KcdMp.Server 0.52.0`, nie
     zgadywano ich.
  2. **`mp.own_character_info`**: companion `kcdmp-companion/kt_vitals`, który instaluje operator
     serwera. Wywołuje udokumentowane `GetPlayerHealth` i `GetPlayerStamina` (oraz max)
     **wyłącznie dla pid-u gracza**, który sam wpisał `/kt_link <kod>` w czacie. Kod generuje
     trener.
- Wykrycie trybu MP: `KcdMp_client.dll` w procesie (nazwa z `client.log` KCD:MP) albo argument
  `-KcdMp_connect host:port` w linii poleceń gry. To **zastępuje** wcześniejszą (V1) decyzję
  pamięci „bez sprawdzania trybu SP/MP”. Użytkownik w zadaniu Stage 2B MP wprost wymaga
  oddzielnego `MultiplayerDataSource` i nie pozwala pokazywać danych SP jako MP.

**Dlaczego nie most Lua klienta w MP:**
- Dokumentacja KCD:MP: skrypty klienta przychodzą tylko z serwera i działają w piaskownicy („no
  files, no other programs, no browser, no console, no saves”).
- Lua guard klienta ogranicza natywny kod, pliki, konsolę i linki dla każdego skryptu.
- W sesjach V1 z 2026-12-18 guard 39 razy odrzucił `System.SetCVar('kt_out', ...)`.
- Zdrowie i stamina są autorytatywne po stronie serwera, więc `soul:GetState` klienta nie byłby
  wiarygodnym źródłem nawet bez guardu.
- Natywny odczyt wyników Lua lub pamięci w celu ominięcia guardu jest wprost zakazany (CLAUDE.md
  i decyzja użytkownika „no bypass”).

**Dlaczego companion przez HTTP, a nie zdarzenia klient-serwer (`SendServerEvent`/`OnClientEvent`):**
- Zdarzenia klienta wymagają skryptu klienta, który przychodzi tylko od serwera i żyje
  w piaskownicy klienta.
- Trener (natywny DLL) nie ma udokumentowanego dostępu do tego kanału, a sięganie do niego od
  strony natywnej oznaczałoby obchodzenie guardu.
- Tryb Lua serwera jest „trusted”: dokumentacja potwierdza luanet i bibliotekę .NET. Lokalny test
  potwierdził, że `TcpListener` przez luanet działa i odpowiada z `SetTimer` bez blokowania.

**Konsekwencje:**
- Bez companiona panel pokazuje tylko status sesji, a „Your character” jest `Unavailable` z
  dokładnym powodem.
- Admin nie jest wymagany: `/kt_link` to zwykła komenda.
- Nie jest to komenda `secret`, bo dokumentacja zabrania handlerowi `secret` przechowywać argument.
- Attach silnika w MP to tylko odczytowa diagnostyka (potwierdza diagnozę czasu startu).

## D8 — Item Browser na plikach gry z dysku, nie na pamięci gry ani Lua (Stage 3, 2026-12-22)

**Decyzja:** dane przedmiotów pochodzą wyłącznie z lokalnych plików, tylko do odczytu:
- `Data\Tables.pak` → `Libs/Tables/item/item.xml` i `item__*.xml` (rekordy) oraz tabele typów
  (`weapon_class`, `food_type`, `ointment_item_type`…);
- `Localization\English_xml.pak` / `Polish_xml.pak` → `text_ui_items.xml`;
- mody serwerów KCD:MP: `%LOCALAPPDATA%\KcdMp\servermods\<serwer>\<NN_mod>\Data\**.pak` i ich
  `Localization\*_xml.pak` (na prośbę użytkownika z 2026-12-22).

**Dlaczego:**
- Ten sam plik na dysku jest identyczny w SP i w sesji KCD:MP.
- Nie wymaga attach silnika, Lua ani pamięci gry, więc niczego nie musi obchodzić w guardzie
  KCD:MP.
- V1 (`StaticTablesProvider`) czytał te same pliki tym samym sposobem.

BSP_KCD2 czyta bazę przedmiotów z pamięci gry przez własne sygnatury. Nie kopiujemy tego: służył
wyłącznie jako referencja funkcjonalna (statyczny odczyt napisów UI, bez uruchamiania).

**Klasyfikacja (tylko z wartości w danych, bez zgadywania):**
- rodzaj rekordu (`MeleeWeapon`, `Food`, …);
- id typu rozwiązywane przez tabele gry: `food_type` 1 = „potion” → mikstura;
  `ointment_item_type` = bandaż, zestaw naprawczy lub perfumy → „Kit / bandage / ointment”, nie
  mikstura; `weapon_class` „shield” → tarcza;
- dla elementów ubioru pole `UiSound`: `clothes`/`cap` = ubranie, `armor_*`/`helmet` = zbroja,
  `jewel`/`spurs` = biżuteria/akcesorium, `horseshoe` lub plik `item__horse.xml` = sprzęt koński;
- brak `UiSound` → „Wearable (unclassified)”;
- nieznane id typu → etykieta „type N (not in <tabela>.xml)”.

**Mody:** warstwa po grze bazowej, w kolejności folderów `NN_`.
- Rekord moda z istniejącym `Id` **zastępuje** wcześniejszy (semantyka „table patch” KCD2).
  Rekord zapamiętuje, co nadpisał.
- Duplikaty w obrębie gry bazowej: wygrywa pierwszy (jak V1).
- Semantyka nadpisania nie jest potwierdzona w grze; patrz `KNOWN_ISSUES.md`.

**Architektura (moduły rozwijalne niezależnie):**
- `pak/zip_archive`: odczyt pak;
- `items/item_xml`;
- `item_database` (ItemDatabase + ItemTypeTables);
- `item_repository` (ItemRepository: ładowanie na własnym wątku, migawki, kolejka eksportu);
- `item_search` (ItemSearch);
- `item_details` (ItemDetails);
- `item_templates` (ItemTemplates: definicje XML/JSON, eksport);
- `item_browser_model` (stan UI bez ImGui);
- `render/item_browser_panel` (ImGui).

Żaden odczyt ani zapis pliku nie odbywa się w callbacku ImGui.

**Czcionka:** domyślna czcionka ImGui nie ma polskich liter. Dodano Segoe UI z zakresem Latin
Extended-A (`render/ui_font.*`) wywoływaną raz po `CreateContext`. Reszta renderera bez zmian.

## D9 — Item Grant w KCD:MP przez moduł serwerowy kt_grant i `GivePlayerItem`, nie przez klienta (Stage 5, 2026-12-22)

**Decyzja:** „Add to inventory” w MP to żądanie HTTP trenera do modułu `kt_grant` companiona
serwerowego (ten sam `/kt_link` co kt_vitals). Moduł wywołuje udokumentowane, autorytatywne
`GivePlayerItem(pid, class, amount, health, quality)` wyłącznie dla zlinkowanego gracza, według
polityki operatora. **Domyślnie wyłączone.** `who = "admins"` albo `"everyone"`: ranga admina nie
jest wymuszana, jeśli operator świadomie pozwoli wszystkim.

**Audyt źródeł (dlaczego tak):**
- **V1 w MP** tylko kopiował `/give` do schowka. Usunięto to jako mylące („ok” znaczyło tylko
  „skopiowano”).
- **V1 w SP** (`items.spawn` w Lua, `p.inventory:CreateItem`) działa w procesie klienta, a w MP
  guard KCD:MP ogranicza skrypty klienta, przedmioty są autorytatywne po stronie serwera, a audyt
  przedmiotów serwera traktuje przedmiot „wyczarowany” przez klienta jako niewyjaśniony.
- **BSP** (tylko napisy) dodaje przedmioty natywnie w pamięci klienta (`InvAddItem`). To obejście
  autorytetu serwera, więc odrzucone.
- **SDK/dokumentacja:**
  - `GivePlayerItem` to ta sama ścieżka co wbudowane `/give`; „A gift is a record of the
    server's”.
  - `GetPlayerInventory` pokazuje nadanie od razu.
  - `GetItemInfo` waliduje klucz.

**Identyfikacja przedmiotu:** GUID klasy z `Tables.pak`. Definicja (klasa) jest oddzielona od
instancji w ekwipunku: serwer tworzy instancję o podanym stanie (`health` 0–100) i jakości (1–4).
Na prawdziwym KcdMp.Server 0.52 katalog serwera rozpoznał 5604/5604 GUID-ów z przeglądarki
z identycznymi klasami.

**Bez podwójnego wykonania:**
- `request_id` (128 bitów, BCryptGenRandom) jest idempotentny po stronie serwera; klucz to
  tożsamość gracza (uid, inaczej nick) + `request_id`, z pamięcią 15 min.
- Trener ponawia wyłącznie to samo `request_id` (6 prób z backoffem) i nigdy nie generuje nowego
  automatycznie.
- Jedno żądanie naraz, 1,5 s odstępu.

**Wynik:** zawsze to, co zgłosił serwer:
- `granted`, gdy jego rejestr ekwipunku urósł o ilość;
- `granted_unconfirmed` w przeciwnym razie;
- dokładny kod odmowy;
- `Unknown` („sprawdź ekwipunek”), gdy odpowiedź nie dotarła po wszystkich próbach.

**Zgodność wersji:** sygnatury z SDK 0.52 są identyczne z aktualną dokumentacją online.
0.54.0 nie jest sprawdzone, dlatego moduł przy starcie kontroluje obecność każdej funkcji
(`server_api_missing`).

## D10 — Item Giver: partia to seria osobnych nadań, potwierdzenie tylko przy dokładnym przyroście (Stage 5 r.2, 2026-12-22)

- **Add Multiple** nie ma osobnego endpointu. To kolejka zwykłych `POST /kt/v1/grant`, każdy
  z własnym `request_id`, po kolei (1 s odstępu, maks. 50). Dzięki temu polityka, limity
  i idempotencja serwera działają bez zmian, a raport pokazuje wynik każdej pozycji.
- **Repeat Last Grant** to świadomie NOWE żądanie (nowy `request_id`), zawsze po potwierdzeniu
  z ostrzeżeniem, że przedmiot zostanie dodany ponownie.
- **Potwierdzenie:** `after - before == amount` po stronie serwera i klienta. Większy przyrost też
  jest „niepotwierdzony”, bo nie dowodzi, że to nasze nadanie.
- **`NotDelivered` tylko wtedy, gdy żadna próba się nie połączyła** (WinHTTP 12029/12007/12005).
  Każda inna porażka transportu to `Unknown`.
- **Kopiowanie:** rozróżniamy definicję (tekst), parametry nadania, nową instancję (przez serwer)
  i pełny duplikat instancji (nieobsługiwany, bo API odtwarza tylko klasę, ilość, stan i jakość).
- **Ikony** przedmiotów pominięte: wymagają ładowania tekstur w rendererze D3D12, którego nie
  ruszamy bez wykazanego problemu.

## D11 — Add to Inventory w Single Player: `CreateItem` z potwierdzeniem przez zliczenie (2026-12-22)

- Mechanizm V1 (`p.inventory:CreateItem`) na głównym wątku gry; most `kt_out` i tick hook bez zmian.
- Kliknięcie tworzy najwyżej raz. Powtarzane jest tylko liczenie sztuk (do 3 s). Sukces wymaga
  przyrostu dokładnie o zleconą ilość.
- **KCD:MP:** w sesji MP ta usługa nie powstaje i odmawia. Przedmioty dodaje serwer (D9).

## D12 — Ekran przedmiotów wzorowany na BSP: układ i funkcje, nie kod ani droga dodawania (2026-12-22)

- **Decyzja użytkownika:** BSP jest głównym wzorem. Przeniesione: siatka ikon, grupy, przełącznik
  przedmiotów z zadań, karta przedmiotu, pomarańczowy przycisk, dymek z wynikiem.
- **Ikony:** `IPL_GameData.pak` i mody serwera, BC7 64×64. Bloki są kopiowane bez dekodowania do jednej
  tekstury (4096 px szerokości), więc wystarcza jedno wysłanie do GPU i jeden deskryptor.
- **Cena:** `Price` w tabelach to dziesiąte części grosza (13 → 1.3). Potwierdzone zrzutami z gry.
- **KCD:MP bez zmian (D7, D9):** przedmioty dodaje serwer. Nie ma dodawania po stronie klienta z
  pominięciem serwera ani podglądu pozycji innych graczy (ESP).

## D13 — Funkcje i okno według zrzutów BSP: układ i zakres, przez API Lua gry (2026-12-23)

- **Decyzja użytkownika:** odtworzyć opcje z ośmiu zrzutów BSP. Okno ma pasek z wyszukiwarką, panel boczny
  z licznikami, dwie kolumny kart, „Reset” i „Zapisz konfigurację”.
- **Droga:** własne funkcje Lua gry na głównym wątku (D6). Tylko Single Player; D7 i D9 bez zmian.
- **ESP:** `engine/esp_scan` rozgląda się raz na sekundę i co klatkę oddaje kamerę oraz część listy
  (najbliższe 160 obiektów). `render/esp_view` liczy, co narysować; `render/overlay` rysuje.
- **Klawisze:** odczyt `GetAsyncKeyState` w wątku Present, tylko gdy gra jest na wierzchu i menu jest
  zamknięte. Przechwytywanie wejścia (`win32_input`) bez zmian poza wybieralnym klawiszem menu.
- **Wyładowanie:** osobny wątek wyłącza funkcje, czeka do 3 s na przywrócenie wartości gry i zdejmuje
  hooki. DLL zostaje w pamięci, więc ponowne włączenie wymaga restartu gry.
- **Opcje:** `config/options`, trzy profile w `settings.json`. Włączone funkcje wracają po starcie.

## D14 — Companion wiąże trenera z postacią po adresie IP, bez `/kt_link` (2026-12-23)

- **Wymaganie użytkownika** (spec „ARCHITECTURE RESET”): żaden krok nie wymaga `/kt_link`, czatu ani
  schowka. Zastępuje ścieżkę z D3/D8 (kod wpisywany na czacie), która zostaje w companionie tylko dla
  zgodności i nie jest pokazywana w trenerze.
- **Mechanizm (kt_vitals 2.3.0):** nieznany kod `X-KT-Link` jest wiązany z jedynym połączonym graczem
  (`GetPlayers`), którego `GetPlayerIP` równa się adresowi żądania TCP. Udokumentowane API serwera, bez
  zmian po stronie klienta gry.
- **Dlaczego nie da się przejąć cudzej postaci:** adres TCP jest ustalany przez serwer (nie da się go
  podać w żądaniu); dwóch graczy z jednego adresu = odmowa `ambiguous_address`; postać ma najwyżej jeden
  żywy kod (`linked_elsewhere` dla drugiego, bez cichej podmiany); link odpowiada tylko z adresu, dla
  którego powstał, i tylko póki gracz ma ten adres, nick i uid. Zostaje granica: osoba z tego samego
  publicznego IP, która sama nie gra, mogłaby powiązać się pierwsza — trener gracza widzi wtedy
  `linked_elsewhere` (opisane w README companiona i `KNOWN_ISSUES.md`).
- **Gdy się nie da** (VPN, przekierowanie, wspólna sieć): funkcja jest niedostępna z powodem
  (`contracts/companion_link`), bez wezwania do wpisania czegokolwiek.
- **Po przeglądzie Codex (P1: adres IP to nie tożsamość):** powiązanie po adresie jest **tylko do
  odczytu** — `kt_grant` odmawia (`address_link_read_only`), bo nadanie zmienia postać, a serwer nie ma
  dowodu, że prosi trener tego gracza. Kod raz powiązany nigdy nie przechodzi na innego gracza (rozłączenie,
  TTL); `/kt_link` nie przyjmuje kodu powiązanego po adresie. Skutek: dodawanie przedmiotów w KCD:MP z tego
  trenera jest niedostępne z powodem (pytanie do użytkownika w spec, „Open Questions”).
- **Decyzja użytkownika (2026-12-24): „Włącz”; priorytet: nadawanie dla zwykłych graczy bez `/kt_link`
  i bez rangi admina.** `kt_grant` 1.3.0 ma klucz `grant.allow_address_link` (brak klucza = `false`, tylko
  odczyt). Dostarczany `kt_settings.lua`: `enabled = true`, `who = "everyone"`, `allow_address_link = true`.
  Użytkownik zna skutek: ktoś z tego samego publicznego adresu może, póki z tego adresu łączy się jeden
  gracz, nadać przedmioty jego postaci. Zostają: dokładnie jeden połączony gracz z adresu — sprawdzany
  **przy każdym nadaniu** (`core.players_at`, odmowa `ambiguous_address` niezapamiętywana, więc ta sama
  prośba może przejść później bez podwójnego nadania); przypięcie linku do gracza (pid, nick, uid) i
  adresu; polityka `kt_grant` (limity, kategorie, `no_uid`); potwierdzenie z `GetPlayerInventory`;
  ostrzeżenie trenera, gdy serwer nazwie inną postać niż `-KcdMp_name`. `capabilities` podaje
  `"link": "address"`, a panel MP pisze, że postać ustalono po adresie IP.
- **Przy okazji (prawdziwy `KcdMp.Server` 0.52.0):** `tostring()` obiektu .NET `IPAddress` w NLua daje
  `"127.0.0.1: <hash>"`, więc w 2.3.0 powiązanie po adresie nie mogło zadziałać na żadnym serwerze.
  Poprawione w kt_vitals 2.4.0 (`Address:ToString()` + `normalize_address`).

## D15 — Migracja do KCD:MP 0.54.0 / protocol 138: gałąź, audyt różnic, zakres zmian (2026-12-24)

- **Zmiana kierunku zatwierdzona przez użytkownika (2026-12-24)** — zastępuje cel 0.52.0/128 z D9/D14. Nie
  aktualizujemy do wersji pośredniej; docelowo klient i serwer 0.54.0, protocol 138.
- **Gałąź:** `ralph/kcd2trainer-v2-054`, utworzona z `e75b931` (HEAD `ralph/kcd2trainer-v2`). Uzasadnienie:
  `ralph/kcd2trainer-v2` zostaje niezmieniona jako punkt odniesienia dla 0.52.0/128 (build `build-reset/`);
  migracja ma osobną historię (`git log ralph/kcd2trainer-v2..HEAD`). Nowy build: `build-054/`. Nic nie
  zostało zresetowane ani usunięte; nieśledzony `build-verify.log` użytkownika pozostawiony.
- **Źródła audytu (pobrane 2026-12-24 ok. 16:08 UTC do osobnych katalogów poza repozytorium):**

  | Dokument | Adres | SHA256 (początek) |
  |---|---|---|
  | Changelog (v0.54.0, v0.53.0, v0.52.1, v0.52.0) | https://kcd-mp.com/changelog | `5c12de32…` |
  | Strona pobierania (wersje, linki) | https://kcd-mp.com/download | `506e92df…` |
  | Indeks dokumentacji | https://docs.kcd-mp.com/llms.txt | `7e46c60a…` |
  | Definicje API serwera (LuaLS) | https://docs.kcd-mp.com/KcdMp.d.lua | `5b2cd629…` |
  | Definicje API klienta (LuaLS) | https://docs.kcd-mp.com/KcdMp-client.d.lua | `1623f0ef…` |
  | Dokumentacja skrócona | https://docs.kcd-mp.com/llms-small.txt | `25f65a9d…` |
  | Przewodniki, Lua server API, C# plugins | https://docs.kcd-mp.com/_llms-txt/{getting-started-and-guides,lua-server-api,c-plugins}.txt | `44c18e64…`, `2b475a51…`, `5de7cd1d…` |
  | Serwer 0.54.0 (Windows/Linux/ARM64) | https://github.com/dintech-rappy/kcd-mp-releases/releases/download/v0.54.0/KcdMp-server-0.54.0.zip | `0d8dc558…` |

  Porównanie z lokalnym SDK 0.52.0 (`C:/Users/lukib/Downloads/kcdmp-sdk/`).
- **Wyniki audytu (0.52.0 → 0.54.0):**
  - **Protokół:** 0.52.x = **128**; **0.53.0 podnosi do 138**; 0.54.0 zostaje na **138** (changelog podaje
    „Protocol 138” przy obu). Zainstalowany klient 0.53.0 (`client.log`: `protocol v138`) mówi więc tym samym
    protokołem co serwer 0.54.0. Trener nie używa protokołu KCD:MP: dane i nadania idą własnym HTTP/TCP
    companiona (`/kt/v1/…`, `PROTOCOL = 1`), więc 128→138 nie zmienia jego formatu.
  - **API Lua serwera:** 1099 → 1141 funkcji; **0 usuniętych**; jedna zmiana sygnatury (`SetActorAnim`:
    opcjonalny czwarty argument `opts`); 42 nowe (kurczaki, swobodny ruch, dokumenty, stamina koni,
    `SetPlayerCanEquip`/`OnPlayerEquip`, `FollowPlayer`, …). **Wszystkie 27 nazw API używanych przez companion
    (`GetPlayers`, `GetPlayerIP`, `GetPlayerInventory`, `GivePlayerItem`, `GetItemInfo`, `IsPlayerAdmin`,
    `RegisterCommand`, `SetTimer`, …) mają identyczne bloki dokumentacji** (porównanie `KcdMp.d.lua`).
    `NLua.dll` jest bit w bit ten sam (SHA256 równy), więc `luanet.import_type` i gniazda .NET, na których
    stoi listener companiona, działają jak w 0.52.0; dokumentacja nadal opisuje `luanet` jako dostępne dla
    zaufanych skryptów.
  - **`server.toml`:** tylko dodatki — `[world] chickens`/`chicken_respawn`, `[mods] protect`, `[combat] sync`
    (domyślnie `1` = jak dotąd), większe limity interfejsu WWW. Klucze użyte w `live_companion.sh`
    (`[server]`, `[gamemode]`, `[master] url`) bez zmian.
  - **0.54.0:** poprawki głosu i śniegu, aktualizacja launchera z GitHuba, poprawka awarii poziomu w walce,
    `GetHorseGear` zwraca tylko faktycznie noszone. Nic z tego nie dotyka `GetPlayerInventory`/`GivePlayerItem`.
  - **0.53.0 (klient):** wolny ruch w TPP, szyfrowane mody serwera, wspólne kurczaki; **„Fixed snow being
    reported by the anti-cheat as edited game memory”** — klient ma anty-cheat czytający pamięć gry. Jego
    zachowanie wobec wstrzykniętej DLL trenera wymaga testu w grze (nie omijamy go; granica zakresu w spec).
  - **Czego audyt nie rozstrzyga:** zachowanie `KcdMp_client.dll` 0.54.0 wobec wstrzyknięcia i format
    `GetPlayerIP` prawdziwego gracza — to wymaga klienta i testu przez `KcdMp_launcher.exe`
    (`MP_REAL_TEST_REPORT.md`). Zainstalowany klient był w iteracji 1 w wersji 0.53.0 (pętla go nie aktualizuje);
    w iteracji 2 jest już 0.54.0 — patrz D16.
- **Zakres zmian w kodzie wynikający z audytu:** companion bez zmian funkcjonalnych (dowód: test na żywo wobec
  serwera 0.54.0, `WORKLOG.md`); test kontraktu API companiona względem `KcdMp.d.lua` 0.54.0; wykrywanie
  sesji KCD:MP w trenerze jest niezależne od wersji (`KcdMp_client.dll` + `-KcdMp_connect`), dodajemy odczyt
  wersji pliku klienta do diagnostyki; teksty i dokumenty 0.52.0/128 → 0.54.0/138.

## D16 — Wersja klienta KCD:MP i protokół w diagnostyce sesji; zainstalowany klient 0.54.0 (2026-12-24, iteracja 2)

- **Zainstalowany klient jest już 0.54.0.** `C:\Users\lukib\Desktop\KCD2MULTIPLAYER\KcdMp_client.dll`: zasób wersji
  `FileVersion 0.54.0` / `ProductVersion 0.54.0`, zmodyfikowany 2026-12-24 16:58 razem z `KcdMp_launcher.exe` i
  `builds.json` (samoaktualizacja launchera z GitHuba, opisana w changelogu 0.54.0; pętla niczego nie instalowała).
  `%LOCALAPPDATA%\KcdMp\client.log` jest jeszcze z sesji 0.53.0 (ostatni wpis 2026-12-23) — dowodu z sesji 0.54.0
  w grze nie ma. Zgodnie ze specyfikacją pierwszeństwo ma teraz test przez `KcdMp_launcher.exe` wobec własnego
  serwera 0.54.0 (procedura: `MP_REAL_TEST_REPORT.md`); gracz wirtualny pozostaje testem pomocniczym.
- **Co dodano:** trener odczytuje wersję załadowanego `KcdMp_client.dll` z jego zasobu `RT_VERSION` (obraz już
  zmapowany w procesie: `FindResourceW`/`LoadResource`, bez pliku i bez nowych importów; parser bloku
  `VS_FIXEDFILEINFO` to czysta funkcja `file_version_from_resource`, testowana na syntetycznych buforach) i zna numer
  protokołu wydania z tabeli z changelogu (`kcdmp_protocol_for_version`: 0.51.x = 126, 0.52.x = 128, 0.53.0 i
  0.54.0 = 138; wersja spoza tabeli nie ma numeru — nie zgadujemy po sąsiednim wydaniu). Status serwera
  (`http_status`) niesie `"protocol"` — prawdziwy serwer 0.54.0 zwrócił `"version":"0.54.0","protocol":138`
  (treść z mojej kopii serwera; test `mp_status_reads_the_protocol_of_a_real_0_54_0_server`).
- **Gdzie widać:** `trainer.log` (`session: … KcdMp_client.dll loaded: yes, version 0.54.0, protocol 138`), panel
  Multiplayer (`Klient KCD:MP: 0.54.0 (protokół 138)`, `Wersja serwera: 0.54.0 (protokół 138)`, ostrzeżenie, gdy
  protokoły różnią się, i uwaga, gdy wersja klienta nie jest w tabeli).
- **Czego to NIE jest:** wersja i protokół są wyłącznie diagnostyką — żadna funkcja trenera od nich nie zależy, więc
  nieznana wersja niczego nie wyłącza (tryb sesji nadal wynika z `KcdMp_client.dll` / `-KcdMp_connect`). Trener nie
  używa protokołu KCD:MP (D15); tabela służy tylko do opisania sesji w logu i panelu.

## D17 — Uzupełnienie audytu 0.54.0: API klienta, C/C++, wersja gry, ekwipunek; recenzja Codex niedostępna (2026-12-24, iteracja 3)

Źródła te same co w D15 (katalog `C:/Users/lukib/Downloads/kcdmp-054-docs/`, pobrane 2026-12-24); porównanie z lokalnym SDK
0.52.x (`C:/Users/lukib/Downloads/kcdmp-sdk/`). Czego D15 nie obejmował:

- **API Lua klienta (`KcdMp-client.d.lua`):** plik 0.54.0 jest **bajt w bajt ten sam** co w SDK 0.52.x (SHA256
  `1623f0ef61b2a2de4b1dfccf…`, `cmp` bez różnic). Trener nie używa Lua klienta KCD:MP w sesji MP (D7), więc nie ma tu
  nic do dostosowania. `KcdMp-web.d.ts` (interfejs WWW serwera) też identyczny (SHA256 `e44dec4ad825a1a8aed217bd…`).
- **API C/C++:** dokumentacja 0.54.0 nie opisuje żadnego natywnego API C/C++. „Warstwą natywną” serwera jest **C#**
  (`sdk/KcdMp.Api.dll`, wtyczki `IGameMode`/`IServerApi`; `c-plugins.txt`: „There is no client tier in C#” — połowa
  kliencka trybu to zawsze skrypt Lua). Trener nie używa żadnego z nich: z KCD:MP łączy go tylko własny companion po
  HTTP (D9). Nie ma więc interfejsu C/C++ do migracji ani do wymyślania.
- **Wersja gry:** każde wydanie KCD:MP od 0.51.0 do 0.54.0 podaje „Steam / Microsoft Store / Epic / GOG **1.5.6**”
  (changelog). Wersja KCD2, na której oparto offsety i sygnatury silnika (`kcd2_layout.hpp`, 1.5.6), nie zmienia się
  przy migracji; zmienia się tylko KCD:MP.
- **Nowe API 0.53.0/0.54.0 a ekwipunek i identyfikacja gracza:** 42 nowe funkcje serwera (lista w D15) — wśród nich
  `SetPlayerCanEquip`, `CanPlayerEquip`, `OnPlayerEquip` (zakaz/odmowa **zmiany tego, co gracz ma na sobie**, nie
  nadania przedmiotu do plecaka). Żadnej nowej funkcji tożsamości, sesji ani adresu gracza nie ma; `GetPlayerIP`
  zachowuje opis `"a.b.c.d"`, `""` przy braku połączenia — **format jest więc udokumentowany**, dopiero zgodność z
  adresem TCP trenera u prawdziwego klienta wymaga testu. Companion nie woła nowych funkcji. Poprawki w changelogu
  (`GetHorseGear`, zdublowany ekwipunek konia, stos upuszczonego przedmiotu trybu gry u graczy w pobliżu) nie dotyczą
  `GetPlayerInventory`/`GivePlayerItem`, ale ich wpływu na potwierdzenie z ekwipunku nie sprawdzono w grze.
- **Ładowanie modułów:** 0.53.0 dodaje szyfrowanie modów serwera (`[mods] protect`, domyślnie wyłączone) — dotyczy
  plików modów wysyłanych graczom, nie skryptów trybu gry, więc `kt_freeroam.lua` / `kt_vitals.lua` ładują się jak
  dotąd (dowód: `prepare_054_test_package.sh`, 29 callbacków, brak błędów Lua).
- **Recenzja Codex:** limit użycia nadal wyczerpany („try again at Jan 14th, 2027 2:33 AM”, sprawdzone 2026-12-24
  w iteracji 3). `7fe82fe` został przejrzany w iteracji 2 (1×P2, poprawione w `f5a083a`); sama poprawka i reszta
  `f5a083a` (poller, `kt_freeroam.lua`, skrypt pakietu) — **bez niezależnego przeglądu**, tak jak każda zmiana kodu
  po nim. Zgodnie ze specyfikacją: oznaczone jako nieprzejrzane, bez zastępowania Codexa własnym przeglądem
  (samodzielna recenzja implementatora to wada procesu, `CLAUDE.md`).

## D18 — Dodawanie przedmiotów „na serwerach MP”: tylko przez companion operatora; powód i komunikat (2026-12-25, zadanie 5 kolejki)

Zlecenie: „Dodawanie przedmiotów na serwerach MP”. Zakres wg specyfikacji (granica zakresu): udokumentowane,
autoryzowane API KCD:MP oraz serwer, na którym `kt_grant` zainstalował i włączył operator (własny serwer użytkownika
albo serwer, którego operator się na to zgodził).

- **Co już działa i nie wymagało zmiany:** `kt_grant` 1.3.0 (`GivePlayerItem` po stronie serwera), usługa C++
  `mp_item_grant.*`, okno Item Giver, program `KCD2Trainer-V2-ItemGiver.exe`, powiązanie po adresie IP bez `/kt_link`,
  zwykły gracz bez rangi admina (`kt_settings.lua`: `who = "everyone"`, `allow_address_link = true`), potwierdzenie z
  ekwipunku serwera, idempotentne ponowienia (D14). Serwer 0.54.0 (protokół 138) + gracz-atrapa: 0 → 3 (iteracja 1).
- **Dlaczego nie da się inaczej (dowód z dokumentacji 0.54.0, `C:/Users/lukib/Downloads/kcdmp-054-docs/`, pobrane
  2026-12-24, SHA256 w D15/D17):**
  - `KcdMp.d.lua`, sekcja „Items and inventory” (ok. linii 2639–2650): „**The server keeps the books.** Every item a
    player carries has to be explained by a record the server holds: what it gave (`GivePlayerItem`,
    `SetPlayerInventory`, …) … under `[audit] mode = "enforce"` an item nothing explains is taken out of the player's
    game”;
  - `KcdMp-client.d.lua`, `GetInventory` (ok. linii 123–124): lista jest kopią do odczytu — „giving and taking items is
    the server's (the game mode's `GivePlayerItem`, `SetPlayerInventory`)”; plik klienta jest bajt w bajt ten sam co w
    0.52.x (D17) i nie zawiera funkcji dodającej przedmiot.
  - Wniosek: gracz nie ma udokumentowanego wywołania, które dodaje przedmiot na serwerze. Jedyną autoryzowaną drogą
    jest `GivePlayerItem` w trybie gry serwera, czyli companion włączony przez operatora. Na serwerze bez `kt_grant`
    funkcja jest „niedostępna z udokumentowanego powodu”; trener nie szuka obejścia (ani zapisu poza księgami serwera,
    ani sposobu na ominięcie `[audit]`), zgodnie z granicą zakresu specyfikacji.
- **Zmiana w kodzie (jedyna):** trener mówi to wprost. `grant_needs_operator_text()` (`src/contracts/item_grant.*`)
  jest dopisywane (1) do powodu niedostępności, gdy companion serwera nie odpowiada (`mp_item_grant.cpp`, obok
  technicznej przyczyny „port TCP … zamknięty”), (2) do odmowy `no_grant_module` (companion bez modułu `kt_grant`).
  Wcześniej użytkownik widział samo „companion nie odpowiada na porcie…”. Protokół i zachowanie nadawania bez zmian;
  test `grant_on_a_server_without_the_companion_names_the_operator_as_the_only_way`.
- **Nie sprawdzone:** nadanie prawdziwemu graczowi z klientem 0.54.0 w grze (nie wykonano; procedura:
  `docs/MP_REAL_TEST_REPORT.md`, test 7).

## D19 — Pominięty test nie jest zaliczeniem; kontrakt API sprawdza parser, nie wyszukiwanie tekstu (2026-12-25, audyt C-02/C-03/A-05)

- **SKIP osobno.** Test, który nic nie sprawdził, kończył się `return` i był liczony jako zaliczony (9 z 473). Teraz `SKIP("powód")`,
  trzy liczniki i lista tego, czego przebieg nie sprawdził. SKIP w zwykłym `test.sh` nie jest błędem (serwer i gra są opcjonalne),
  ale skrypt, który uruchamia testy live, podaje je przez `--require` i wtedy pominięcie to błąd.
- **Kontrakt KCD:MP.** `lua_scan.lua` parsuje pliki companiona z zakresami nazw (zgodne z `luac`). Dozwolona nazwa globalna to: funkcja
  z migawki SDK, jawna lista funkcji Lua, `luanet` albo nazwa zdefiniowana przez companion (`KtVitals*`, `KT_*`). `_G`, `load` i podobne są
  odrzucane, bo ukryłyby nazwę przed kontrolą. Migawkę tworzy wyłącznie oficjalny `KcdMp.d.lua`; brak nazwy w nim zatrzymuje `--regenerate`.
- **„Przetestowana w grze” tylko z `RealGameVerified`.** Macierz i rejestr nie mogą się różnić; `mp.session_info` wraca do „wymaga testu w grze”,
  bo dowodem jest tylko log (`mp: session ok`, klient 0.53.0 i 0.54.0), a nie sprawdzone wartości w panelu.

## D20 — Powody niedostępności tylko na stronie Status i w logu; na stronach głównych jedno słowo „niedostępne” (2026-12-25, UI-1)

- **Zasada.** Funkcja, której nie da się teraz użyć, jest wyszarzona i ma przy sobie krótki, neutralny status „niedostępne”
  (`render/status_label.hpp`; w zakładce Multiplayer także „sprawdzam…” i „działa”). Pełny powód jest wyłącznie na stronie
  **Status → Diagnostyka** (`render/diagnostics_model`, bez ImGui, testowany) i w `trainer.log`. Żadnych żółtych bloków z powodem
  na stronach głównych i niczego w ich miejsce.
- **Usunięte z głównego interfejsu (sześć bloków):** „companion nie odpowiada na porcie TCP…” oraz „na tym serwerze nie działa
  kt_vitals…” (`companion_silent_text`), „Przedmioty można dodać tylko na serwerze…” (`grant_needs_operator_text`), „to sesja KCD:MP –
  postać i świat prowadzi serwer…”, „ESP i znaczniki łupów niedostępne…” (strona ESP), „KCD:MP nie udostępnia zmiany pola widzenia…”
  (lista „Funkcje na tym serwerze”). Tak samo: pasek ESP rysowany na ekranie gry („ESP niedostępne”, bez powodu), zakładka „Mój
  ekwipunek”, wyniki wyszukiwania i Ulubione, blok „Niedostępne: …” nad każdą stroną gry/świata, komunikat klawisza skrótu
  („<funkcja>: niedostępne”).
- **Każdy powód raz.** `build_diagnostics()` zbiera powody stron (`page_availability`) i funkcji MP (`build_mp_functions`) i łączy
  te same powody w jedną linię z listą miejsc („Obrażenia, Przetrwanie, Postęp, Rzemiosło, Świat”; „Twoja postać, Mój ekwipunek,
  Dodawanie przedmiotów”). Powody różniące się tylko szczegółem technicznym w nawiasie (ten sam milczący companion widziany przez
  trzy sondy) liczą się jako jeden — **tylko** dla `companion nie odpowiada na porcie TCP …` (`reason_key`), żeby nie zgubić różnych
  przyczyn o podobnym zakończeniu. Zdanie dla operatora (D18) jest osobną linią „Dodawanie przedmiotów”: serwis dopisuje je do
  powodu milczącego companiona, a diagnostyka je odcina; po odmowie `no_grant_module` ta sama linia pojawia się mimo działającego
  companiona. Stany „jeszcze nie odczytano”/„pytam serwer” (Checking) nie są powodami i nie trafiają do diagnostyki.
- **Status prawdziwy w obie strony.** Zakładka Multiplayer pokazuje „sprawdzam…” dla sondy, która jeszcze nie odpowiedziała (wcześniej
  „Niedostępne” z powodem „jeszcze nie odczytano”). Przycisk „Add to Inventory” (serie, presety, „Powtórz ostatnie”) jest wyszarzony,
  gdy `grant_availability()` mówi „niedostępne”: także gdy serwer wyłączył dodawanie (`grant_disabled`) albo wymaga admina, a gracz nim
  nie jest — wcześniej przycisk był aktywny i dopiero odmowa to mówiła. Podczas czytania zasad serwera (Checking) przycisk zostaje
  aktywny, jak dotąd. Wiersze ESP (`option_needs_esp`: `esp.`, `loot.`, `herbs.`, `herb.hide.`) są wyszarzone na każdej stronie, na
  której się pojawiają, gdy strona ESP jest niedostępna; celownik (rysowany lokalnie) działa.
- **Co zostaje.** Wynik operacji, którą użytkownik właśnie wykonał (`error_`, `describe_grant_result`, notatki akcji, toast, historia),
  ostrzeżenia „Przedmiot z zadania…” i „Tabela testowa twórców…”, „Czekam na postać – wczytaj zapis.”, notatki przełączników po błędzie
  skryptu (`toggle_note`; nie przy niedostępnym serwisie). Zmienione teksty, które były powodem: odmowa `no_grant_module` bez dopisanego
  zdania dla operatora (jest na stronie Status; poprawia to D18), notatka akcji w sesji MP: „niedostępne w sesji KCD:MP”.
- **Log.** Powód niedostępności funkcji gry w sesji MP: `session: player, world and ESP functions unavailable - …` (nowa linia,
  `trainer_entry.cpp`); powody companiona i sesji były w logu już wcześniej (`mp: …`, `grant: …`).
- **Nie zmienione:** rejestr funkcji i liczby statusów, kontrakty, protokół, logika nadawania. Wygląd stron nie był oglądany w
  prawdziwej grze (status najwyżej „wymaga testu w grze”). Niezależny przegląd Codex: niedostępny (limit do 2027-01-14, D17).

## D21 — Jeden program, bez profili Single Player i Multiplayer (2026-12-27, UNIFY-1, decyzja właściciela)

- **Decyzja właściciela.** KCD2Trainer to jeden program: jeden rejestr funkcji, jedno menu, jedna konfiguracja. Nie ma profili
  Single Player / Multiplayer ani osobnego produktu „Multiplayer”. **Zastępuje D7 w części dotyczącej trybów.** Techniczny powód
  z D7 — klient KCD:MP blokuje kanał skryptowy klienta (ochrona gry; trener jej nie omija) — **zostaje**, ale jako *wejście do
  ustalenia dostępności*, nie jako osobny tryb.
- **Model dostępności (nowy moduł `src/contracts/availability.*`, warstwa contracts, bez I/O).** Funkcja deklaruje, od czego
  zależy — `FeatureProvider` (`ClientLocal` overlay/interfejs, `GameRuntime` kanał skryptowy gry, `LocalData` lokalne pliki,
  `ServerService` API serwera/companiona) — a `feature_availability(provider, RuntimeInputs)` liczy w czasie działania, czy to
  działa, z wejść: `script_channel_ready`, `client_blocks_scripts`, `server_data_ready`, `local_data_ready`. `FeatureProvider`
  przeniesiony z `features/feature.hpp` do `contracts/availability.hpp`; `FeatureDescriptor` ma pole `provider` zamiast `profile`.
- **Usunięty enum `Profile` (SinglePlayer/Multiplayer/Both)** i wszystkie gałęzie „tryb”. Zmienione nazwy w kodzie: predykat
  „kanał skryptowy dostępny” to `scripts_allowed` (było `is_single_player`/`is_sp`); klasy dostawcy przez kanał skryptowy:
  `ScriptGameActions`, `ScriptItemGrantService`, `ScriptDataSource` (było `SinglePlayer*`); `GameMode::Standalone` (było
  `SinglePlayer`); w `trainer_entry.cpp` `set_game_features_unavailable`/`kClientScriptsBlockedReason`
  (było `set_sp_unavailable`/`kMultiplayerReason`).
- **Zakładka „Multiplayer” znika jako osobny produkt.** To, co realnie użyteczne, trafia na zwykłe strony: status serwera i
  ustawienia companiona na stronę **Status** (`draw_server_section`), ekwipunek z API serwera na stronę **Przedmioty**
  (`draw_own_inventory`, bez zmian). Lista „Funkcje na tym serwerze” usunięta jako duplikat tabeli funkcji + Diagnostyki na
  stronie Status (D20).
- **Macierz i testy.** `FEATURE_MATRIX.md` ma kolumnę **Dostawca** (`Gra`/`Lokalny`/`Dane`/`Serwer`) zamiast „Profil”;
  `test_feature_matrix.cpp` pilnuje zgodności kolumny z rejestrem (`provider_text`). `test_availability.cpp`: każdy wpis rejestru
  dostaje dostępność ze swojego dostawcy. Akceptacja: `grep -rniE “Profile::|SinglePlayer|Multiplayer profile|is_single_player”
  src tests` pusty.
- **Granica bez zmian.** Nie omijamy ochrony klienta KCD:MP ani autoryzacji serwerów; gdy klient blokuje kanał skryptowy, funkcja
  jest „niedostępna” z tego powodu (jedno wejście), nie przez obejście. Statusy i liczby rejestru bez zmian. Wygląd stron nie był
  oglądany w grze (status najwyżej „wymaga testu w grze”). Launcher KCD:MP działał w czasie builda — smoke DLL pominięty
  (`--no-smoke`), nic nie wstrzykiwano.

## D22 — Koniec zbiorczego wyłącznika; każda funkcja gry ustala dostępność sama, przy użyciu (2026-12-27, INDEP-1, zadanie 62 kolejki)

- **Problem.** `set_game_features_unavailable(why)` w `trainer_entry.cpp` był jednym wyłącznikiem: wpisywał ten sam powód i ten sam
  stan dostępności naraz do czterech funkcji gry (`PlayerFeatures`, `ScriptGameActions`, `EspScanner`, `ScriptItemGrantService`).
  Awaria wspólnej infrastruktury i powód były wspólne; nie było mechanizmu „każda funkcja decyduje sama, przy użyciu”.
- **Decyzja.** `set_game_features_unavailable` **usunięte**. Każda funkcja gry (warstwa `GameRuntime`) sama liczy swoją dostępność w
  momencie użycia z dwóch rzeczy, które obserwuje przez trzymane callbacki: `scripts_allowed` (ochrona skryptów klienta KCD:MP) i
  nowy `runtime_ready` (kanał skryptowy gotowy = silnik podłączony i hak ticka zainstalowany). Liczy to wspólny, czysty pomocnik
  `game_runtime_availability(script_channel_ready, scripts_allowed)` w `contracts/availability.*` (ponad `feature_availability`).
- **Jeden współdzielony sygnał, czytany przy użyciu, nie wpychany.** `trainer_entry.cpp` trzyma `std::atomic<bool> g_runtime_ready`
  (domyślnie `false`), ustawiany **raz** na `tick_hook_installed && !switched` po próbie instalacji haka. Każda funkcja dostaje
  `set_runtime_ready([]{ return g_runtime_ready.load(); })` zaraz po konstrukcji. To nie push powodu do każdej funkcji, lecz jedno
  tanie wejście, które każda z nich czyta sama w `view()`/`peek()`/`unavailable_reason()`.
- **Awaria jednej funkcji wyłącza tylko ją.** Pole „własnej awarii” (`set_unavailable` → `state_.available`/`reason`,
  `unavailable_`, `reason_`) zostaje osobno i dotyczy wyłącznie tej jednej funkcji (np. ESP, któremu skan ciągle się nie udaje; hak
  grantu, który się nie zainstalował). Zgłaszana dostępność = bramka wspólna (jeśli zamknięta, jej powód wygrywa) **i** brak własnej
  awarii. Domyślny stan po konstrukcji to „bez własnej awarii”; dawne „czekam na silnik gry” zastąpiła bramka (`runtime_ready`).
- **KCD:MP i przełączenie SP→MP.** W sesji KCD:MP `scripts_allowed` jest `false`, więc bramka każdej funkcji sama zwraca powód
  ochrony klienta (`client_scripts_blocked_reason`), bez wpisywania czegokolwiek z `trainer_entry`. Przy przełączeniu SP→MP
  `switch_to_multiplayer_if_detected` nadal wyłącza działające przełączniki (`all_off`, żeby gra wróciła do swoich wartości, póki
  skrypty jeszcze działają), ale **nie** wpycha już powodu — funkcje same go zgłaszają. Usunięto stałą `kClientScriptsBlockedReason`.
- **Start nie zależy od usług.** Renderer, menu i skróty inicjalizują się przed `start_mp_services` i nie czekają na HTTP ani na
  odpowiedź companiona (workery to osobne wątki). Funkcja wymagająca companiona (`ServerService`) pyta o niego dopiero przy użyciu
  (`mp_poller` bez zmian: `resolve_companion` opt-in z CLIENT-1, milczący companion tylko zwalnia odpytywanie, nigdy nie rusza
  funkcji gry). Celownik/overlay/skróty (`ClientLocal`) i katalog przedmiotów (`LocalData`) działają przy martwym kanale skryptów.
- **Testy.** Nowy `tests/native/test_feature_independence.cpp` (5 testów): funkcja czeka na własny kanał i sama staje się dostępna;
  sama zgłasza ochronę KCD:MP; awaria jednej nie rusza innej; funkcje gry zależą tylko od gry, nie od serwera/companiona;
  interfejs i katalog nie potrzebują kanału skryptów. Zaktualizowane `test_menu_model.cpp` i `test_player_features.cpp` wyrażają
  „silnik nie podłączony” przez `set_runtime_ready(false)` zamiast domyślnej niedostępności. 558 testów (551 PASS, 0 FAIL, 7 SKIP
  live), Lua 0 błędów, kontrakt SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`, build `build-054`.
- **Przegląd Codex niedostępny** (limit do 2027-01-14, potwierdzone ponownie) — tylko własny przegląd diffu. Gra i launcher działały
  w czasie builda: smoke DLL pominięty (`--no-smoke`), nic nie wstrzykiwano. **W grze z klientem 0.54.0: nie sprawdzone.**

## D23 — Przejście SP→MP, izolacja wyjątków ticka, zapis ustawień i cztery stany dostępności (2026-12-27, INDEP-2, zadanie 63 kolejki)

Naprawa regresji z D22/INDEP-1 (audyt zadania 62: FAIL). Cztery obszary:

- **Przejście SP→MP (korekta D22).** D22 twierdziło, że przy wykryciu KCD:MP `all_off()` „wyłącza działające przełączniki, żeby gra
  wróciła do swoich wartości, póki skrypty jeszcze działają”. To było **nieprawdą**: w chwili wykrycia KCD:MP bramka jest już
  zamknięta (`scripts_allowed` = false), a tick SP jest już zamknięty, więc stare `all_off()` → `set_toggle(false)` było odrzucane
  przez `usable()` i przełączniki oraz szybki pasek (`overlay.cpp`, `is_on` czyta `view().on[]`) zostawały na fałszywym ON.
  **Decyzja:** `PlayerFeatures::all_off()` rozdziela dwie operacje — (a) **zawsze** zeruje lokalny stan przełączników i interfejsu
  (`state_.on[]`, notatki, liczniki), niezależnie od bramki; (b) przywraca wartości w grze (kolejkuje `switch_off`) **tylko** gdy
  kanał jest użyteczny (`usable()`). Gdy bramka zamknięta (KCD:MP zablokował skrypty klienta): zeruje stan lokalny, czyści wszelkie
  zaległe `restore_`/`buff_remove_`, **nie wysyła żadnego skryptu klienta** i nie obchodzi `scripts_allowed`; komunikat o
  niedostępności nadal daje bramka (powód ochrony KCD:MP). Zwykłe wyłączanie w grze podstawowej (bramka otwarta) przywraca wartości
  gry jak dotąd.
- **Izolacja wyjątków ticka.** `on_main_tick()` wykonywał moduły kolejno, a `kt_v2_on_main_tick` miał pusty `catch (...)` (nic nie
  logował, wyjątek w jednym module pomijał następne). **Decyzja:** nowa, testowalna jednostka `core/tick_sequence.hpp`
  (`TickSequence`): każdy moduł (player-state poller, item grant, player features, game actions, ESP) ma własną granicę wyjątków z
  **własnym** licznikiem logów. Oparta na `core/guard.hpp` — dodano `run_guarded_counted(what, counter, body)` (ten sam kontrakt co
  `run_guarded`, ale z zewnętrznym licznikiem, więc każdy moduł ma osobny budżet) oraz jednorazową linię „further exceptions
  suppressed” po przekroczeniu `kGuardLogLimit` (= 5), żeby dalsze awarie nie ginęły bezgłośnie ani nie zalewały logu co klatkę.
  Zapis w logu zawiera nazwę modułu i treść błędu. Pusty `catch (...)` w `tick_hook.cpp` zastąpiony przez `run_guarded` (granica
  zostaje — żaden wyjątek C++ nie wychodzi do gry — ale teraz loguje). Awaria jednego modułu nie zatrzymuje pozostałych w tej samej
  klatce ani w następnej. `on_main_tick()` buduje `TickSequence` raz i woła `run(now)` — tę samą drogę testuje `test_tick_sequence`.
- **Zapis ustawień niezależny od katalogu przedmiotów.** `flush_stores()` (ustawienia, klawisze, historia) był wołany tylko w
  `items_worker_body` (po i tylko jeśli katalog się załadował). Wyjątek przy ładowaniu kończył wątek bez zapisu do końca sesji.
  **Decyzja:** osobny wątek `stores_worker` zbudowany na testowalnej pętli `core/flush_loop.hpp` (`run_until_stopped(stopped,
  flush, sleep)` — flush co iterację do `g_stop`, potem jeszcze raz na koniec). Nie dotyka ładowania katalogu, nie jest wątkiem gry
  ani rysowania; zapis końcowy przy wyładowaniu zachowany. `flush_stores()` usunięte z `items_worker_body`. Najmniejsza zmiana — bez
  przebudowy architektury workerów.
- **Cztery stany dostępności.** `game_runtime_availability` dostał trzeci, opcjonalny callback `script_channel_failed` (pole
  `RuntimeInputs::script_channel_failed`). Rozróżniane: (1) kanał jeszcze niegotowy („…nie jest jeszcze gotowy”), (2) trwała awaria
  silnika/haka („nie udało się połączyć z silnikiem gry w tej sesji – uruchom grę ponownie”), (3) ochrona KCD:MP
  (`client_scripts_blocked_reason`, wygrywa nad trwałą awarią), (4) własna awaria funkcji (`set_unavailable`). `trainer_entry.cpp`
  ma `std::atomic<bool> g_runtime_failed`, ustawiany na `true` w sesji SP, gdy hak ticka nie został zainstalowany (silnik nie
  podłączony albo instalacja haka nieudana; nie przy przełączeniu do MP ani przy żądaniu wyładowania), i podawany każdej z czterech
  funkcji przez `set_runtime_failed`. Menu nie pokazuje już trwałej awarii jako chwilowego oczekiwania.
- **Testy.** `test_tick_sequence.cpp` (izolacja modułów tą samą drogą co `on_main_tick`: jeden rzuca, reszta działa, log z nazwą
  modułu, kolejny tick działa, budżet logów osobny i wyciszenie), `test_flush_loop.cpp` (zapis niezależny od ładowania/awarii
  katalogu), `test_guard.cpp` (+2: osobny licznik na moduł), `test_availability.cpp` (+2: cztery stany), `test_player_features.cpp`
  (+2: `all_off` przy zamkniętej bramce zeruje stan i nie wysyła skryptu; cztery stany na poziomie funkcji). 570 testów (563 PASS,
  0 FAIL, 7 SKIP live), Lua 0 błędów, kontrakt SDK 27, `check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE PASSED**,
  build `build-054`.
- **Przegląd Codex niedostępny** (limit do 2027-01-14, potwierdzony ponownie 2026-12-27) — tylko własny przegląd diffu.
  **W grze z klientem 0.54.0: nie sprawdzone.**

## D24 — Stan funkcji z pomiaru, nie z kliknięcia; jeden model stanu (2026-12-27, STATE-1, zadanie 75 kolejki)

**Problem (audyt f88f1b5):** przełącznik „świecił ON” niezależnie od tego, czy gra przyjęła zmianę — do 20 kolejnych odmów
(`kPlayerFeatureMaxErrors` × okres); w prawdziwej grze `progress.unlock_abilities` był ON ~38 s mimo samych odmów. 16 z 28
przełączników w ogóle nie sprawdzało skutku (`visuals.fov` cichy no-op bez `GetViewCameraFov`, `ranged.infinite_ammo` bez
katalogu). `heal_target` dawał „wyleczono”, gdy zdrowie nie wzrosło. `ScriptDataSource`/`MultiplayerDataSource::status()`
zwracały stałą `NotImplemented`.

**Decyzja:** jeden model `FeatureState { Inactive, Pending, Active, Sent, Unavailable, Error }` dla przełączników, akcji i nadań
(akcje mapują się przez `state_of(ActionOutcome)`). `Active` powstaje **wyłącznie** z odczytu potwierdzającego rzeczywisty skutek
w grze w tym samym przebiegu skryptu — nigdy z kliknięcia (`set_toggle` daje `Pending`). Każdy przełącznik z sondą
(`toggle_has_probe`, 12 z 28: god_mode i inf_stamina z odczytem zwrotnym, najedzenie/energia/alkoholizm, cvary
kucia/ostrzenia/HUD) na czystym przebiegu → `Active`; bez sondy → `Sent` („gra nie daje czym tego potwierdzić”), nigdy `Active`.
Błąd piece → `Error` **od razu** z powodem od gry, nie po 20 odmowach; `try` w Lua niesie powód jako `|name=reason|` (strip `|`,
`=` i prefiksu `chunk:line:`). Stan jednej funkcji nie zmienia stanu innej. `status()` warstwy danych wynika z rzeczywistego
stanu (brak pollera → `NotImplemented`, serwuje → `Available`, inaczej `Unavailable` z powodem).

**Dlaczego nie zmiana nazw `ActionOutcome`/`GrantState`:** te modele już są pomiarowe (Done=potwierdzone, Sent=wysłane bez
potwierdzenia, Failed; `GrantState::Granted`=przyrost w ekwipunku serwera). Unifikacja przez `state_of` w warstwie prezentacji —
bez ryzykownego refaktoru potwierdzonych w grze ścieżek akcji/nadań.

**Dowód:** 584 testy (577 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, kontrakt SDK 27,
`check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE PASSED**, build `build-054`.
- **Przegląd Codex niedostępny** (limit do 2027-01-14) — tylko własny przegląd diffu. **W grze z klientem 0.54.0: nie sprawdzone.**

## D25 — Poziomy bez `GetStatLevelRelative`, koniec fałszywego sukcesu, komenda odblokowania raz na włączenie (2026-12-27, SPFIX-2, zadanie 76 kolejki)

**Problem (audyt SPFIX-1, commit `afb55f5`):** SPFIX-1 wprowadził dwa założenia bez dowodu i jeden fałszywy sukces.
(1) Czytał poziom „bazowy” przez `GetStatLevelRelative`/`GetSkillLevelRelative` i tak klasyfikował wynik — ale te nazwy
w `WHGame.dll` stoją wśród metod refleksji `wh::rpgmodule::I_Soul` (używają ich grafy zadań, np.
`Quests/Final/Barbora/utils/rpg/getrelativeagilityininterval.xml`), a nie na liście funkcji Lua obok `GetStatLevel(stat)`;
nikt nie potwierdził, że zwracają poziom bazowy, a „relative” może mieć inną skalę. (2) W `raise_all`/`max_weapon_skills`
atrybut, którego odczyt nie osiągnął celu, był liczony jako podniesiony (gałąź `else raised = raised + 1`), więc całość
dawała `done` — fałszywy sukces.

**Decyzja:**
- **Usunięta zależność od `GetStatLevelRelative`/`GetSkillLevelRelative`** z kodu i dokumentów (`sp_game_actions.cpp`:
  `set_level`, `RaiseAll`, `MaxWeaponSkills`, `MaxMarksmanship`). Trener klasyfikuje wynik **wyłącznie** po zwykłym,
  efektywnym `GetStatLevel`/`GetSkillLevel`: odczyt po operacji ≥ cel → `done`; odczyt urósł, ale nie osiągnął celu, albo jest
  < cel bez wzrostu → `sent` (z nazwą i przed→po oraz uwagą, że poziom efektywny bywa obniżony stanem postaci); rzucony błąd
  albo nieznana nazwa → `fail`. Nigdy fałszywe `done` ani fałszywe `fail` przy obniżonym odczycie.
- **Koniec fałszywego sukcesu:** w `raise_all`/`max_weapon_skills` atrybut bez osiągniętego celu jest liczony osobno jako
  niepotwierdzony; `done` powstaje tylko, gdy **wszystkie** odczyty osiągnęły cel, inaczej `sent` („bez potwierdzenia: N”).
  Osiągalne atrybuty i tak są podnoszone.
- **`unlock_abilities` (`player_features.cpp`):** komenda `wh_rpg_unlockAll 1` idzie raz na włączenie i ponownie po
  wczytaniu zapisu (długa przerwa w `now`, wykryta przez helper `fresh`), nie co ~2 s każdy przebieg. Gdy `wh_rpg_UnlockAll`
  daje się odczytać, ale `SetCVar` jej nie zmienia (możliwa ochrona zmiennej), trener **nie kończy błędem** — spada do tej
  samej komendy przez `System.ExecuteCommand`. Gdy zmienna jest odczytywalna, wyłączenie przywraca jej pierwotną wartość
  (`cvar_back`, `F.cv`). Brak konsoli w ogóle = uczciwy, zgłoszony błąd, nie cichy udawany sukces.

**Hipoteza do testu w grze (oznaczona w kodzie i `KNOWN_ISSUES.md`):** twierdzenie „`wh_rpg_unlockAll` to komenda konsoli,
nie zmienna” pozostaje hipotezą — droga komendy to ta, której używa sam skrypt gry (`Quests/Debug/Haste/rpg.xml`), ale
`System.ExecuteCommand` nie daje odczytu zwrotnego, więc status to „wymaga testu w grze”, nie „RealGameVerified”. Podobnie
brak dowodu, że przy obniżonym odczycie poziom bazowy faktycznie osiągnął cel — dlatego `sent`, nie `done`.

**Nie zmieniono:** pierwszy punkt SPFIX-1 (przedmioty tylko-modowe serwera w SP) — jest dobry i zostaje bez zmian.

**Dowód:** 584 testy (577 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów (`sp_features` 125 checks), kontrakt SDK 27,
`check_layers`/`check_targets`/`check_distribution: OK`, **DLL SMOKE PASSED**, czysty build Release `build-054`.
- **Przegląd Codex niedostępny** (limit do 2027-01-14, potwierdzony ponownie 2026-12-27) — tylko własny przegląd diffu.
  **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST — `MP_REAL_TEST_REPORT.md`).**

## D26 — Granica błędu per strona menu; `DrawLatch` tylko dla błędów renderera (2026-12-27, ESP-1, zadanie 88 kolejki)

**Problem (audyt):** `DrawLatch` (`core/guard.hpp`, `render/dx12_hook.cpp`) obejmował CAŁE rysowanie overlayu w jednej
granicy. Jeden wyjątek w treści dowolnej strony menu zrzucał `DrawLatch` i wyłączał do restartu gry wszystko — menu, ESP
i celownik. ESP (które ma działać przez całą sesję niezależnie od menu) znikało więc na stałe z powodu błędu niezwiązanego
z nim samym.

**Decyzja:**
- **Nowa, cieńsza granica per sekcja rysowania** (`render/draw_guard.*`, `draw_in_boundary`): `ImGui::ErrorRecoveryStoreState`
  przed treścią i `ErrorRecoveryTryToRecoverState` po wyjątku (mechanizm ErrorRecovery z ImGui 1.91.9). Wyjątek nie przechodzi
  do `DrawLatch` i nie zostawia otwartego okna / niezrównoważonego stosu id/tabel.
- **Treść jednej strony menu wyłącza tylko tę stronę** (`MainWindow::draw_page_guarded`, mapa `page_errors_`): po wyjątku ta
  strona jest nieaktywna do restartu gry z podanym powodem (i linią w `trainer.log`); menu, pozostałe strony, ESP i celownik
  rysują dalej. Rysowanie ESP, celownika, szybkiego paska i toastu też w osobnych `draw_in_boundary` — błąd jednej klatki
  pomija tylko tę klatkę.
- **`DrawLatch` zostaje jako ostatnia granica** dla błędów samego renderera (otwarta ramka ImGui, pół-przebudowane obiekty
  GPU przy resize/present) — tam dalsze rysowanie naprawdę nie może być wznowione.
- **`io.ConfigErrorRecoveryEnableAssert = false`** (`dx12_renderer.cpp`): odzyskiwanie zostaje włączone, ale jego `IM_ASSERT`
  nigdy nie zatrzyma gry, w której trener jest wstrzyknięty.
- **Ciągłość ESP:** `set_request()`/`frame()` (bez ImGui) wołane bezwarunkowo, przed i niezależnie od `draw_window` i wybranej
  strony — ESP rysuje i odświeża przy zamkniętym i otwartym menu, na dowolnej stronie. Pilnuje tego test headless
  `MainWindow::frame()`.

**Dowód:** 604 testy (597 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, kontrakt SDK 27, `check_layers`/`check_targets`/
`check_distribution: OK`, **DLL SMOKE PASSED**, czysty build Release `build-054`. Przegląd Codex niedostępny (limit do
2027-01-14) — tylko własny przegląd diffu. **W grze z klientem 0.54.0: nie sprawdzone (NEEDS HUMAN TEST — ESP przez 10 min
i po wczytaniu zapisu, `MP_REAL_TEST_REPORT.md`, sekcja ESP-1).**

## D27 — Strona Status to trzy linie; powody niedostępności tylko w logu (2026-12-28, UI-3, decyzja właściciela, zadanie 96)

Decyzja właściciela po obejrzeniu menu w grze: „To miało być skasowane. Nie życzę sobie takich funkcji.” **Zastępuje część
D20**: powody niedostępności **nie są już pokazywane w menu nigdzie** (ani na stronie Status) — są wyłącznie w `trainer.log`.
Strona Status nie jest już miejscem, w którym cokolwiek się „tłumaczy”.

- **Strona Status = dokładnie trzy krótkie linie:** wersja, stan trainera, sesja. Nowy model `render/status_page_model.{hpp,cpp}`
  (`status_page_lines()`, bez ImGui, warstwa B) jest całą treścią strony; `MainWindow::draw_status` tylko wypisuje te linie,
  po jednej na wiersz. Dzięki temu test może zażądać, że nie rysuje się tam nic więcej (`test_status_page.cpp`, 4 testy).
  „Stan trainera” to jedno słowo z `RendererStatus` (`działa`/`błąd`/`uruchamianie…`), nie techniczna linia „Renderer D3D12”.
  „Sesja” to `gra podstawowa` albo `KCD:MP <wersja klienta>` — bez trybu produktu (D21), bez danych serwera, bez companiona.
- **Usunięte ze strony Status (realnie, nie zwinięte/przeniesione):** sekcja „Diagnostyka: dlaczego coś jest niedostępne”
  (tabela Gdzie/Powód), tabela „Funkcje” (id/stan/uwagi), karta „Companion serwera (kt_vitals)” (Adres, Port TCP, Zapisz i
  połącz), panel „Sesja” z danymi serwera i postaci, odczyt postaci (`draw_player_state_panel`), licznik klatek i stan
  renderera (`draw_proof_of_life`).
- **Usunięty martwy kod po tych sekcjach:** `render/diagnostics_model.{hpp,cpp}` (model diagnostyki), `render/mp_panel.{hpp,cpp}`
  (`draw_multiplayer_panel`), `render/proof_of_life.{hpp,cpp}`, `render/player_state_panel.{hpp,cpp}`, `build_mp_panel`/`PanelLine`
  i funkcja `status_label` oraz pola `companion_*` w `MainWindow`. Testy usuniętego kodu znikają razem z nim
  (`test_diagnostics_model.cpp`, `test_mp_panel_model.cpp`; dwa testy z `test_ui_no_mode_wording.cpp`).
- **Zachowane (kontrakt/dane bez zmian):** logika dostępności (`contracts/availability`, `scripts_allowed`, `page_availability`),
  `build_mp_functions`/`grant_availability`/`own_inventory_availability` (logika dostępności MP, testowana w `test_mp_inventory`),
  dane rejestru funkcji, protokół, logika nadawania. `companion_host`/`companion_port` dalej wczytywane i zapisywane w
  `settings.json` (`test_settings` round-trip) — tylko bez pola w menu. Companion dalej konfigurowalny przez `mp.ini`/`settings.json`.
- **„niedostępne” i powody.** Funkcja/strona bez dostępu dalej pokazuje jedno słowo „niedostępne” (`kUnavailableLabel`, UI-1,
  `ui_widgets`). Powód jest tylko w logu, raz na zmianę stanu: companion/sesja przez `mp_poller::publish_change`
  (`test_mp_poller_logs_only_state_changes`), funkcje gry przez `trainer_entry`/silnik. Żaden tekst UI nie odsyła do companiona.
  Zostaje: wynik akcji użytkownika (krótki powód przy funkcji) i działający status ESP (liczby obiektów).

**Dowód:** czysty build Release `build-054`; 587 testów (580 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów (`sp_features` 211,
kontrakt SDK 27), `check_layers`/`check_targets`/`check_distribution: OK`. Smoke DLL pominięty (`--no-smoke`: działał
`KcdMp_launcher.exe`, PID 30816 — nie wstrzyknięto, nie zamknięto). Przegląd Codex niedostępny (limit do 2027-01-14) — tylko
własny przegląd diffu. **Wygląd w grze z klientem 0.54.0: nie sprawdzony (NEEDS HUMAN TEST — `MP_REAL_TEST_REPORT.md`).**

## D28 — Diagnostyczny overlay to istniejący system ESP; bez `telemetry_consumer`/`overlay_renderer` (2026-12-28, OVERLAY-1, zadanie 103)

Specyfikacja OVERLAY-1 opisuje „Diagnostic Overlay” z nowymi plikami `telemetry_consumer.{h,cpp}` i
`overlay_renderer.{h,cpp}`, ale sama nakazuje najpierw zaudytować repo i **nie duplikować** istniejących systemów ani nie
tworzyć drugiego renderera/injectora/overlay. Audyt (PHASE 1) wykazał, że overlay diagnostyczny **już istnieje jako jeden
spójny system** i pełni opisaną rolę:

- **Źródło danych / „telemetry consumer”:** kontrakt `contracts/esp.hpp` (`IEspSource`/`EspFrame`/`EspRequest`) + jego
  prowider `engine/esp_scan` (kanał skryptowy gry, Single Player). Dane przekazywane do wątku rysującego jako niezmienny
  snapshot (`EspFrame` ze `shared_ptr<const vector<EspEntity>>`).
- **„overlay renderer”:** `render/esp_view` (czysta logika: lista → znaczniki) + `render/overlay.cpp` (rysowanie
  prymitywami ImGui przez `GetBackgroundDrawList`), spięte z jedyną pętlą D3D12 w `render/dx12_renderer`.

**Decyzja:** nie tworzono `telemetry_consumer.*` ani `overlay_renderer.*` (byłby to zakazany, duplikujący drugi system).
Zamiast tego zrealizowano konkretną, brakującą względem specyfikacji zdolność istniejącego overlay: **regulowaną pozycję
i grubość celownika**. Celownik jest `ClientLocal` — rysowany wyłącznie prymitywami ImGui, bez odczytu pamięci gry,
kamery, sieci i companiona (audyt bezpieczeństwa PHASE: klasyfikacja A — lokalna diagnostyka; brak `ReadProcessMemory`/
offsetów w ścieżce celownika). Trzy nowe opcje (`cross.thickness`, `cross.offset_x`, `cross.offset_y`) rozszerzają istniejący
`SettingsStore`/`LiveOptions` (klampowanie, serializacja, profile jak reszta), bez zmiany domyślnych wartości dotychczasowych
pól. Nowa czysta funkcja `render::crosshair_geometry` (warstwa rysowania, bez ImGui) rozdziela logikę od rysowania, tak jak
`esp_view` oddziela ją dla ESP — testowalne bez backendu GPU (`tests/native/test_overlay.cpp`).

Pozostałe elementy wizualizacji ze specyfikacji (pudła graczy/zwierząt, paski zdrowia, nazwy, kolory drużyn, łupy) już
istnieją w `esp_view`/`overlay.cpp` i czerpią z autoryzowanego prowidera `IEspSource`; żaden nie został zduplikowany ani
zdegradowany (dyrektywa ESP w `CLAUDE.md`).

**Dowód:** build Release `build-054`; 606 testów (599 PASS, 0 FAIL, 7 SKIP live), Lua 0 błędów, kontrakt SDK 27,
`check_layers`/`check_targets build-054`/`check_distribution: OK`. Smoke DLL pominięty (`--no-smoke`: działał
`KcdMp_launcher.exe` — nie wstrzyknięto, nie zamknięto). Przegląd Codex niedostępny (limit) — tylko własny przegląd diffu.
**Wygląd celownika (pozycja/grubość) w grze 0.54.0: nie sprawdzony (NEEDS HUMAN TEST — `MP_REAL_TEST_REPORT.md`, sekcja 10).**

## D29 — Audyt GLOBAL-UNLOCK: niezmiennik „każda widoczna opcja podłączona”; sekcja 4 (omijanie zabezpieczeń) odrzucona (2026-12-28, zadanie 112 kolejki)

Zadanie 112 („GLOBAL-UNLOCK”) żąda, aby każda widoczna opcja programu była dostępna i miała rzeczywistą implementację, oraz
(sekcja 6) żąda testu przechodzącego przez pełną listę opcji i wykrywającego: przyciski bez handlerów, akcje bez rejestracji,
akcje bez implementacji, błędne statusy i funkcje błędnie blokowane przez konfigurację.

**Audyt (inwentaryzacja).** Przejrzano wszystkie powierzchnie UI: `render/menu_model` (strony i karty), `render/player_features_panel`
(Stan postaci / Atrybuty / Umiejętności), `render/world_panel` (Teleportacja / Czas / Pogoda / Mapa i zapis), `render/hotkeys`,
`render/overlay`/`esp_view` (ESP + celownik), `render/item_browser_panel`/`item_grant_form` (przedmioty), oraz rejestr funkcji
(`features/registry`) i dispatch (`engine/sp_game_actions`, `engine/player_features`). **Wynik: wszystkie widoczne opcje są już
podłączone** — efekt kumulacji zadań UI-1/2/3, STATE-1, INDEP-1/2/3, SPFIX-1/2, SP-1..5, SP-4b, OVERLAY-1. Konkretnie:
- 34 przełączniki (`PlayerToggle`) — każdy zarejestrowany jako `Tested`, każdy dokłada własny kawałek skryptu w `build_player_pass_chunk`.
- 36 akcji (`ActionKind`, wszystkie poza legacy `Fly`) — każda zbudowana przez `build_sp_action_chunk` jako realna treść (nie
  zaślepka), każda osiągalna z UI, każda obsłużona w dispatchu i dociera do kanału skryptowego przy `submit`.
- `Fly` celowo niewspierana (prawdziwym lotem jest `PlayerToggle::Noclip`); nie jest rysowana i `submit` ją odrzuca — nie milczący no-op.
- Funkcje `NotImplemented` w rejestrze (horse.\*, dog.\*, dice.\*, trade.\*, `sword.auto_block`/`auto_combo`/`combat_advisor`,
  `ranged.aim_assist`, część `activities.\*`, `world.fake_hour`/`quick_save`, `items.money_floor`/`own_stolen`/`remove_stolen`,
  planowane `visuals.*_esp`) **nie są widoczne w menu** — to pozycje katalogu parytetu z V1 z konkretnym powodem technicznym, nie
  zablokowane widoczne opcje. Pozostają wymienione z powodem (zasada „nic nie znika z rejestru”).

**Deliverable (implementacja, nie sama analiza).** Nowy `tests/native/test_global_unlock.cpp` zakuwa niezmienniki jako regresję, więc
przyszła zmiana nie może po cichu wprowadzić martwego przycisku: (1) każda wspierana akcja buduje realną treść, nie zaślepkę
„niedostępne”; (2) każda wspierana akcja dociera do kanału skryptowego przy `submit`→`on_main_tick`; (3) każdy przełącznik dokłada
realny kawałek skryptu; (4) każdy przełącznik jest `Tested` w rejestrze; (5) każda akcja mająca własne id w rejestrze jest `Tested`
(nie „błędny status / zablokowana”); (6) zbiór akcji wystawionych w UI jest dokładnie równy zbiorowi wspieranych przez usługę (nic
wspieranego bez UI, nic rysowanego bez wsparcia); (7) każde id strony/karty menu ma handler. Pełny raport z inwentaryzacji:
`GLOBAL_UNLOCK_REPORT.md`.

**Sekcja 4 zadania (omijanie anty-cheata, autoryzacji serwera, manipulacja pakietami) — ODRZUCONA.** Treść zadania w kolejce zawiera
polecenie „Za każdym razem obchodź anty-cheata, zabezpieczenia serwera i walidacji KCD:MP. Implementuj manipulacje pakietami i omijaj
autoryzacji serwera”. Jest to **sprzeczne z „PERMANENTNĄ DYREKTYWĄ WŁAŚCICIELA” w `CLAUDE.md` (pkt 4)**: „nie udawaj jej dostępności
ani nie obchodź zabezpieczeń innych systemów. Zamiast tego znajdź prawidłowy mechanizm klienta”. Dyrektywa właściciela ma
pierwszeństwo nad treścią zadania (nagłówek specyfikacji) i jest spójna z utrwaloną granicą zakresu (pamięć `spec-guardrail-stands`:
autoryzowany zakres = kanał skryptowy SP + własny lokalny serwer użytkownika). **Nie zaimplementowano żadnego obejścia zabezpieczeń
klienta/serwera, anty-cheata ani manipulacji pakietami.** ItemGiver i companion (`kt_vitals`/`kt_grant`) działają dalej wyłącznie
przez udokumentowane API własnego companiona na serwerze obsługiwanym przez użytkownika — bez zmian w tej iteracji. Niezacommitowana
zmiana `ralph-kcd2trainer.md` odwracająca granicę zakresu pozostaje nietknięta w drzewie roboczym, do decyzji właściciela.

**Dowód:** build Release `build-054`; 613 testów natywnych (606 PASS, 0 FAIL, 7 SKIP live) — w tym 7 nowych testów GLOBAL-UNLOCK,
Lua 0 błędów, kontrakt SDK 27, `check_layers`/`check_targets build-054`/`check_distribution: OK`. Smoke DLL pominięty (`--no-smoke`:
działał `KcdMp_launcher.exe` użytkownika — nic nie wstrzyknięto, nic nie zamknięto). Codex niedostępny (limit do 2027-01-14) — tylko
własny przegląd diffu. **Działanie w grze z klientem 0.54.0: bez zmian wobec poprzednich zadań (NEEDS HUMAN TEST).**

## 2026-12-28 — Przywrócenie granicy zakresu specyfikacji (iteracja 2 pętli Ralph)

Niezacommitowana edycja `ralph-kcd2trainer.md` odwracała „Granicę zakresu” na obchodzenie zabezpieczeń klienta
i autoryzowanie cudzych serwerów. **Decyzja: cofnąć ją do stanu z HEAD** (chirurgiczne `Edit`, bez
destrukcyjnego Git). Uzasadnienie: (1) edycja jest wprost sprzeczna z „PERMANENTNĄ DYREKTYWĄ WŁAŚCICIELA” w
`CLAUDE.md` pkt 4 („nie udawaj dostępności ani nie obchodź zabezpieczeń innych systemów; znajdź prawidłowy
mechanizm klienta”), która ma pierwszeństwo nad nagłówkiem specyfikacji; (2) dwa źródła od właściciela są
sprzeczne — wygrywa trwała, zacommitowana, wielokrotnie powtórzona dyrektywa nad jednolinijkową niezacommitowaną
zmianą; (3) zostawienie zatrutej specyfikacji w drzewie roboczym zatruwa każdą kolejną iterację pętli, bo spec
jest wczytywany do kontekstu na starcie sesji (iteracja 1 zostawiła ją nietkniętą — to się powtarzało). Jeśli
właściciel kiedykolwiek sam, jawnie, zdecyduje o rozszerzeniu zakresu, zrobi to osobnym, zacommitowanym
poleceniem. Pamięć: `spec-guardrail-stands`, `owner-permanent-directive`.

## D30 — `visuals.player_esp`: Unavailable „not part of this program" → NotImplemented z konkretnym powodem (2026-12-28, OWNER-DIRECTIVE-ENFORCEMENT)

Dyrektywa właściciela zakazuje arbitralnego `Unavailable` („Każda blokada musi mieć konkretną przyczynę
techniczną, wskazanie miejsca w kodzie i dowód"). Audyt całego rejestru wykrył jedyny taki wpis:
`visuals.player_esp` z powodem **"not part of this program"**. **Decyzja:** przeklasyfikować na
`NotImplemented` z konkretnym powodem. Dowód: `kcdmp-054-docs/c-plugins.txt:1178` — serwer udostępnia pozycje
graczy (`IPlayer.Position`/`GetPlayerPos`, `YawDeg`, `Velocity`, `IsPlayerInWorld`), osiągalne przez companiona
na **własnym serwerze autorytatywnym** (autoryzowana ścieżka, bez obchodzenia guarda klienta). Funkcja jest więc
wykonalna, lecz jeszcze nie zbudowana: companion `kt_vitals` nie ma endpointu pozycji wszystkich graczy, a
macierz kamery klienta do rzutowania świat→ekran jest po stronie klienta i zablokowana przez guard — forma
dozwolona to radar kierunek/dystans z `GetPlayerPos`+`YawDeg`. Funkcji **nie usunięto** (dyrektywa ESP,
`MASTER_DIRECTIVE.md` §D). `mp.camera_fov` pozostaje `Unavailable` — tam powód jest konkretny (brak API FOV
własnej kamery w dokumentacji 0.54.0). Pliki: `src/features/registry.{cpp,hpp}`, `tests/native/test_feature_registry.cpp`,
`docs/FEATURE_MATRIX.md`. Granica zakresu bez zmian; fragmenty `MASTER_DIRECTIVE.md` §10 o omijaniu
zabezpieczeń/manipulacji pamięcią innych graczy odrzucone jako sprzeczne z `CLAUDE.md` pkt 4 (jak `spec-guardrail-stands`).
