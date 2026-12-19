# KCD2Trainer-V2 Stage 1: Native Core + Build Skeleton Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Stand up `KCD2Trainer-V2` as a separate project (sibling to `KCD2Trainer-SP`, which this plan never touches) with a working native C++ core: build skeleton, ported engine/injector/loader, a `FeatureRegistry` listing every feature from the full KCD2Trainer 2.0 spec with an honest status, a data-source abstraction for SP/MP, and an integration point for the future D3D12 renderer — all with real tests, no stubs pretending to be real features.

**Architecture:** Reuse, verbatim where possible, the already-tested portable logic from `KCD2Trainer-SP` (`src/engine`, `src/injector`, `src/trainer/core/{log,paths}.cpp`) inside the new project, since that logic has nothing to do with the Lua Bridge this rebuild is moving away from. New code is limited to what Stage 1 genuinely needs: a feature/status registry, an `IDataSource`/`IRenderer` abstraction with honest stub implementations, and the minimal DLL entry point that wires it together. No feature gets real logic yet (that starts at Stage 2/4); every one of them is listed with a true status instead.

**Tech Stack:** C++20, MinGW (MSYS2 UCRT64) cross-compiling to Windows x64, CMake + Ninja, Win32 API. No ImGui, no D3D11/D3D12, no Lua yet — those arrive in later stages.

**Spec:** The user's "KCD2TRAINER 2.0 — KOMPLETNY REBUILD" message (this conversation) and its Stage-1-specific follow-up ("Stage 1 — Native Core + szkielet"), together with the existing `KCD2Trainer-SP` codebase as the source of the ported logic.

## Global Constraints

- New project root: `C:\Users\lukib\Documents\KCD2Trainer-V2\` (sibling to `KCD2Trainer-SP`; never write inside `KCD2Trainer-SP`).
- C++20, `CMAKE_CXX_STANDARD 20`, same MinGW flags as `KCD2Trainer-SP/CMakeLists.txt` (`KT_WIN_FLAGS`, `KT_WIN_LINK`).
- Every feature the spec names gets an entry in the registry with one of exactly four statuses: `Implemented`, `Tested`, `Unavailable`, `NotImplemented`. Never mark `Implemented`/`Tested` without real, tested code behind it. Never delete a spec feature from the registry because it is hard — give it `Unavailable` with a true, specific reason instead.
- One fixed exception, already agreed with the user: player-vs-player ESP/wallhack showing other human players through walls in multiplayer is never implemented, on any server, regardless of ownership. It is registered as `visuals.player_esp` with status `Unavailable` and that reason — not silently dropped, not built.
- The Lua Bridge is not part of this native core. Nothing in Stage 1 talks to Lua.
- Every literal that currently says "KCD2Trainer" in ported loader/path code (window class, registry autostart value, log/settings folder, injected DLL filename, user-visible strings) must become a distinct "KCD2Trainer-V2" value, so the V2 loader/DLL can never collide with V1's files, registry key or window when both exist on the same machine.
- `DllMain` stays minimal: `DisableThreadLibraryCalls` plus spawning one thread, exactly `KCD2Trainer-SP/src/trainer/dllmain.cpp`'s proven pattern (nothing runs under the loader lock). The real work is two named entry points, `InitializeTrainer(HMODULE)` and `ShutdownTrainer()`, called from that thread and from `DLL_PROCESS_DETACH` respectively — never inlined into `DllMain` itself.
- Passing the ported `test_engine.cpp` suite is proof the port is byte-identical to v1's already-tested code, not proof the signatures/offsets match any particular real build of the game — `KCD2Trainer-SP/CLAUDE.md`'s own "No feature has been verified in the real game" applies here too. The quorum voting, `validate_genv`, `scan_genv_structural` fallback and the `is_pe64`/`pe_image_size`/`same_build` version/build checks are carried over unchanged, not simplified away, because they are precisely the mechanism that turns a wrong-version game into a clean, detected failure instead of a wrong read.
- `IDataSource` is a stable contract, not a hint about which backend is "the" one: nothing in Stage 1 (the registry, the DLL entry point) is allowed to assume `SinglePlayerDataSource`/`MultiplayerDataSource` are the only implementations that will ever exist — later stages add backends behind the same interface, they don't replace it.
- This plan file itself is copied into `KCD2Trainer-V2\docs\superpowers\plans\` as part of Task 1, so V2's plans live with V2, not only inside `KCD2Trainer-SP`. The copy already in `KCD2Trainer-SP\docs\superpowers\plans\` is left alone (removing it would itself be a change to `KCD2Trainer-SP`, which Task 9 verifies never happens).

## Review Focus

- A feature already fully working in `KCD2Trainer-SP` v1 (e.g. the item catalog's `StaticTablesProvider`) must not be silently omitted from the V2 registry just because V2 hasn't re-implemented it yet — it is listed as `NotImplemented` with a reason that says it already works in v1. (Task 5)
- `KCD2Trainer-SP`'s loader and `KCD2Trainer-V2`'s loader running at the same time on the same machine must not overwrite each other's log file, autostart registry value, or fight over the same window class name. (Task 4)
- The injector's "a trainer is already loaded" guard (`inspect()`'s module-name prefix check) must still recognize `KCD2Trainer-V2.dll` as a trainer module, not just the literal `KCD2Trainer.dll` string it currently checks. (Task 3)
- The build must configure and link from a clean checkout with zero accidental relative references into `../KCD2Trainer-SP` (no stray `#include "../KCD2Trainer-SP/..."`, no CMake path pointing there). (Task 1, verified again in Task 9)
- `FeatureRegistry::add` must reject a duplicate feature id loudly (a test failure), not silently let a copy-paste mistake shadow an existing entry — with 105 entries hand/mechanically transcribed, a duplicate is a realistic slip. (Task 5)

