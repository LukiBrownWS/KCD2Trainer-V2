---
name: cheat-engineering
description: Use when implementing a new cheat/trainer feature for KCD2Trainer-V2 - finding target functions or values in game memory (AOB scan, RTTI, pointer chains), patching bytes, hooking functions, bypassing small gates/checks/locks in game logic. Covers the full workflow from Cheat Engine recon through native C++ implementation in the Feature Registry.
---

# Cheat Engineering — metodyka łamania blokad w pamięci gry

Skill do pracy wyłącznie lokalnej na tym komputerze. Dotyczy trenera single-player
KCD2Trainer-V2 dla Kingdom Come: Deliverance II.

## Kiedy używać

- Nowa feature trenera wymaga znalezienia i spatchowania czegoś w pamięci gry
- Trzeba obejść check / gate / warunek w logice gry (np. minigra zamków, check poziomu,
  cooldown, warunek dostępności)
- Implementacja "god mode", "infinite X", "unlock Y", "skip Z"
- Przenoszenie cheata z Cheat Engine table do natywnego C++ w V2

## Workflow — krok po kroku

### Faza 1: Rekonesans (Cheat Engine / ReClass / x64dbg)

1. **Zidentyfikuj wartość w pamięci** — Cheat Engine scan (exact value → change → rescan)
2. **Znajdź co ją zapisuje** — "Find out what writes to this address" (CE breakpoint)
3. **Odczytaj instrukcję** — zanotuj RIP, opcode, otaczający kontekst (5-20 bajtów)
4. **Zweryfikuj stabilność** — restart gry, sprawdź czy adres się zmienia (ASLR)
5. **Ustal wzorzec AOB** — unikalna sekwencja bajtów wokół instrukcji docelowej,
   niezależna od ASLR (bez adresów bezwzględnych; offsety względne OK)

**Zapis rekonesansu** — przed implementacją w V2 zapisz w komentarzu lub dokumencie:
```
Target:      [co chcemy osiągnąć]
Module:      [nazwa .exe/.dll w jakiej jest instrukcja]
RIP offset:  [offset od bazy modułu]
Instruction: [disasm oryginalnej instrukcji, np. "mov [rcx+0x48], eax"]
AOB:         [wzorzec bajtów, wildcardy jako ??, np. "89 41 48 48 8B ?? ?? 48 85"]
Context:     [co robi otaczająca funkcja - z RTTI, stringów, xref]
Patch:       [co zamieniamy, np. NOP / MOV constant / JMP skip]
Tested CE:   [tak/nie — czy działa jako CE patch przed implementacją w C++]
```

### Faza 2: Walidacja wzorca AOB

Zanim napiszesz kod C++:

1. **Unikalność** — AOB musi mieć dokładnie 1 trafienie w module docelowym.
   W CE: "Array of Byte" scan w odpowiednim regionie. Więcej niż 1 hit = za krótki
   lub za ogólny wzorzec → wydłuż, dodaj kontekst.
2. **Przeżywalność patchy gry** — jeśli to gorący path (np. główna pętla renderowania),
   update gry może przesunąć bajty. Dłuższy AOB z kontekstem = większa szansa
   przeżycia. Zapisz datę i wersję gry, na której wzorzec był ważny.
3. **Wildcardy (`??`)** — stosuj na:
   - adresach bezwzględnych (zmiana przy ASLR)
   - offsetach, które mogą się zmienić między wersjami gry
   - rejestrach, jeśli kompilator może wybrać inny (ostrożnie — to zmienia semantykę)

### Faza 3: Implementacja C++ w V2

Użyj istniejącej infrastruktury V2:

```
src/engine/aob_scanner.hpp  — AOB scan po pamięci modułu
src/engine/pe_helpers.hpp   — parsowanie PE, sekcje, moduły
src/engine/rtti_helpers.hpp — RTTI scan (vftable → nazwa klasy)
src/features/registry.hpp   — Feature Registry (rejestracja cheata)
```

#### Wzorzec implementacji nowej feature

```cpp
// src/features/my_cheat.hpp
#pragma once
#include "features/feature.hpp"

class MyCheat : public Feature {
public:
    const char* name() const override { return "My Cheat"; }
    const char* category() const override { return "Player";  }
    bool on_enable() override;
    void on_disable() override;
private:
    uint8_t  m_original_bytes[N]{};   // backup oryginalnych bajtów
    uint8_t* m_patch_addr = nullptr;  // adres w pamięci gry
};
```

```cpp
// src/features/my_cheat.cpp
#include "my_cheat.hpp"
#include "engine/aob_scanner.hpp"

static constexpr uint8_t AOB[] = { 0x89, 0x41, 0x48, ... };
static constexpr size_t  AOB_LEN = sizeof(AOB);

bool MyCheat::on_enable() {
    m_patch_addr = AobScanner::find("WHGame.dll", AOB, AOB_LEN);
    if (!m_patch_addr) return false;        // wzorzec nie znaleziony

    // backup
    std::memcpy(m_original_bytes, m_patch_addr, PATCH_SIZE);

    // patch — np. NOP out the write
    DWORD old_protect;
    VirtualProtect(m_patch_addr, PATCH_SIZE, PAGE_EXECUTE_READWRITE, &old_protect);
    std::memset(m_patch_addr, 0x90, PATCH_SIZE);  // NOP sled
    VirtualProtect(m_patch_addr, PATCH_SIZE, old_protect, &old_protect);

    return true;
}

void MyCheat::on_disable() {
    if (!m_patch_addr) return;
    DWORD old_protect;
    VirtualProtect(m_patch_addr, PATCH_SIZE, PAGE_EXECUTE_READWRITE, &old_protect);
    std::memcpy(m_patch_addr, m_original_bytes, PATCH_SIZE);
    VirtualProtect(m_patch_addr, PATCH_SIZE, old_protect, &old_protect);
    m_patch_addr = nullptr;
}
```

