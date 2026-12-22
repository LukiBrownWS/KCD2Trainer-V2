---
name: v1-reference-porting
description: Use whenever comparing KCD2Trainer-V2 against KCD2Trainer-SP (V1) to find out how a working V1 mechanism actually works, before building a new, untested approach in V2 from scratch. Also use before claiming a V2 mechanism "should" work the way a similar-looking V1 one does, without having actually read V1's code first.
---

# Port z V1 do V2 - procedura

V1 = `C:\Users\lukib\Documents\KCD2Trainer-SP`, ukończony, działający trainer 1.0.0.
**V1 jest wyłącznie źródłem referencyjnym. Nigdy go nie edytuj, nie formatuj, nie commituj, nie
zmieniaj niezacommitowanej pracy użytkownika tam. Wolno go wyłącznie czytać.**

## Zasada numer jeden

**Nie buduj kolejnego autorskiego rozwiązania problemu, który V1 już rozwiązał, dopóki nie
przeczytałeś, jak dokładnie V1 to robi.** Jeśli coś działa w V1 a nie działa w V2, pierwszym krokiem
jest zawsze przeczytanie V1, nie zgadywanie nowego podejścia w V2.

## Jak analizować działający mechanizm w V1

1. Znajdź plik odpowiedzialny - nie szukaj tylko po nazwie funkcji ("MouseCapture" może się nazywać
   zupełnie inaczej). Grepuj po API systemowym, którego mechanizm musiałby użyć (`WndProc`,
   `SetForegroundWindow`, `ClipCursor`, `GetAsyncKeyState`, `GetRawInputData`, `WM_MOUSEMOVE`, ...),
   nie po nazwach koncepcyjnych.
2. Przeczytaj CAŁY przepływ, nie tylko funkcję, która "wygląda" na odpowiedzialną. Sprawdź, co woła
   tę funkcję, co ona woła, i w jakim porządku względem reszty pętli/wątku.
3. Sprawdź `git log --follow` dla tego pliku - jeśli jest historia iteracji (nie tylko jeden baseline
   commit), starsze wersje mogą pokazać PODEJŚCIA KTÓRE NIE ZADZIAŁAŁY zanim mechanizm osiągnął
   obecną formę - to samo w sobie jest wiedzą wartą zapisania (patrz `input-capture-debugging`).
4. Zadaj sobie wprost: "czy ten mechanizm działa dlatego, że V1 ma coś, czego architektura V2 nie ma
   wcale (inny wątek, inne okno, inne urządzenie graficzne)?" Jeśli tak - to jest różnica
   architektoniczna do zaadresowania (krok 6), nie szczegół implementacyjny do skopiowania.

## Jak identyfikować zależności mechanizmu

Dla każdego API/wywołania w znalezionym mechanizmie, zapytaj: od czego to zależy w V1 (jakie inne
okno, wątek, stan), i czy V2 ma odpowiednik tej zależności, czy musi go dopiero stworzyć.

## Jak przenosić funkcjonalność - bez bezmyślnego kopiowania

- Przenoś **koncepcję mechanizmu**, nie linijki kodu 1:1, jeśli architektury się różnią (prawie
  zawsze się różnią - V1 i V2 mają fundamentalnie inne podejście do renderowania nakładki, patrz
  `docs/V1_V2_COMPARISON.md`).
- Jeśli V1 opiera się na czymś, czego V2 architektura nie ma (własne okno, osobny wątek, osobne
  urządzenie graficzne) - nie buduj całej brakującej infrastruktury V1 w V2 tylko po to, żeby
  skopiować jeden mechanizm. Zbuduj minimalny odpowiednik potrzebny wyłącznie dla tego mechanizmu.
- Jeśli V2 ma architektoniczne ryzyko, którego V1 nigdy nie miało (np. V2 hookuje realny swap chain
  gry - ryzyko exclusive fullscreen przy pewnych operacjach - którego V1 nigdy nie dotyka, bo ma
  całkowicie osobne urządzenie/okno), zaadresuj to ryzyko jako DODATKOWY krok, nie pomijaj go tylko
  dlatego że V1 go nie potrzebował.

## Jak weryfikować zgodność zachowania po porcie

Sam port skompilowanego kodu nie jest dowodem, że zachowanie jest zgodne z V1 - V1 i V2 różnią się
architektonicznie na tyle, że identyczny kod może mieć inny efekt w innym kontekście wątkowym/
renderowania. Weryfikacja = realny test w grze, dokładnie tak samo jak dla każdej innej zmiany w V2
(patrz skill `testing-and-release`) - nigdy sama kompilacja/testy jednostkowe.