---

## Task 1: Build skeleton + ported core log/paths module

**Files:**
- Create: `docs/superpowers/plans/2026-12-19-kcd2trainer-v2-stage1-native-core.md` (copy of this plan, so it lives inside `KCD2Trainer-V2` too)
- Create: `CMakeLists.txt`
- Create: `src/core/log.hpp`, `src/core/log.cpp` (ported verbatim from `KCD2Trainer-SP/src/trainer/core/log.{hpp,cpp}`, namespace `kt::log` unchanged)
- Create: `src/core/paths.hpp` (ported verbatim from `KCD2Trainer-SP/src/trainer/core/paths.hpp`, namespace `kt::paths` unchanged)
- Create: `src/core/paths.cpp` (ported from `KCD2Trainer-SP/src/trainer/core/paths.cpp`; the one literal change is in `app_dir()`: `base + L"\\KCD2Trainer"` becomes `base + L"\\KCD2Trainer-V2"`; everything else — the `KT_APPDATA` test override, `logs_dir`/`profiles_dir`/`cache_dir`/`settings_file`/`ensure_dirs`/`module_dir`/`read_file`/`write_file_atomic` — unchanged)
- Test: `tests/native/test.hpp`, `tests/native/main.cpp` (ported verbatim from `KCD2Trainer-SP/tests/native/{test.hpp,main.cpp}`)
- Test: `tests/native/test_paths.cpp` (new)

**Interfaces:**
- Produces: `kt::log::open/write/close/path`, `kt::log::info/warn/error` (same signatures as `KCD2Trainer-SP`)
- Produces: `kt::paths::app_dir()/logs_dir()/profiles_dir()/cache_dir()/settings_file()/ensure_dirs()/module_dir(void*)/read_file(const std::wstring&, std::string&)/write_file_atomic(const std::wstring&, const std::string&)`

- [ ] **Step 1: Write the failing test**

```cpp
// tests/native/test_paths.cpp
#include "test.hpp"
#include "core/paths.hpp"

TEST(app_dir_is_scoped_to_v2_so_it_never_collides_with_v1) {
    CHECK(kt::paths::app_dir().ends_with(L"\\KCD2Trainer-V2"));
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `ninja -C build kt_v2_native_tests` (configure with `cmake -S . -B build -G Ninja` first)
Expected: FAIL to build — `core/paths.hpp` does not exist yet.

- [ ] **Step 3: Write `CMakeLists.txt` and implement the ported files**

`CMakeLists.txt`: `cmake_minimum_required(VERSION 3.20)`, `project(KCD2TrainerV2 VERSION 0.1.0 LANGUAGES CXX)`, `CMAKE_CXX_STANDARD 20`. A `kt_v2_portable` static library with `src/core/log.cpp` and `src/core/paths.cpp`, `target_include_directories(kt_v2_portable PUBLIC src)`. A `kt_v2_native_tests` executable with `tests/native/main.cpp tests/native/test_paths.cpp`, linking `kt_v2_portable`, plus `shell32 ole32` (for `SHGetKnownFolderPath`/`CoTaskMemFree` in `paths.cpp`), include dir `tests/native`. Copy `log.{hpp,cpp}` and `paths.hpp` byte-for-byte; in `paths.cpp` change only the one literal above.

- [ ] **Step 4: Run test to verify it passes**

Run: `ninja -C build kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: `app_dir_is_scoped_to_v2_so_it_never_collides_with_v1` reports `[ok]`, 0 failures.

- [ ] **Step 5: Commit**

```bash
git init   # KCD2Trainer-V2 has no repo yet
git add CMakeLists.txt src/core tests/native docs/superpowers/plans
git commit -m "KCD2Trainer-V2: build skeleton and ported log/paths core"
```

---

## Task 2: Port the engine module (PE image, pattern scan, RTTI, gEnv discovery) verbatim

**Files:**
- Create: `src/engine/memory.hpp`, `src/engine/pe_image.hpp`, `src/engine/pe_image.cpp`, `src/engine/pattern.hpp`, `src/engine/pattern.cpp`, `src/engine/rtti.hpp`, `src/engine/rtti.cpp`, `src/engine/genv.hpp`, `src/engine/genv.cpp`, `src/engine/kcd2_layout.hpp` (all copied verbatim from the matching files under `KCD2Trainer-SP/src/engine/`)
- Test: `tests/native/test_engine.cpp` (copied verbatim from `KCD2Trainer-SP/tests/native/test_engine.cpp`)
- Modify: `CMakeLists.txt` (add the new sources to `kt_v2_portable`, the new test file to `kt_v2_native_tests`)

