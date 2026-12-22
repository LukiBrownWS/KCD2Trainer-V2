# Manual real-game test procedure — Stage 2A (D3D12 renderer core)

**Status: procedure only, not yet run.** Writing this document is Task 10 Step 1 of the
Stage 2A plan. Running it (Task 10 Step 2) is reserved for a human tester with a real
Kingdom Come: Deliverance II install — no automated agent can launch and interact with the
game. Per this project's standing rule ("no feature is described as working in game unless
it was actually tested there"), nothing in this file is a claim that any Stage 2A feature
works in the real game. The results of actually running this procedure belong in a separate
report, not in this file.

## Rules for the tester

- **Never mark an item "Pass" without having actually performed that exact step and observed
  the exact result it asks for.** A plausible guess is not a pass.
- If a step cannot be attempted at all (missing hardware, game version lacks a trigger for a
  condition, time constraints, etc.), record it as **"Could not test: <reason>"** — never as
  Pass and never as Fail. This is a first-class, expected outcome for some items (e.g. you may
  not be able to force a real device-removed/reset event at will).
- For every item, write down what you actually observed (the log line that appeared, the
  number you saw, what the screen showed), not just a checkbox. Quote log lines verbatim where
  the step asks for a log line.
- If something crashes or behaves unexpectedly, keep going with the remaining items where
  possible (restart the game/trainer first if needed), and record the crash as its own finding
  with as much detail as you can capture (last few `trainer.log` lines, whether the game or the
  trainer process died, any Windows Error Reporting dialog text).
- Record the build commit hash, the game's version/build, and the Windows version you tested
  on at the top of your results, since these results are specific to that combination.

## 0. Build and deploy (baseline, from `docs/MANUAL_SMOKE_TEST.md`)

This reuses the existing project procedure for building and placing the trainer next to a
running game; it is not repeated in full detail here.

1. Build: `cmake -S . -B build -G Ninja && ninja -C build` (MSYS2 UCRT64 shell).
2. Copy `build/KCD2Trainer-V2.exe` and `build/KCD2Trainer-V2.dll` into one folder.
3. Start `KCD2Trainer-V2.exe`, then start Kingdom Come: Deliverance II (Steam, GOG or Game
   Pass; any install location).
4. Confirm the tray icon reaches "Trainer loaded." as in the baseline procedure.
5. Keep `%LOCALAPPDATA%\KCD2Trainer-V2\logs\trainer.log` open (e.g. `Get-Content -Wait` /
   `tail -f`) for the duration of the test — most of the steps below are checked against it.

Record: Pass / Fail / Could not test, plus the actual tray-icon sequence observed.

## 1. Startup install retry/success line

Task 7 added a bounded install retry loop around `Dx12Renderer::try_install()` in
`src/dll/trainer_entry.cpp`.

- On success, look for (attempt number will vary, typically `1`):
  ```
  Dx12Renderer: try_install() succeeded on attempt <N>
  ```
  (exact source: `log::info("Dx12Renderer: try_install() succeeded on attempt " + std::to_string(attempt));`)
- If every attempt is exhausted, look for instead:
  ```
  Dx12Renderer: try_install() failed after <N> attempts - <unavailable_reason>
  ```
  (exact source: `log::warn("Dx12Renderer: try_install() failed after " + std::to_string(kInstallAttempts) + " attempts - " + g_renderer->unavailable_reason());`)

**Record which of the two actually appeared, with the exact line (including the attempt
number and, in the failure case, the reason text), not an assumption that the success line
appeared.**

Pass/Fail/Could not test — actual line observed:

## 2. Cross-instance liveness diagnostic (ten seconds after install)

Task 7's read-only background diagnostic (`src/render/liveness_diagnostic.cpp`) logs exactly
once, ~10 seconds after a successful `try_install()`. Per the final whole-branch review's
Finding I2, this is now **two separately logged outcomes**, not one combined line — a Present
firing on some vtable-shared-but-unrelated instance used to be able to make this diagnostic
falsely report success even though the swap-chain-creation hook itself never actually captured
a queue/hwnd pairing to draw against. **Do not assume the optimistic outcome for either line —
record whichever one actually printed, for both lines separately.**