## Przykład już wykonanego portu: most skryptowy Lua + hook wątku głównego (Stage 2B, 2026-12-22)

Większość pozostałych 104 pozycji Feature Registry (poza `player.state_panel`) będzie
potrzebować DOKŁADNIE tego samego mostu do silnika gry co ta pierwsza funkcja - V1 realizuje
prawie każdą funkcję gameplay przez ten sam wzorzec (Lua + kanał cvar). Zanim zbudujesz COKOLWIEK
nowego do wołania silnika gry, sprawdź, czy `src/engine/game_engine.*`/`tick_hook.*`/
`player_state_poll.*` już nie wystarczają (patrz skill `kcd2trainer-architecture`, sekcja "most
skryptowy Lua").

**Mapowanie V1 -> V2 (co przeniesiono, 1:1 koncepcyjnie):**
- `KCD2Trainer-SP/src/trainer/core/game.cpp`'s `Game` klasa (attach/exec_lua/kanał kt_out) ->
  `src/engine/game_engine.cpp`'s `GameEngine`, zbudowana NA bazie już istniejących funkcji
  `src/engine/genv.cpp` (zero duplikacji wykrywania `gEnv`/vtable - to już było w V2 od
  wcześniejszego etapu, tylko nieużywane przez żadną funkcję).
- `KCD2Trainer-SP/src/trainer/core/hook.cpp`'s hook `CharacterManager::Update` (tryb vtable-slot)
  -> `src/engine/tick_hook.cpp` + port `src/engine/tick_trampoline.S` (ta sama asemblerowa
  trampolina x86-64, zmienione tylko nazwy symboli `kt_v2_*` dla higieny, mimo że to osobne
  binaria/procesy).
- `KCD2Trainer-SP/src/trainer/core/bridge.cpp`'s `Bridge::main_tick()` -> **NIE przeniesiono 1:1**.
  V1-owy `Bridge` to pełna maszyna stanów boot + kolejka żądań z budżetem 4ms/klatkę, bo V1 ma
  WIELE jednoczesnych funkcji wywołujących Lua. Dla pierwszej funkcji V2 ta złożoność była
  niepotrzebna (YAGNI) - `PlayerStatePoller::poll_if_due()` to zwykłe throttlowane wywołanie
  bezpośrednio z callbacku tick-hooka, bez kolejki/budżetu. **Jeśli/gdy kolejna funkcja
  gameplay doda DRUGIE źródło periodycznych zapytań Lua na tym samym wątku, wtedy (nie wcześniej)
  rozważ, czy potrzebna jest wspólna kolejka z budżetem czasowym jak w V1-owym Bridge** - nie buduj
  jej teraz "na zapas".

**Co V1 ma, a CELOWO nie przeniesiono (udokumentowany, świadomy kompromis zakresu, nie
przeoczenie):** V1-owy `hook.cpp`'s fallback `Mode::WindowMessage` (subclassing okna gry +
własny zarejestrowany komunikat, na wypadek gdyby patch vtable się nie udał). Pominięty w
pierwszym wycinku Stage 2B - patrz `docs/KNOWN_ISSUES.md`. Jeśli przyszła sesja odkryje, że patch
vtable faktycznie zawodzi w praktyce (nie tylko teoretycznie), to jest dokładnie ten fallback do
sportowania, nie nowy mechanizm od zera.

**Nowa wiedza o API Lua KCD2, odkryta przy tym porcie (przyda się każdej kolejnej funkcji
używającej tego mostu):** `player.soul:GetState(name)`/`SetState(name, value)` dla `'health'`,
`'stamina'`, `'hunger'`, `'exhaust'`, `'alcoholism'` (potwierdzone w realnym, szytym kodzie V1,
`lua/runtime/10_player.lua`). `SetState` ma niezależne od V1 potwierdzenie zewnętrzne (publiczna
strona kodów konsolowych KCD2); `GetState` - NIE ma, traktuj jako hipotezę z realnego kodu V1, nie
jako fakt, dopóki realna gra nie potwierdzi. Pełne uzasadnienie: `docs/DECISIONS.md` D6.

## Gdzie zapisać wynik

- `docs/V1_V2_COMPARISON.md` - mechanizm V1, co przeniesiono, co wymagało adaptacji, dlaczego.
- `docs/DECISIONS.md` - decyzja architektoniczna portu i jej uzasadnienie.
- `docs/WORKLOG.md` - wpis chronologiczny tej konkretnej rundy pracy.
