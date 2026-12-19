# Manual smoke test (not yet run)

Stage 1 built and unit-tested the native core, loader, injector port, Feature Registry,
`IDataSource`/`IRenderer` stubs and a minimal DLL entry point. None of this has been run against the
real game: `kt_v2_native_tests.exe` runs against synthetic fixtures (`tests/native/synthetic_image.hpp`,
a fake PE image and fake heap), not `WHGame.dll`. Per `KCD2Trainer-SP/CLAUDE.md`'s rule for this
project ("No feature has been verified in the real game"), nothing here is claimed to work in game.

The one check that genuinely needs the real game, to be run manually before any further stage adds
real engine hooking:

1. Build the loader and DLL: `cmake -S . -B build -G Ninja && ninja -C build` (MSYS2 UCRT64 shell).
2. Copy `build/KCD2Trainer-V2.exe` and `build/KCD2Trainer-V2.dll` into one folder.
3. Start `KCD2Trainer-V2.exe`, then start Kingdom Come: Deliverance II (Steam, GOG or Game Pass; any
   install location).
4. Expected, if the install/injection logic ported in Tasks 3-4 still behaves as it did in
   KCD2Trainer-SP: the tray icon status changes from "Waiting for Kingdom Come: Deliverance II" to
   "Game starting" to "Trainer loaded." within a few seconds of the game process starting.
5. Check `%LOCALAPPDATA%\KCD2Trainer-V2\logs\loader.log` for a `verified install:` line and
   `%LOCALAPPDATA%\KCD2Trainer-V2\logs\trainer.log` for the `KCD2Trainer-V2 attached` block
   (`build_attach_summary`'s output: feature counts, data source and renderer status - all stubs at
   Stage 1, so "not implemented" for both is the expected, correct result here, not a failure).
6. Confirm KCD2Trainer-SP, if also installed, still starts and injects normally and that the two
   trainers do not interfere (distinct window class, distinct autostart registry value, distinct
   `%LOCALAPPDATA%` folder, distinct DLL module-name prefix check in `is_trainer_module_name`).

This test has not been run. Running it is the first task of the real-game verification that must
happen before any feature in the Feature Registry can move from `NotImplemented` to `Implemented` or
`Tested`.

Known, deliberate limitation (Stage 2A, Task 9): an explicit `FreeLibrary` of `KCD2Trainer-V2.dll` removes the
D3D12/DXGI vtable hooks and the input subclass, but does not release the GPU/ImGui state (it is leaked until the
host process exits), because that teardown deadlocks under the loader lock during `FreeLibrary`. Process termination
does no teardown at all. No code in this project calls `FreeLibrary` on this DLL today.