Swap-chain-creation signal (did this hook capture a real queue/hwnd/swap-chain pairing at all):
- Captured:
  ```
  liveness diagnostic: independent swap-chain creation observed within 10s - this hook captured a real queue/hwnd/swap-chain pairing to draw against
  ```
- Not captured:
  ```
  liveness diagnostic: no independent swap-chain creation observed after 10s - this hook has not captured any real queue/hwnd/swap-chain pairing; the renderer cannot draw even if Present itself is being intercepted
  ```

Present signal (vtable-sharing hypothesis):
- Held (a second, independent, non-dummy Present was observed):
  ```
  liveness diagnostic: independent Present observed within 10s - vtable-sharing hypothesis held for this build/driver
  ```
- Did not hold for this build/driver (no independent Present seen):
  ```
  liveness diagnostic: no independent Present observed after 10s - hook is installed but has not intercepted the real game; vtable sharing may not hold for this build/driver
  ```

(All four strings are built with `std::snprintf` from the literal templates in
`liveness_diagnostic.cpp`'s `run_diagnostic`; `%llds` is replaced by the delay in seconds,
which Task 7 calls with 10.)

**Record both exact lines that appeared.** If both outcomes are the optimistic one, the
proof-of-life window in step 3 should be expected to actually render over the game. If either
line reports the pessimistic outcome, say so plainly and expect step 3 to likely fail or show
nothing — do not paper over that by skipping to step 3 and reporting it as a pass anyway.

Pass/Fail/Could not test — actual lines observed (both signals):

## 3. INSERT opens the proof-of-life window, frame count increases

1. In-game, press `INSERT`.
2. Confirm an ImGui window titled **"KCD2Trainer-V2 - Stage 2A"** is drawn on top of the
   actual rendered game frame (not a separate black/blank window, not absent).
3. Confirm it shows a line `D3D12 renderer: Active` (source: `src/render/proof_of_life.cpp`,
   `draw_proof_of_life`). If it instead shows `NotImplemented` or `Error`, record that exactly
   — that is a real, reportable outcome, not a step to silently retry until it says `Active`.
4. Confirm the line `Frames presented since last (re)init: <N>` shows a non-zero value that
   visibly increases (watch it for a couple of seconds; it should count up every frame).
5. Confirm the window also shows the line `Press INSERT or ESC to close.` (source:
   `proof_of_life.cpp` line 18) — this is a quick way to confirm you are looking at the real
   proof-of-life window and not something else drawn by the game or another overlay.

Record: window title seen, status text seen, frame-count behavior (did it increase, stay at
0, not appear at all), and whether the "Press INSERT or ESC to close." line was present —
Pass/Fail/Could not test.

## 4. Mouse-look capture while menu open, release on close (INSERT and ESC, separately)

Run this as **two separate runs** — once closing with INSERT again, once closing with ESC —
since the brief calls these out as distinct cases to verify independently.

### 4a. Close via INSERT
1. Press `INSERT` to open the menu.
2. Confirm the expected behavior plainly: with the cursor over an ImGui window, camera look
   does not turn; with the cursor off any ImGui widget (still over the bare game view, menu
   still open), camera look does turn (see Section 5 for the nuance of testing this transition
   without closing the menu).
3. Press `INSERT` again to close the menu.
4. Confirm mouse-look returns to the game **immediately** — no delay, no need to click into
   the game window first.

### 4b. Close via ESC
1. Press `INSERT` to open the menu.
2. Press `ESC` to close it.
3. Confirm mouse-look returns to the game immediately, same as 4a.

Record for each of 4a and 4b separately: Pass/Fail/Could not test, with what was actually
observed (any input lag, any case where the camera stayed captured, any crash).

## 5. `WantCaptureMouse` passthrough without closing the menu

This checks Task 6's per-message gating specifically (the menu stays open, only the capture
state changes based on cursor position):

1. Press `INSERT` to open the menu.
2. Move the mouse so the cursor is over an ImGui widget/window — confirm mouse movement does
   not turn the camera (ImGui has capture).
3. Without closing the menu, move the mouse off of any ImGui widget, onto the bare game view
   (menu still open on screen).
4. Confirm camera look resumes **immediately**, while the menu is still visibly open — this
   should not require closing the menu first.
5. Move back onto a widget and confirm capture returns.