#### Rejestracja w Feature Registry

```cpp
// src/features/registry.cpp — dodaj w odpowiedniej sekcji
#include "features/my_cheat.hpp"
// ...
registry.add(std::make_unique<MyCheat>());
```

### Faza 4: Testowanie

1. **Test natywny (bez gry)** — test AOB na dummy buforze, test enable/disable,
   test podwójnego enable, test disable bez enable
2. **Test w grze** — jedyny prawdziwy dowód. Testy jednostkowe NIE dowodzą, że cheat
   działa w prawdziwej grze (zasada z CLAUDE.md)
3. **Regresja** — `./scripts/test.sh`, `check_distribution.sh`

## Typowe techniki patcha

| Cel | Technika | Bajty |
|-----|----------|-------|
| Wyłącz zapis do pamięci | NOP (`0x90 × N`) | długość oryginalnej instrukcji |
| Wymuś stały wynik | `MOV reg, imm` / `XOR reg, reg` | zależy od rejestru i wartości |
| Pomiń warunek (branch) | `JMP` zamiast `Jcc` (np. `0xEB` zamiast `0x74`) | 1 bajt (short) lub 2 (near) |
| Wymuś true/false | `MOV AL, 1` + `RET` na początku funkcji | `B0 01 C3` (3 bajty) |
| Pomiń cały blok | `JMP rel8/rel32` do miejsca za blokiem | 2 lub 5 bajtów |
| Inline hook (trampoline) | `JMP rel32` do naszego kodu + powrót | 5+ bajtów, wymaga alokacji |

### NOP padding

Gdy oryginalną instrukcję (np. 6 bajtów) zastępujesz krótszym patchem (np. 3 bajty),
ZAWSZE dopełnij NOPami do pełnej długości oryginalnej instrukcji. Inaczej dekoder
x86-64 przeczyta resztę starej instrukcji jako nową — crash albo undefined behavior.

### Inline hook (trampoline) — kiedy NOP nie wystarcza

Gdy chcesz nie tyle wyłączyć instrukcję, co ZMIENIĆ jej zachowanie (np. nadpisać
wartość, dodać warunek), potrzebujesz trampoliny:

1. Alokuj wykonywalny bufor blisko oryginalnego kodu (`VirtualAlloc` z
   `PAGE_EXECUTE_READWRITE`; użyj `MEM_COMMIT | MEM_RESERVE`)
2. Zapisz tam swój kod (hooklet) + skok powrotny do instrukcji ZA oryginalnym patchem
3. W oryginalnym miejscu wstaw `JMP rel32` do hooklet
4. Przy disable: przywróć oryginalne bajty, zwolnij bufor

**Uwaga:** `JMP rel32` ma zasięg ±2 GB. W grach 64-bitowych moduły mogą być dalej →
alokuj bufor z `VirtualAlloc` szukając wolnego regionu blisko celu
(iteruj `VirtualQuery` od adresu docelowego).

## Wzorzec gEnv — szybki dostęp do podsystemów silnika

Jeśli CryEngine/KCD2 udostępnia globalny `gEnv` (SSystemGlobalEnvironment*), wiele
wartości da się odczytać bez AOB — przez pointer chain z `gEnv`:

```
gEnv → pGame → pGameFramework → pPlayer → ...
```

Sprawdź `src/engine/game_environment.hpp` po aktualną implementację w V2.

## Bezpieczeństwo i odwracalność

- **Każdy patch MUSI być odwracalny** — `on_disable()` przywraca oryginalne bajty
- **Backup oryginalnych bajtów PRZED nadpisaniem** — zawsze, bez wyjątków
- **VirtualProtect** — zmień ochronę strony przed zapisem, przywróć po
- **Thread safety** — jeśli patchujesz hot path, rozważ `FlushInstructionCache`
  po zapisie (na x86-64 zwykle nie jest wymagane, ale to dobra praktyka)
- **Nie patchuj kodu klienta KCD:MP** — skill dotyczy wyłącznie single-player

## Checklist przed implementacją

- [ ] Rekonesans CE — wartość znaleziona, instrukcja zidentyfikowana
- [ ] AOB wzorzec — unikalny (1 hit), zapisany z kontekstem
- [ ] Patch zweryfikowany w CE — działa przed przepisaniem do C++
- [ ] Plik feature .hpp/.cpp napisany, wzorzec V2 (Feature, on_enable, on_disable)
- [ ] Backup oryginalnych bajtów w `on_disable()`
- [ ] VirtualProtect poprawnie użyte (zmiana + przywrócenie)
- [ ] NOP padding do pełnej długości oryginalnej instrukcji
- [ ] Test natywny (bez gry) — AOB, enable/disable, double-enable
- [ ] Rejestracja w Feature Registry
- [ ] Panel ImGui (jeśli feature ma UI) — w `src/render/`
- [ ] `./scripts/test.sh` + `check_distribution.sh` przechodzą
- [ ] Wpis w `docs/PROJECT_STATE.md` i `docs/WORKLOG.md`
- [ ] Test w prawdziwej grze — dopiero po tym można mówić, że działa
