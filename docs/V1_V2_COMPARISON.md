# V1_V2_COMPARISON.md — porównanie mechanizmów wejścia V1/V2

V1 = `C:\Users\lukib\Documents\KCD2Trainer-SP` (referencyjny, NIGDY nie modyfikować).
Audyt wykonany 2026-12-21. Źródła: `src/trainer/overlay/overlay.cpp`, `src/trainer/core/app.cpp`
(tylko odczyt).

## Architektura renderowania — fundamentalnie różna

| | V1 | V2 |
|---|---|---|
| Okno | własne, osobne (`WS_EX_LAYERED\|WS_EX_TOPMOST\|WS_EX_TOOLWINDOW`), nad oknem gry | to samo okno co gra (realny `OutputWindow` swap chaina) |
| Urządzenie graficzne | własne D3D11, kompozycja przez `UpdateLayeredWindow` (per-pixel alpha) | hook `IDXGISwapChain::Present` gry, rysowanie bezpośrednio do jej backbuffera D3D12 |
| Pętla | własny wątek, własna pętla komunikatów (`PeekMessageW`/`DispatchMessageW`), rysuje co klatkę niezależnie od gry | rysowanie w callbacku `on_before_present`, zsynchronizowane z Present gry |
| Otwieranie/zamykanie menu | odpytywanie `GetAsyncKeyState` w pętli overlay (nie WndProc) | `WM_KEYDOWN`/`WM_KEYUP` przez WndProc subclass (`MenuToggle::on_key`) |
| Pozycja/przyciski myszy dla ImGui (gdy menu otwarte) | `GetCursorPos`/`GetAsyncKeyState`, podawane bezpośrednio przez `io.AddMousePosEvent`/`AddMouseButtonEvent` | komunikaty Win32 kolejkowane i odtwarzane przez `ImGui_ImplWin32_WndProcHandler` |

## Mechanizm, który faktycznie zatrzymuje kamerę w V1

`src/trainer/overlay/overlay.cpp`, `thread_main()`, ~linie 255-265:
```cpp
if (menu != menu_was) {
    set_pass_through(hwnd, !menu);
    if (menu) {
        ClipCursor(nullptr);
        SetForegroundWindow(hwnd);   // <- to jest sedno
    } else {
        SetForegroundWindow(game);
    }
    io.MouseDrawCursor = menu;
    menu_was = menu;
}
```

**To NIE jest mechanizm na poziomie klasyfikacji komunikatu.** `SetForegroundWindow` przenosi
aktywację okna systemu Windows na inne okno. Okno, które nie jest aktywnym oknem pierwszoplanowym,
nie otrzymuje normalnego dostarczania wejścia myszy/klawiatury od Windows — niezależnie od tego, czy
gra czyta je przez `WM_MOUSEMOVE`, `WM_INPUT`, czy DirectInput (typowe zachowanie poziomu kooperacji
DirectInput oraz powszechna w grach logika "pauzuj wejście gdy nieaktywne" obie zatrzymują
przetwarzanie wejścia kamery, gdy okno traci aktywację). `ClipCursor(nullptr)` dodatkowo zwalnia
ewentualne przypięcie kursora, które gra mogła ustawić do własnego sterowania kamerą.

## Co można przenieść bezpośrednio

- Sama koncepcja: kradzież aktywacji okna przy otwarciu menu, zwrot przy zamknięciu.
- `ClipCursor(nullptr)` przy otwarciu.
- `io.MouseDrawCursor = menu` — V2 już to ma (`desired_mouse_draw_cursor()`), zbieżne niezależnie.

## Co wymaga adaptacji (V2 nie ma tego, czego V1 nigdy nie potrzebował)

- **Cel kradzieży aktywacji.** V1 ma gotowe, własne okno (`hwnd` nakładki) jako naturalny cel
  `SetForegroundWindow`. V2 rysuje bezpośrednio w oknie gry — nie ma żadnego innego własnego okna.
  Rozwiązanie: minimalne, niewidoczne okno-pułapka tworzone wyłącznie w tym celu (port, Etap 2-3,
  2026-12-21), nigdy nie wyświetlające treści — ImGui nadal rysuje się w backbufferze gry bez zmian.
- **Ryzyko exclusive fullscreen.** V1 nigdy nie hookuje realnego swap chaina gry, więc nie ma ryzyka,
  że kradzież aktywacji wymusi zmianę trybu DXGI/utratę urządzenia w trybie wyłącznego pełnego
  ekranu. V2 ma to ryzyko i wymaga dodatkowego sprawdzenia (`Dx12Renderer::is_exclusive_fullscreen()`)
  przed każdą próbą kradzieży — czego V1 nie potrzebuje i nie ma.
- **Wątkowość.** V1 wykonuje to wszystko w jednym, własnym wątku bez rozdziału Present/Window. V2 ma
  rozdział wątków (Finding C2, `DECISIONS.md` D3) — logika otwarcia menu (wykrywana, gdy gra jeszcze
  ma aktywację) nadal żyje w `subclass_wndproc()` (wątek okna gry). **Korekta po implementacji
  (2026-12-22):** to NIE wystarcza dla zamknięcia. Gdy okno-pułapka ma aktywację, okno gry w ogóle
  nie dostaje już komunikatów klawiatury — więc wykrycie zamknięcia menu (INSERT/ESC) oraz oddanie
  aktywacji z powrotem do gry muszą żyć na wątku SAMEGO okna-pułapki, które wymaga własnej,
  dedykowanej pętli komunikatów (`CreateThread` + `GetMessageW`/`DispatchMessageW`), dokładnie jak
  V1 ma własny wątek z własną pętlą dla swojego okna z aktywacją. Pierwsza wersja portu tworzyła
  okno-pułapkę na wątku Present bez żadnej pętli komunikatów — wykryte dopiero przez niezależną
  recenzję jako błąd Critical (klawiatura, w tym INSERT/ESC, znikała bez śladu po kradzieży fokusu).