**Interfaces:**
- Produces: `kt::ImageView`, `kt::parse_pe_image`, `kt::EngineVtables`, `kt::GenvVote`, `kt::find_engine_vtables`, `kt::vote_genv`, `kt::validate_genv`, `kt::scan_genv_structural`, `kt::find_character_manager_update` (identical signatures to `KCD2Trainer-SP/src/engine/genv.hpp`)
- Consumes: nothing from Task 1 (independent module, shares only the build target)

- [ ] **Step 1: Copy the six engine files and `test_engine.cpp` verbatim**

No new test is written here: this ports logic that is already proven correct and already has its own passing test suite in `KCD2Trainer-SP`. Porting the implementation and its test together, unchanged, is the verification.

- [ ] **Step 2: Add the sources to `CMakeLists.txt`**

Add the six `.cpp`/`.hpp` files to `kt_v2_portable`'s sources, `tests/native/test_engine.cpp` to `kt_v2_native_tests`.

- [ ] **Step 3: Run the full test suite**

Run: `cmake -S . -B build -G Ninja && ninja -C build kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: every test name from `KCD2Trainer-SP/tests/native/test_engine.cpp` (`genv_quorum_and_validation`, `genv_single_vote_is_not_enough`, `genv_validation_fails_on_wrong_vtable`, `genv_structural_fallback_finds_struct`, `character_manager_update_by_p2_body`, `follow_jumps_through_thunk`, and the rest of that file) reports `[ok]`; `test_paths.cpp`'s test still passes; 0 failures total.

- [ ] **Step 4: Commit**

```bash
git add src/engine tests/native/test_engine.cpp CMakeLists.txt
git commit -m "KCD2Trainer-V2: port engine module (PE/pattern/RTTI/gEnv) from v1"
```

---

## Task 3: Port the injector module, with one new testable predicate for trainer-name detection

**Files:**
- Create: `src/injector/install_check.hpp` (copied verbatim from `KCD2Trainer-SP/src/injector/install_check.hpp`, plus one new declaration: `bool is_trainer_module_name(const std::wstring& module_name);`)
- Create: `src/injector/install_check.cpp` (copied verbatim from `KCD2Trainer-SP/src/injector/install_check.cpp`, plus the new function's implementation)
- Create: `src/injector/injector.hpp`, `src/injector/injector.cpp` (copied verbatim from `KCD2Trainer-SP/src/injector/{injector.hpp,injector.cpp}`, except `inspect()`'s inline check — currently `if (name.rfind(L"kcd2trainer", 0) == 0) s.trainer_loaded = true;` at `injector.cpp:126` — is replaced with `if (kt::injector::is_trainer_module_name(name)) s.trainer_loaded = true;`)
- Test: `tests/native/test_install_check.cpp` (copied verbatim from `KCD2Trainer-SP/tests/native/test_install_check.cpp`, with one new `TEST` appended)
- Modify: `CMakeLists.txt` (add the four new sources, same test file already listed)

**Interfaces:**
- Produces: `kt::injector::is_trainer_module_name(const std::wstring&) -> bool` (new); `kt::injector::verify_install`, `strip_extended_prefix`, `is_pe64`, `pe_image_size`, `same_build`, `InstallCheck`, `FileLookup`, `PathResolver` (ported, unchanged); `kt::injector::find_processes`, `start_time`, `inspect`, `verify_game`, `inject`, `win_error`, `ProcessState` (ported, unchanged signatures)
- Consumes: nothing new from earlier tasks

- [ ] **Step 1: Write the failing test**

```cpp
// appended to tests/native/test_install_check.cpp
TEST(is_trainer_module_name_recognizes_both_v1_and_v2_dll_names) {
    CHECK(is_trainer_module_name(L"KCD2Trainer.dll"));
    CHECK(is_trainer_module_name(L"KCD2Trainer-V2.dll"));
    CHECK(is_trainer_module_name(L"kcd2trainer-v2.dll"));
    CHECK(!is_trainer_module_name(L"WHGame.dll"));
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `ninja -C build kt_v2_native_tests`
Expected: FAIL to build — `is_trainer_module_name` is not declared yet.

- [ ] **Step 3: Implement `is_trainer_module_name` and port the rest**

In `install_check.cpp`: lower-case `module_name` and return whether it starts with `L"kcd2trainer"` (same rule `injector.cpp:126` already used, just named and testable). Copy `install_check.hpp/.cpp`'s other declarations/definitions and `injector.hpp/.cpp` verbatim, with `inspect()` calling the new function instead of the inline `rfind`.

- [ ] **Step 4: Run test to verify it passes**

Run: `ninja -C build kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: every pre-existing `test_install_check.cpp` case still reports `[ok]`, plus the new one; 0 failures.

- [ ] **Step 5: Commit**

```bash
git add src/injector tests/native/test_install_check.cpp CMakeLists.txt
git commit -m "KCD2Trainer-V2: port injector module, extract is_trainer_module_name"
```

---

## Task 4: Port and rename the loader

**Files:**
- Create: `src/loader/loader_paths.hpp` — declares `namespace kt::loader { std::wstring window_class_base(); std::wstring app_dir(); }`
- Create: `src/loader/loader_paths.cpp` — `window_class_base()` returns `L"KCD2TrainerV2Loader"`; `app_dir()` is `main.cpp`'s current inline `app_dir()` (the `KT_APPDATA` override, then `SHGetKnownFolderPath(FOLDERID_LocalAppData, ...)`, then `base + L"\\KCD2Trainer-V2"` — note the literal is `-V2`, unlike Task 1's `src/core/paths.cpp` which already has that suffix for the DLL side; these are two separate, pre-existing duplicate implementations in `KCD2Trainer-SP` and this plan keeps them separate too, each changed independently, since merging them is out of this stage's scope)
- Create: `src/loader/main.cpp` — ported from `KCD2Trainer-SP/src/loader/main.cpp`, with:
  - `window_class()` calls `kt::loader::window_class_base() + env(L"KT_LOADER_INSTANCE")` instead of the inline `L"KCD2TrainerLoader" + ...`
  - the inline `app_dir()` function deleted; call sites use `kt::loader::app_dir()`
  - every user-visible string literal `"KCD2 Trainer"` (tray tooltip, `szInfoTitle`, every `MessageBoxW` title/text, the "already running" text) becomes `"KCD2 Trainer V2"`
  - the registry autostart value name, currently the literal `L"KCD2Trainer"` at the `RegQueryValueExW`/`RegSetValueExW`/`RegDeleteValueW` call sites, becomes `L"KCD2Trainer-V2"`
  - the default injected DLL filename, currently `L"KCD2Trainer.dll"`, becomes `L"KCD2Trainer-V2.dll"` (both the path-building line and the "not found" message text)
  - the startup log line `L"KCD2Trainer loader "` becomes `L"KCD2Trainer-V2 loader "`
  - the header comment's two `KCD2Trainer.exe`/`KCD2Trainer.dll` mentions become `KCD2Trainer-V2.exe`/`KCD2Trainer-V2.dll`
  - `Options::process` stays `L"KingdomCome.exe"` — unchanged, it is still the same game
- Test: `tests/native/test_loader_paths.cpp` (new)
- Modify: `CMakeLists.txt` (add `loader_paths.cpp` to `kt_v2_portable`; add the new test file; add a `KCD2TrainerV2Loader` `WIN32` executable target with sources `src/loader/main.cpp src/injector/injector.cpp src/injector/install_check.cpp src/loader/loader_paths.cpp`, `OUTPUT_NAME "KCD2Trainer-V2"`, linking `shell32 ole32 advapi32 user32`, `target_link_options(... -municode)`)

**Interfaces:**
- Produces: `kt::loader::window_class_base() -> std::wstring`, `kt::loader::app_dir() -> std::wstring`
- Consumes: Task 3's `kt::injector::inject`, `find_processes`, `start_time`, `inspect`, `verify_game`, `win_error`

- [ ] **Step 1: Write the failing test**

```cpp
// tests/native/test_loader_paths.cpp
#include "test.hpp"
#include "loader/loader_paths.hpp"
#include <windows.h>

TEST(loader_window_class_is_distinct_from_v1) {
    CHECK_EQ(kt::loader::window_class_base(), std::wstring(L"KCD2TrainerV2Loader"));
}

TEST(loader_app_dir_is_scoped_to_v2) {
    SetEnvironmentVariableW(L"KT_APPDATA", nullptr);
    CHECK(kt::loader::app_dir().ends_with(L"\\KCD2Trainer-V2"));
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `ninja -C build kt_v2_native_tests`
Expected: FAIL to build — `loader/loader_paths.hpp` does not exist yet.

- [ ] **Step 3: Implement `loader_paths.{hpp,cpp}` and the ported, renamed `main.cpp`**

As specified in Files above.

- [ ] **Step 4: Run test to verify it passes, then grep for any leftover V1 literal**

Run: `ninja -C build kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: both new tests `[ok]`, every earlier test still `[ok]`.

Run: `grep -n '"KCD2Trainer\.' src/loader/main.cpp` and `grep -n 'L"KCD2Trainer"' src/loader/main.cpp`
Expected: no output (every such literal was changed to the `-V2` form in Step 3; this check exists because several of the changed strings are UI text no unit test touches).

- [ ] **Step 5: Build the loader executable itself**

Run: `ninja -C build KCD2TrainerV2Loader`
Expected: links cleanly, produces `build/KCD2Trainer-V2.exe`.

- [ ] **Step 6: Commit**

```bash
git add src/loader tests/native/test_loader_paths.cpp CMakeLists.txt
git commit -m "KCD2Trainer-V2: port and rename the loader (distinct window class, registry key, log folder, DLL name)"
```

---

## Task 5: FeatureRegistry — every spec feature, with an honest status

**Files:**
- Create: `src/features/feature.hpp` — `enum class Category { Sword, Ranged, Damage, Visuals, Player, Items, World, Horse, Dog, Activities, Trade, Combat, System };` (same list as `KCD2Trainer-SP/src/trainer/features/registry.hpp`'s `Category`, plus one new value `Combat` for the combat-assist features that are not simple toggles); `enum class Profile { SinglePlayer, Multiplayer, Both };`; `enum class FeatureStatus { Implemented, Tested, Unavailable, NotImplemented };`; `struct FeatureDescriptor { const char* id; Category category; Profile profile; FeatureStatus status; const char* reason = nullptr; };`
- Create: `src/features/registry.hpp` — `class FeatureRegistry { public: bool add(FeatureDescriptor d); const std::vector<FeatureDescriptor>& all() const; const FeatureDescriptor* find(std::string_view id) const; std::size_t count(FeatureStatus) const; private: std::vector<FeatureDescriptor> items_; };` and `FeatureRegistry build_default_registry();`
- Create: `src/features/registry.cpp` — implements `FeatureRegistry::add` (returns `false`, does not insert, when `find(d.id)` already exists — so a duplicate is a detectable, non-fatal failure the test below catches) and `build_default_registry()`
- Test: `tests/native/test_feature_registry.cpp` (new)
- Modify: `CMakeLists.txt` (add the two new sources to `kt_v2_portable`, the test file to `kt_v2_native_tests`)

**Interfaces:**
- Produces: `kt::FeatureRegistry`, `kt::build_default_registry() -> FeatureRegistry`, `kt::Category`, `kt::Profile`, `kt::FeatureStatus`, `kt::FeatureDescriptor`
- Consumes: nothing from earlier tasks (standalone data)

Before transcribing anything, re-run `grep -cE '^\s+(toggle|value|action|overlay|unavailable)\(' src/trainer/features/registry.cpp` in `KCD2Trainer-SP` to confirm the count is still 88 as of execution time, not just as of when this plan was written. If it differs, use the real count: update the number below, the test's expected total, and transcribe however many entries actually exist — never a stale number.

`build_default_registry()`'s exact content:

1. **Every entry in `KCD2Trainer-SP/src/trainer/features/registry.cpp`'s `build()`** (88 entries as re-confirmed above): for each, add a `FeatureDescriptor` with the same `id` and the matching `Category`, `status = FeatureStatus::NotImplemented`, `reason = "ported from KCD2Trainer-SP v1 (Lua-bridge based); native V2 implementation not yet built"`, and `profile = Profile::Both` when that v1 entry's `Kind` was `Overlay` (it bypasses the Lua Bridge already in v1 — confirmed in `app.cpp`'s `set_feature`), otherwise `profile = Profile::SinglePlayer` (every other `Kind` currently needs the Lua Bridge, which V1 has and V2 does not yet).
2. **17 new entries**, none of which exist in v1's registry, each `status = FeatureStatus::NotImplemented` unless noted, `reason` as given:
   - `"mp.own_character_info"`, `Category::Player`, `Profile::Multiplayer`, reason `"needs the native Entity/Data Layer (Stage 4)"`
   - `"mp.own_inventory_browser"`, `Category::Items`, `Profile::Multiplayer`, reason `"needs the native Entity/Data Layer (Stage 4)"`
   - `"mp.item_catalog"`, `Category::Items`, `Profile::Multiplayer`, reason `"already works in KCD2Trainer-SP v1 as StaticTablesProvider (reads Tables.pak directly, no Lua); native V2 port scheduled for the Inventory module stage"`
   - `"mp.session_info"`, `Category::System`, `Profile::Multiplayer`, reason `"needs the native Entity/Data Layer (Stage 4)"`
   - `"mp.camera_fov"`, `Category::World`, `Profile::Multiplayer`, reason `"needs the D3D12 renderer integration (Stage 2)"`
   - `"mp.function_availability_diagnostics"`, `Category::System`, `Profile::Multiplayer`, reason `"successor to NativeDiagnostics; needs the Entity/Data Layer and renderer stages first"`
   - `"visuals.npc_esp"`, `"visuals.animal_esp"`, `"visuals.horse_esp"`, `"visuals.loot_esp"`, `"visuals.quest_esp"`, `"visuals.box_esp"`, `"visuals.name_esp"`, `"visuals.distance_esp"`, `"visuals.snaplines"`, `"visuals.world_markers"` — ten entries, all `Category::Visuals`, `Profile::Both`, reason `"needs the native Entity/Data Layer (Stage 4) and D3D12 renderer (Stage 2)"`
   - `"visuals.player_esp"`, `Category::Visuals`, `Profile::Multiplayer`, **`status = FeatureStatus::Unavailable`**, reason `"excluded by project policy: visualizing other human players through walls in multiplayer is not implemented on any server, regardless of ownership, because the capability is not scoped to a specific server once built"`

- [ ] **Step 1: Write the failing test**

```cpp
// tests/native/test_feature_registry.cpp
#include "test.hpp"
#include "features/registry.hpp"

using namespace kt;

TEST(default_registry_has_every_v1_feature_plus_every_new_v2_feature) {
    FeatureRegistry r = build_default_registry();
    CHECK_EQ(r.all().size(), static_cast<std::size_t>(105));  // 88 ported + 17 new
}

TEST(default_registry_has_no_duplicate_ids) {
    FeatureRegistry r;
    CHECK(r.add(FeatureDescriptor{"a", Category::System, Profile::Both, FeatureStatus::NotImplemented}));
    CHECK(!r.add(FeatureDescriptor{"a", Category::System, Profile::Both, FeatureStatus::NotImplemented}));
    CHECK_EQ(r.all().size(), static_cast<std::size_t>(1));
}

TEST(nothing_is_marked_implemented_or_tested_at_this_stage) {
    FeatureRegistry r = build_default_registry();
    CHECK_EQ(r.count(FeatureStatus::Implemented), static_cast<std::size_t>(0));
    CHECK_EQ(r.count(FeatureStatus::Tested), static_cast<std::size_t>(0));
}

TEST(player_esp_is_listed_and_honestly_unavailable_not_dropped) {
    FeatureRegistry r = build_default_registry();
    const FeatureDescriptor* d = r.find("visuals.player_esp");
    CHECK(d != nullptr);
    CHECK(d->status == FeatureStatus::Unavailable);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `ninja -C build kt_v2_native_tests`
Expected: FAIL to build — `features/registry.hpp` does not exist yet.

- [ ] **Step 3: Implement `feature.hpp`, `registry.hpp`, `registry.cpp`**

As specified above. `FeatureRegistry::add` checks `find(d.id)` first; only inserts and returns `true` when no existing entry has that id.

- [ ] **Step 4: Run test to verify it passes**

Run: `ninja -C build kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: all four new tests `[ok]`; every earlier test still `[ok]`.

- [ ] **Step 5: Commit**

```bash
git add src/features tests/native/test_feature_registry.cpp CMakeLists.txt
git commit -m "KCD2Trainer-V2: FeatureRegistry with every spec feature and an honest status"
```

---

## Task 6: Data source abstraction for Single Player and Multiplayer

**Files:**
- Create: `src/data/data_source.hpp` — `enum class DataSourceStatus { Available, Unavailable, NotImplemented };`; `class IDataSource { public: virtual ~IDataSource() = default; virtual DataSourceStatus status() const = 0; virtual const char* unavailable_reason() const = 0; };`
- Create: `src/data/data_source_sp.hpp`, `src/data/data_source_sp.cpp` — `class SinglePlayerDataSource : public IDataSource { public: DataSourceStatus status() const override; const char* unavailable_reason() const override; };` — `status()` returns `DataSourceStatus::NotImplemented`, `unavailable_reason()` returns `"native entity/world reading not built yet (Stage 4)"`
- Create: `src/data/data_source_mp.hpp`, `src/data/data_source_mp.cpp` — `class MultiplayerDataSource : public IDataSource { public: DataSourceStatus status() const override; const char* unavailable_reason() const override; };` — `status()` returns `DataSourceStatus::NotImplemented`, `unavailable_reason()` returns `"native entity/world reading not built yet (Stage 4); multiplayer data additionally needs a server-side broadcast opt-in (see mp.item_catalog's note for the one exception already working)"`
- Test: `tests/native/test_data_source.cpp` (new)
- Modify: `CMakeLists.txt` (add the four new sources to `kt_v2_portable`, the test file to `kt_v2_native_tests`)

**Interfaces:**
- Produces: `kt::IDataSource`, `kt::DataSourceStatus`, `kt::SinglePlayerDataSource`, `kt::MultiplayerDataSource`
- Consumes: nothing from earlier tasks

- [ ] **Step 1: Write the failing test**

```cpp
// tests/native/test_data_source.cpp
#include "test.hpp"
#include "data/data_source_sp.hpp"
#include "data/data_source_mp.hpp"

using namespace kt;

TEST(sp_data_source_honestly_reports_not_implemented_not_fake_success) {
    SinglePlayerDataSource sp;
    CHECK(sp.status() == DataSourceStatus::NotImplemented);
    CHECK(std::string(sp.unavailable_reason()).size() > 0);
}

TEST(mp_data_source_honestly_reports_not_implemented_not_fake_success) {
    MultiplayerDataSource mp;
    CHECK(mp.status() == DataSourceStatus::NotImplemented);
    CHECK(std::string(mp.unavailable_reason()).size() > 0);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `ninja -C build kt_v2_native_tests`
Expected: FAIL to build — `data/data_source_sp.hpp` does not exist yet.

- [ ] **Step 3: Implement the four files**

As specified above.

- [ ] **Step 4: Run test to verify it passes**

Run: `ninja -C build kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: both new tests `[ok]`; every earlier test still `[ok]`.

- [ ] **Step 5: Commit**

```bash
git add src/data tests/native/test_data_source.cpp CMakeLists.txt
git commit -m "KCD2Trainer-V2: IDataSource abstraction with honest SP/MP stubs"
```

---

## Task 7: Renderer integration point (no D3D12 yet)

**Files:**
- Create: `src/render/renderer.hpp` — `enum class RendererStatus { Active, NotImplemented };`; `class IRenderer { public: virtual ~IRenderer() = default; virtual RendererStatus status() const = 0; };`; `class NullRenderer : public IRenderer { public: RendererStatus status() const override { return RendererStatus::NotImplemented; } };`
- Test: `tests/native/test_renderer.cpp` (new)
- Modify: `CMakeLists.txt` (add `test_renderer.cpp` to `kt_v2_native_tests`; `renderer.hpp` is header-only, no new `.cpp` to add)

**Interfaces:**
- Produces: `kt::IRenderer`, `kt::RendererStatus`, `kt::NullRenderer` — Stage 2's D3D12 renderer implements `IRenderer` against this same interface, so Stage 2 needs no change to anything built in Stage 1
- Consumes: nothing from earlier tasks

- [ ] **Step 1: Write the failing test**

```cpp
// tests/native/test_renderer.cpp
#include "test.hpp"
#include "render/renderer.hpp"

TEST(null_renderer_honestly_reports_not_implemented) {
    kt::NullRenderer r;
    CHECK(r.status() == kt::RendererStatus::NotImplemented);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `ninja -C build kt_v2_native_tests`
Expected: FAIL to build — `render/renderer.hpp` does not exist yet.

- [ ] **Step 3: Implement `renderer.hpp`**

As specified above.

- [ ] **Step 4: Run test to verify it passes**

Run: `ninja -C build kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: new test `[ok]`; every earlier test still `[ok]`.

- [ ] **Step 5: Commit**

```bash
git add src/render tests/native/test_renderer.cpp CMakeLists.txt
git commit -m "KCD2Trainer-V2: IRenderer integration point for the future D3D12 stage"
```

---

## Task 8: DLL entry point wiring Tasks 2, 5, 6, 7 together

A minimal `DllMain` only (`KCD2Trainer-SP/src/trainer/dllmain.cpp`'s own pattern: `DisableThreadLibraryCalls` plus one `CreateThread`, nothing else under the loader lock). All real work is in two named, non-`DllMain` entry points, `InitializeTrainer`/`ShutdownTrainer`, called from that thread and from detach.

**Files:**
- Create: `src/dll/attach_summary.hpp`, `src/dll/attach_summary.cpp` — `std::string build_attach_summary(const FeatureRegistry& reg, DataSourceStatus sp, DataSourceStatus mp, RendererStatus renderer);` returns one line, e.g. `"features: 105 total, 0 implemented, 0 tested, 1 unavailable, 104 not_implemented | sp_data: not_implemented | mp_data: not_implemented | renderer: not_implemented"` (exact counts come from `reg.count(...)` for each of the four `FeatureStatus` values, in that order)
- Create: `src/dll/trainer_entry.hpp` — `namespace kt { void InitializeTrainer(HMODULE module); void ShutdownTrainer(); }`
- Create: `src/dll/trainer_entry.cpp` — `InitializeTrainer`: `paths::ensure_dirs()`, `log::open(paths::logs_dir() + L"\\trainer.log")`, logs `"KCD2Trainer-V2 attached"`, builds `EngineVtables`/`GenvVote` via Task 2's `find_engine_vtables`/`vote_genv` against the current process image (best-effort: log whatever is found, including failure, never assert success) and logs the result, constructs `build_default_registry()`, `SinglePlayerDataSource`, `MultiplayerDataSource`, `NullRenderer`, logs `build_attach_summary(...)`'s result. `ShutdownTrainer`: logs `"KCD2Trainer-V2 detaching"`, calls `log::close()`.
- Create: `src/dll/entry.cpp` — `BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID)`: on `DLL_PROCESS_ATTACH`, `DisableThreadLibraryCalls(module)` then `CreateThread` running a small local function that calls `kt::InitializeTrainer(module)`; on `DLL_PROCESS_DETACH`, calls `kt::ShutdownTrainer()`; returns `TRUE` in both cases. No engine/registry/data-source/renderer code is reachable from this file directly — only through `trainer_entry.hpp`.
- Test: `tests/native/test_attach_summary.cpp` (new; neither `DllMain` nor `InitializeTrainer`/`ShutdownTrainer` are unit-tested — they call real Windows APIs and open real files, exactly like `KCD2Trainer-SP/src/trainer/core/app.cpp`'s equivalent is not unit-tested either. `build_attach_summary` is the pure, testable part, and it is tested.)
- Modify: `CMakeLists.txt` (add `src/dll/attach_summary.cpp` and `src/dll/trainer_entry.cpp` to `kt_v2_portable`; add `test_attach_summary.cpp` to `kt_v2_native_tests`; add a `KCD2TrainerV2` `SHARED` library target with sources `src/dll/entry.cpp`, `OUTPUT_NAME "KCD2Trainer-V2"`, `PREFIX ""`, linking `kt_v2_portable`)

**Interfaces:**
- Consumes: Task 2's `find_engine_vtables`/`vote_genv`; Task 5's `FeatureRegistry`/`build_default_registry`/`FeatureStatus`; Task 6's `DataSourceStatus`/`SinglePlayerDataSource`/`MultiplayerDataSource`; Task 7's `RendererStatus`/`NullRenderer`
- Produces: `kt::build_attach_summary(const FeatureRegistry&, DataSourceStatus, DataSourceStatus, RendererStatus) -> std::string`; `kt::InitializeTrainer(HMODULE)`, `kt::ShutdownTrainer()`; the real `KCD2Trainer-V2.dll` binary

- [ ] **Step 1: Write the failing test**

```cpp
// tests/native/test_attach_summary.cpp
#include "test.hpp"
#include "dll/attach_summary.hpp"
#include "features/registry.hpp"

using namespace kt;

TEST(attach_summary_reports_true_feature_counts_not_a_fixed_string) {
    FeatureRegistry r;
    r.add(FeatureDescriptor{"a", Category::System, Profile::Both, FeatureStatus::NotImplemented});
    r.add(FeatureDescriptor{"b", Category::System, Profile::Both, FeatureStatus::Unavailable, "reason"});
    std::string s = build_attach_summary(r, DataSourceStatus::NotImplemented, DataSourceStatus::NotImplemented,
                                          RendererStatus::NotImplemented);
    CHECK(s.find("2 total") != std::string::npos);
    CHECK(s.find("1 unavailable") != std::string::npos);
    CHECK(s.find("1 not_implemented") != std::string::npos);
    CHECK(s.find("0 implemented") != std::string::npos);
}
```

- [ ] **Step 2: Run test to verify it fails**

Run: `ninja -C build kt_v2_native_tests`
Expected: FAIL to build — `dll/attach_summary.hpp` does not exist yet.

- [ ] **Step 3: Implement `attach_summary.{hpp,cpp}`, `trainer_entry.{hpp,cpp}` and `entry.cpp`**

As specified above.

- [ ] **Step 4: Run test to verify it passes**

Run: `ninja -C build kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: new test `[ok]`; every earlier test still `[ok]` (now 11 test files, 0 failures).

- [ ] **Step 5: Build the DLL itself**

Run: `ninja -C build KCD2TrainerV2`
Expected: links cleanly, produces `build/KCD2Trainer-V2.dll`.

- [ ] **Step 6: Commit**

```bash
git add src/dll tests/native/test_attach_summary.cpp CMakeLists.txt
git commit -m "KCD2Trainer-V2: minimal DllMain delegating to InitializeTrainer/ShutdownTrainer"
```

---

## Task 9: Build/test script, full regression, and proof KCD2Trainer-SP is untouched

**Files:**
- Create: `scripts/test.sh` — configures (`cmake -S . -B build -G Ninja`), builds `kt_v2_native_tests KCD2TrainerV2Loader KCD2TrainerV2`, runs `./build/kt_v2_native_tests.exe`, exits non-zero on any failure (mirrors `KCD2Trainer-SP/scripts/test.sh`'s structure, trimmed to what V2 has so far: no Lua step, no fixtures)
- Create: `docs/MANUAL_SMOKE_TEST.md` — the real-game injection check this stage cannot automate: start Kingdom Come: Deliverance II, run `build/KCD2Trainer-V2.exe`, confirm it injects (tray icon shows "Active"), confirm `%LOCALAPPDATA%\KCD2Trainer-V2\logs\trainer.log` exists and contains the `DllMain` attach line and the `build_attach_summary` line, confirm `%LOCALAPPDATA%\KCD2Trainer\logs\trainer.log` (v1's, untouched) still has its own last-modified time unchanged if v1 is not also running. Marked explicitly: this step needs the real game and has not been run yet; nothing in this plan claims it has passed until a human actually runs it and reports the result.
- No modifications anywhere under `C:\Users\lukib\Documents\KCD2Trainer-SP\`

**Interfaces:**
- Consumes: every earlier task's build targets

- [ ] **Step 1: Write `scripts/test.sh`**

Bash script per the description above; `chmod +x scripts/test.sh`.

- [ ] **Step 2: Run it from a clean build directory**

Run: `rm -rf build && ./scripts/test.sh`
Expected: configures, builds `kt_v2_native_tests.exe`, `KCD2Trainer-V2.exe`, `KCD2Trainer-V2.dll` with no errors; test run reports `11 tests, 0 failures` (one test file per Task 1, 2, 3, 4, 5, 6, 7, 8 — `test_paths`, `test_engine`, `test_install_check`, `test_loader_paths`, `test_feature_registry`, `test_data_source`, `test_renderer`, `test_attach_summary` — eight files; exact test-case count is whatever the sum of all `TEST(...)` blocks across them comes to, printed by the run).

- [ ] **Step 3: Verify no file in `KCD2Trainer-V2` references `KCD2Trainer-SP`**

Run: `grep -rn "KCD2Trainer-SP" --include=*.cpp --include=*.hpp --include=CMakeLists.txt .` (run from the `KCD2Trainer-V2` root)
Expected: no output — nothing in the new project includes, links against, or hardcodes a path into the old one.

- [ ] **Step 4: Verify KCD2Trainer-SP is untouched**

Run: `find /c/Users/lukib/Documents/KCD2Trainer-SP -newer <a file timestamped before this stage began> -type f` (or compare a `git status`/checksum snapshot taken before Task 1 against one taken now)
Expected: no output — no file under `KCD2Trainer-SP` has changed during this stage.

- [ ] **Step 5: Write `docs/MANUAL_SMOKE_TEST.md`**

As described above.

- [ ] **Step 6: Commit**

```bash
git add scripts/test.sh docs/MANUAL_SMOKE_TEST.md
git commit -m "KCD2Trainer-V2: Stage 1 build/test script and manual smoke-test procedure"
```