Record: Pass/Fail/Could not test, with the actual behavior observed at each transition.

## 6. Resize/maximize while menu open

1. With the menu open (`INSERT`), resize the game window (if windowed) or toggle
   maximize/restore.
2. Confirm no crash during the resize.
3. Confirm the game continues rendering afterward, and the proof-of-life window (if still
   toggled open) continues to update/draw correctly at the new size (no stretched, torn, or
   stale-looking frame).
4. Check `trainer.log` for any error/warn lines logged during or after the resize.

Record: Pass/Fail/Could not test, with the exact log output (if any) and any visual artifact
observed.

## 7. Alt-Tab out and back while menu open

1. With the menu open, Alt-Tab out of the game, wait a few seconds, Alt-Tab back in.
2. Confirm no crash.
3. If (and only if) the game actually reports a device-removed/reset event — this may not be
   reliably reproducible by Alt-Tab alone on every system, so treat "nothing happened" as a
   legitimate, recordable outcome rather than something to force — confirm a reinit actually
   happened and the proof-of-life window is functional afterward. **There is no dedicated
   reinit-success log line to search for**: `Dx12Renderer`'s reinit path
   (`src/render/dx12_renderer.cpp`, around `++reinit_count_; frame_count_ = 0;`) only
   increments an internal counter and resets the frame counter — it does not call
   `log::info`/`log::warn`/`log::error` on the success path (those exist only for failure
   cases elsewhere in the file). The actually-observable signal is the proof-of-life window's
   own `Frames presented since last (re)init: <N>` counter (see Section 3): confirm it drops
   back down to a low value and then rises again after the Alt-Tab, and confirm the window
   still reports `D3D12 renderer: Active` afterward rather than staying in `Error`.
