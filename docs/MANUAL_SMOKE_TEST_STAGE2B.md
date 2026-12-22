# Manual real-game test procedure — Stage 2B (Player State Panel, Single Player)

**Status: procedure only, not yet run.** Per this project's standing rule ("no feature is
described as working in game unless it was actually tested there"), nothing in this file is a
claim that the Player State Panel works in the real game. The results of actually running this
procedure belong in a separate report, not in this file. `docs/PROJECT_STATE.md` must not be
updated to say this feature is real-game verified until a tester has actually completed this
procedure and reported the result.

## Rules for the tester

Same rules as `docs/MANUAL_SMOKE_TEST_STAGE2A.md` — repeated here for a reader who only opens
this file:

- **Never mark an item "Pass" without having actually performed that exact step and observed
  the exact result it asks for.** A plausible guess is not a pass.
- If a step cannot be attempted, record it as **"Could not test: <reason>"** — never as Pass and
  never as Fail.
- For every item, write down what you actually observed (the log line that appeared, the number
  you saw, what the panel showed), not just a checkbox. Quote log lines verbatim.
- If something crashes or behaves unexpectedly, keep going with the remaining items where
  possible, and record the crash with as much detail as you can capture (last `trainer.log`
  lines, whether the game or the trainer process died).
- Record the build commit hash (or these SHA256 checksums), the game's version/build, the game
  mode (Single Player — this feature is not wired up for Multiplayer at all yet), and the
  Windows version you tested on.

## 0. Build and deploy

Same as `docs/MANUAL_SMOKE_TEST_STAGE2A.md` section 0: build, copy `KCD2Trainer-V2.exe` and
`KCD2Trainer-V2.dll` into one folder, start the loader, then start the game, confirm the tray
icon reaches "Trainer loaded.", keep `trainer.log` open (`Get-Content -Wait` / `tail -f`).

## 1. Engine attach and tick-hook install (attach-time log lines)

`src/dll/trainer_entry.cpp`'s `InitializeTrainer()` tries up to 5 times (200ms apart) to attach
to the engine and install the main-thread tick hook, logging each outcome.

- On a successful attach, look for:
  ```
  GameEngine: attach() succeeded on attempt <N>
  ```
- Then, on a successful hook install:
  ```
  tick_hook: CharacterManager::Update hooked - player-state polling active
  ```
- If attach failed after all attempts, look for instead:
  ```
  GameEngine: attach() failed after 5 attempts - <reason> (player.state_panel will report Unavailable for this session)
  ```
- If attach succeeded but the hook install failed, look for:
  ```
  tick_hook: main_tick_hook_install() failed - <reason> (player.state_panel will report Unavailable for this session)
  ```
- The attach summary line logged right after should show `0 real-game verified` and `1 tested`
  in its `features:` count (the `player.state_panel` entry) — confirm the number, since it is
  meant to change only once a real test (this one) actually passes.

**Record which lines actually appeared, verbatim, and whether attach/hook succeeded.** This step
is the gate for every step below: if either failed, steps 2-5 are expected to show "Unavailable"
and should be recorded as such, not as a failure of the panel itself.

## 2. Panel appears and shows a value in an active Single Player session

1. Load an actual Single Player save (not the main menu, not a cutscene) and get control of
   Henry.
2. Open the trainer overlay (the existing INSERT/menu toggle).
3. Look for a window titled "KCD2Trainer-V2 - Player State (Single Player)".

**Record:** did the panel appear at all? Did it show "Health: <number>" / "Stamina: <number>",
or "Unavailable" with a reason? Quote the exact text shown.

## 3. The displayed numbers match the game's own stats

This is the actual real-game verification step for this feature — do not skip it.

1. With the panel visible and showing numbers, open the game's own character/stats screen (or
   note your visibly-depleted health/stamina from recent combat/sprinting) and compare.
2. Take a hit (or otherwise lose health) and confirm the panel's Health number decreases and
   roughly matches what you'd expect from the game's own feedback (red flash, HUD bar if visible).
3. Sprint until winded and confirm the panel's Stamina number decreases, then recovers while
   standing still.

**Record:** did the numbers match what the game itself showed/implied, at least in direction and
rough magnitude? Note the exact numbers and what you compared them against. If they did NOT
match or looked implausible (e.g. frozen, always the same two numbers, negative, absurdly large),
record that as a Fail with the exact numbers seen — this is exactly the kind of error this
feature's defensive code is supposed to prevent, so a mismatch here is a real bug report, not a
cosmetic issue.

## 4. Honest "Unavailable" before a player exists

1. With the trainer attached, open the overlay **at the main menu**, before loading any save.
2. Look at the Player State panel.

**Record:** does it show "Unavailable" with a reason (expected: something mentioning "no valid
player table" or similar, from the Lua guard's `no_player` sentinel - see
`src/engine/player_state.cpp`), or does it show a stale/fake number left over from a previous
session? The latter would be a bug - the code is supposed to reset per-poll, never hold onto a
last-known-good value across an unavailable period.

## 5. Values refresh periodically, not just once

1. Back in an active session with the panel showing numbers, watch it for a few seconds while
   your health/stamina changes (combat, sprinting, or just waiting if regeneration is visible).

**Record:** does the panel's displayed number actually change over time (roughly every half
second, per `PlayerStatePoller`'s default poll interval), or does it look frozen at the first
value it ever showed?

## 6. Normal shutdown is still clean

Reuses Stage 2A's own already-verified normal-close behavior (see
`docs/MANUAL_SMOKE_TEST_STAGE2A.md` test 9) — this step only confirms Stage 2B's new tick hook
does not change that outcome.

1. Close the game normally (or close the trainer's loader/tray icon first, if that is the normal
   flow you use) while a Single Player session was active.

**Record:** no crash, no hang, and (if you closed the trainer explicitly, not the whole game) the
existing "hooks removed" log line still appears; no new warning or error line related to
`tick_hook` or `GameEngine` appears on this normal path.