## Dlaczego dotychczasowa implementacja V2 nie osiągała tego samego rezultatu

Każda dotychczasowa poprawka w V2 (klasyfikacja `WM_INPUT`, bramkowanie po `WantCaptureMouse`,
bramkowanie legacy mouse po stanie menu) działała **na tym samym oknie, które przez cały czas
pozostawało aktywnym oknem pierwszoplanowym**. Żadna z nich nie mogła zadziałać niezależnie od tego,
jak dokładnie była napisana, ponieważ żadna nie adresowała rzeczywistego mechanizmu, przez który V1
odnosi sukces. Pełna lista prób i ich wyników: `KNOWN_ISSUES.md`.

## Dodawanie przedmiotów (Stage 5, 2026-12-22)

| | V1 (KCD2Trainer-SP) | V2 |
|---|---|---|
| SP | `items.spawn` w Lua (`p.inventory:CreateItem`) przez most `kt_out` | nie podłączone w tej wersji |
| MP | kopiowanie `/give` do schowka (usunięte jako mylące) + opcjonalny `kt_items` `/kt_give` (admin) | `kt_grant` (companion serwera): `POST /kt/v1/grant` → `GivePlayerItem`, polityka operatora (admins/everyone), idempotentny `request_id`, potwierdzenie z `GetPlayerInventory` |
| Wynik | `GrantStatus` z ręcznym potwierdzeniem przy braku odpowiedzi | `GrantState`: Granted/GrantedUnconfirmed/Refused/Unknown, zawsze z powodem; ponowienia tym samym `request_id` |
| Przeniesiono koncepcję | „brak odpowiedzi ≠ porażka” (`AwaitingConfirmation`) | `Unknown` + automatyczne bezpieczne ponowienia zamiast ręcznego potwierdzania |

## ESP i funkcje gracza (2026-12-23)

| | V1 | V2 |
|---|---|---|
| Rzutowanie | `overlay/projection.hpp` | ten sam wzór w `render/projection.hpp` |
| Rodzaje obiektów | `entity_kind` w Lua | rozszerzone: drapieżniki, skrzynie, ciała, zioła, drzwi, zamki |
| Odczyt | cała lista w jednej odpowiedzi | części, znacznik końca, krótsze porcje po uciętej odpowiedzi |
| Wyłączenie funkcji | `disable` przywraca wartość raz | przywracanie ponawiane, do 20 prób |

## Walka mieczem (SP-1, 2026-12-26)

Port z V1 `lua/runtime/14_combat.lua` przez kanał skryptowy V2 (bez mostu Lua V1).

| | V1 | V2 |
|---|---|---|
| `sword.combat_stamina` | toggle, `SetState('stamina', max)` w walce | `PlayerToggle::CombatStamina`, ta sama logika, `in_combat()` = `IsInCombatDanger()==1`, `ms`=`GetDerivedStat('mst')` |
| `sword.exhaust_enemies` | toggle, `nearby_npcs(p,6)` + `DealDamage(stamina,0)` | `PlayerToggle::ExhaustEnemies`, `GetEntitiesInSphere(...,6)` + filtr `soul`/`actor`/bez psa/konia/gracza |
| `sword.max_weapon_skills` | handler, `AdvanceToSkillLevel` 6 umiejętności do `RPG.SkillCap` | `ActionKind::MaxWeaponSkills`, ten sam zestaw i cap |
| `sword.auto_block`/`auto_combo`/`combat_advisor` | `K::Unavailable` (nigdy nie zbudowane, tylko i18n) | NotImplemented z konkretnym powodem (brak API gry; `KNOWN_ISSUES.md` SP-1) |

## Broń dystansowa i cele (SP-2, 2026-12-26)

Port z V1 `lua/runtime/14_combat.lua` (+ `05_entities.lua` dla celowania) przez kanał skryptowy V2 (bez mostu Lua V1).

| | V1 | V2 |
|---|---|---|
| `ranged.steady_aim` | toggle, `buffs={{'perk_steady_hand', GUID}}` | `PlayerToggle::SteadyAim`, `soul:AddBuff(GUID)` odświeżany co 3 s, zdejmowany przy off (ten sam GUID) |
| `ranged.infinite_ammo` | toggle, zrzut liczby `cat=='ammo'` na enable + `CreateItem` | `PlayerToggle::InfiniteAmmo`, `KT2AMMO` z katalogu V2 (`ItemCategory::Ammo`) + `CreateItem`; zrzut na 1. przebiegu, czyszczony przy off |
| `ranged.max_marksmanship` | handler, `AdvanceToSkillLevel('marksmanship', cap)` | `ActionKind::MaxMarksmanship`, ten sam cel i cap (`RPG.SkillCap`) |
| `damage.kill_target` | handler, `look_target` + `DealDamage(0, hp+1)` | `ActionKind::KillTarget`, `look_target` (kamera + stożek 0.94) + ten sam `DealDamage` |
| `damage.heal_target` | handler, `look_target` + `DealDamage(-100,-100)` | `ActionKind::HealTarget`, ten sam mechanizm |
| `ranged.aim_assist` | **brak w V1** | NotImplemented z konkretnym powodem (brak API gry, brak odpowiednika w V1; `KNOWN_ISSUES.md` SP-2) |