4. If no device-loss event occurred, record that explicitly (e.g. "Could not test the
   reinit-after-device-loss path: Alt-Tab did not trigger a device-removed/reset event on this
   system/driver").

Record: Pass/Fail/Could not test for the no-crash check, and separately for the
reinit-after-device-loss check (these are two distinct things — do not collapse them into one
verdict).

## 8. Extended toggle soak — GPU memory growth

1. Open Task Manager (Details tab, add "Dedicated GPU memory" / "GPU memory" column for the
   game's process) or an equivalent GPU memory monitor.
2. Over several minutes, repeatedly toggle the menu open and closed (`INSERT`/`ESC`) at a
   comfortable pace while watching GPU memory usage for the game's process.
3. Confirm GPU memory usage does not show sustained, unexplained growth over the toggle cycles
   (some fluctuation from normal game activity is expected and not a failure by itself — look
   for a trend that keeps climbing specifically correlated with toggling, not just engine
   noise).

Record: Pass/Fail/Could not test, with the actual duration tested, number of toggles
(approximate), and the memory numbers/trend observed (e.g. "stable around X MB over Y
minutes / N toggles" or "grew from X MB to Y MB over N toggles").

## 9. Normal game close while trainer is injected

1. With the trainer injected and the game running normally (menu open or closed, either is
   fine — note which), close the game through its own normal exit (in-game quit to desktop, or
   closing its window), **not** by killing the trainer process or forcing an unload.
2. Confirm no crash (no Windows Error Reporting dialog, no hang).
3. Check `trainer.log`'s final lines. A normal game close is process termination, which is a
   `DLL_PROCESS_DETACH` call with a non-null `lpvReserved`. **Updated 2026-12-22 (final-audit
   fix):** this branch used to log a line here, but that log call was removed — it took
   `log.cpp`'s own mutex, and `ExitProcess()` could have already killed another thread while it
   held that same mutex mid-write, which would hang `DllMain` (and so hang the whole game's exit)
   forever. The real cost of removing it, flagged by the independent review of this fix: the old
   line was flushed to disk immediately and was actually readable after the game closed — exactly
   what this test step used to check — so a normal game close now produces **no new line at all**
   in `trainer.log` at this point (the last line will be whatever was logged before close, not a
   detach-specific line). **Expected result: no `KCD2Trainer-V2 detaching: process terminating...`
   line appears** — its absence is now the PASS condition, not a discrepancy.

   Note: this project's `UnloadTrainerHooksOnly()` path (explicit `FreeLibrary`, not a game
   close) still logs a line — `KCD2Trainer-V2 detaching: hooks removed; GPU/ImGui state
   intentionally not released` — but nothing in this project calls `FreeLibrary` on this DLL
   today. **If that line appears after what was supposed to be a normal game close, record that
   discrepancy explicitly** — it would mean the close path taken was not what this document
   expected (e.g. the game called `FreeLibrary` on this DLL itself, which would be new and
   unexpected behavior worth investigating).

Record: Pass/Fail/Could not test, plus the exact last few `trainer.log` lines captured at
close.

## 10. Late injection (Finding I2) — KNOWN LIMITATION, not a verified fix

**Correction (post-fix re-review):** the original version of this section claimed the
slot-10 (`IDXGIFactory::CreateSwapChain`) hook fixes late injection. That claim was wrong and
has been removed. A swap chain created **before** `install()` finishes patching the vtables is
never seen by either creation hook (`CreateSwapChainForHwnd` or the legacy `CreateSwapChain`) —
hooking an additional vtable slot cannot retroactively observe a call that already happened on
the unpatched original function. `reinit_gpu_resources()` has no pending hwnd/queue entry for
such a chain and fails immediately (`dx12_renderer.cpp`, the "missing hwnd/queue/swap-chain"
early-return path), so the renderer is expected to stay stuck at `Error`/`NotImplemented` in
this exact scenario — **this is a known, currently-unresolved gap, not a regression to chase.**
A real fix needs a different capture path (e.g. walking existing swap chains at attach time) and
is out of scope for this stage.

What the slot-10 hook *does* fix: a game that creates or **recreates** its swap chain through the
older `IDXGIFactory::CreateSwapChain` entry point **after** the trainer's hooks are already
installed (for example, a chain recreated during a fullscreen/exclusive-mode toggle or a custom
device-lost recovery path that happens to use the legacy call instead of `CreateSwapChainForHwnd`).
This step tests that narrower case, not full late injection.

1. Start Kingdom Come: Deliverance II **first**, and let it reach its main menu (fully
   rendering, not still loading).
2. Only then start `KCD2Trainer-V2.exe` and inject into the already-running game process.
3. Confirm the tray icon still reaches "Trainer loaded."
4. Check `trainer.log` for the install retry/success line (see item 1). **Expect the renderer to
   stay in `Error`/`NotImplemented`** and the liveness diagnostic to report "Present observed"
   but NOT "swap-chain creation observed" (see item 2) — record whichever of the two actually
   happened, since either outcome is informative, but a stuck renderer here is the expected
   result, not a new bug.
5. Press `INSERT`. The proof-of-life window is **not expected** to appear in this scenario (see
   above). If it unexpectedly does appear, record that explicitly — it would mean the game
   happens to recreate its chain in a way this trainer can still catch, which is useful to know
   but should not be assumed.

Record: Pass/Fail/Could not test, against the **expected** outcome above (renderer stuck, no
window) rather than against a hoped-for success. Note the exact log lines seen either way.

## 11. No `imgui.ini` left in the game's own installation folder (Finding I1)

The final whole-branch review found that ImGui's default `io.IniFilename`/`io.LogFilename` are
relative to the game process's current working directory, which could write `imgui.ini`
(and/or an ImGui debug log) directly into the game's own install folder — violating this
project's rule that all trainer data stays under `%LOCALAPPDATA%\KCD2Trainer-V2`. The fix sets
both to `nullptr` right after `ImGui::CreateContext()`.

1. After a normal session (trainer injected, menu opened/closed a few times via `INSERT`/`ESC`,
   game closed normally as in item 9), check the game's own installation folder (where its
   `.exe` lives, i.e. the current working directory the game process actually ran with — not
   the folder you placed `KCD2Trainer-V2.exe`/`.dll` in, if different).
2. Confirm no `imgui.ini` (or any other ImGui-written file, such as an ImGui debug log) appears
   there, either newly created or with an updated modification time from before the session.

Record: Pass/Fail/Could not test, and if any such file is found, its exact name and path.

## 12. Raw input (`WM_INPUT`) mouse-look: current state and remaining limitations

Real-game testing found the camera kept turning with the menu open regardless of menu/toggle
state, even though the host-testable `should_swallow()`/`InputMessageQueue` unit tests all passed.
Root cause: this stage's input hook (`src/render/win32_input.cpp`) only ever gated standard Win32
window messages (`WM_MOUSEMOVE`, `WM_LBUTTONDOWN`, etc.) via the WndProc subclass; `WM_INPUT` was
always forwarded to the game untouched. Kingdom Come: Deliverance II (CryEngine-family) commonly
reads mouse-look via raw input, which never generates `WM_MOUSEMOVE` for that purpose at all.

This is now addressed for the WndProc-level case:

- `WM_INPUT` carrying mouse-type data (`RAWINPUTHEADER::dwType == RIM_TYPEMOUSE`) is now swallowed
  whenever the menu is simply **open** — deliberately not hover-gated the way legacy mouse
  messages are, because raw input carries *relative* motion with no absolute screen position, and
  a raw-input-driven mouselook game's own cursor re-centering/clipping could otherwise prevent
  ImGui's hover flag from ever becoming true while the menu is open.
- `WM_INPUT` carrying keyboard/HID-type data (`RIM_TYPEKEYBOARD`/`RIM_TYPEHID`) is correctly left
  **untouched** — it is never swallowed, so a keyboard key-up delivered via raw input cannot be
  lost even while the menu is open and the cursor happens to be hovering an ImGui window.
- A swallowed mouse-type `WM_INPUT` still returns through `DefWindowProcW` (not a bare `0`), so the
  system's own per-`WM_INPUT` internal cleanup (required by Microsoft's own documentation) still
  runs every time, even while the menu stays open.

**Limitations that remain genuinely unresolvable by this project's own WndProc-subclass design** —
documented honestly rather than guessed at:

- **Buffered raw input (`GetRawInputBuffer`)**: if the game reads raw input directly from the OS's
  raw-input queue via `GetRawInputBuffer()` instead of per-message `WM_INPUT` + `GetRawInputData()`
  in its own WndProc, this fix cannot see or intercept that traffic at all — it never reaches any
  WndProc.
- **DirectInput device polling**: if the game reads mouse-look via `IDirectInputDevice8::GetDeviceState()`
  (or similar), that bypasses the Win32 window message queue entirely; no WndProc-level fix,
  including this one, could ever intercept it.
- **`RIDEV_NOLEGACY` registration**: if the game registers its raw-input devices with the
  `RIDEV_NOLEGACY` flag, Windows stops generating legacy `WM_LBUTTONDOWN`/`WM_LBUTTONUP`/etc. for
  that device entirely — which would break ImGui's own mouse clicks regardless of anything this
  project does, independent of the mouse-look question.

Only the user's next real-game test can tell whether any of this actually resolves the originally
reported symptom (camera keeps turning with the menu open) — the fix here targets the most likely
mechanism given KCD2's engine family, but is not proven against the real, closed-source game.

When running item 4/5 above, if camera look is still observed to continue turning while the menu
is open after this fix, record this explicitly as "observed — fix did not resolve it; possibly
buffered raw input, DirectInput polling, or `RIDEV_NOLEGACY` per the limitations above" rather than
as an unexplained failure.

## Summary table (fill in after running)

| # | Item | Result (Pass / Fail / Could not test) | Actual observation |
|---|------|----------------------------------------|---------------------|
| 0 | Build/deploy baseline | | |
| 1 | Install retry/success line | | |
| 2 | Liveness diagnostic outcome | | |
| 3 | INSERT opens window, frame count increases | | |
| 4a | Mouse-look capture/release via INSERT | | |
| 4b | Mouse-look capture/release via ESC | | |
| 5 | WantCaptureMouse passthrough without closing menu | | |
| 6 | Resize/maximize while menu open | | |
| 7a | Alt-Tab: no crash | | |
| 7b | Alt-Tab: reinit-after-device-loss | | |
| 8 | Extended toggle soak / GPU memory | | |
| 9 | Normal game close | | |
| 10 | Late injection (Finding I2) | | |
| 11 | No imgui.ini left in game folder (Finding I1) | | |
| 12 | Raw input/DirectInput mouse-look limitation observed? | | |

Build/commit tested: _____  Game version: _____  Windows version: _____  Date: _____
