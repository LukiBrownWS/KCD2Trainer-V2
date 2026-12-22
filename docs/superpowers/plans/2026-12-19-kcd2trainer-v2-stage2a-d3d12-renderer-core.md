# KCD2Trainer-V2 Stage 2A: Native D3D12 Renderer Core Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give `IRenderer` a real implementation that hooks the running game's own D3D12 swap chain, drives an ImGui DX12 backend inside it, and proves — in the real game, not a mock — that a toggleable ImGui window actually renders over the game's own frame, survives resize/device-loss/Alt-Tab, and that toggling it does not break mouse-look or crash the game.

**Architecture:** Hook `IDXGIFactory2::CreateSwapChainForHwnd` (to capture the exact `ID3D12CommandQueue*` the game pairs with a given `HWND` — D3D12's DXGI contract requires the `pDevice` argument to that call to *be* the command queue, so this pairing is unambiguous by construction, not inferred) and `IDXGISwapChain::Present`/`Present1`/`ResizeBuffers`. All four are COM interfaces: every instance of a given interface inside one process *usually* shares one vtable per implementing module, so patching the four slots once (discovered via throwaway dummy objects created purely to read the vtable addresses, then destroyed) *should* hook every real instance the game creates afterward too — but this is an empirical property of the current DXGI/D3D12 runtime implementation, not a COM guarantee, and Task 2 treats it as a hypothesis to verify, not a fact to assume (see "Verifying the vtable-sharing assumption" below). `Dx12Renderer` re-detects and re-initializes against a new device/swap-chain pointer pair synchronously, inside the same `on_present` call that first observes it — never on a separate thread — so device-loss recovery can never race the rendering it is recovering.

**Tech Stack:** C++20, Win32, D3D12/DXGI (`d3d12.dll`/`dxgi.dll`, both stock Windows components), ImGui 1.91.9 (vendored, same version KCD2Trainer-SP already carries in `third_party/imgui`) with its `imgui_impl_win32`/`imgui_impl_dx12` backends.

**Spec:** The user's "KCD2TRAINER V2 — STAGE 2" mandate (pasted in full into this session) plus the user's 7-point technical correction pasted after the first draft of this plan was reviewed. Sections 3–8, 10, 11 of the original mandate (menu shell, full category UI, input-manager rebinding/conflict detection, settings, localization) are **out of scope for this plan** — see "Relationship to the rest of Stage 2" below.

## Relationship to the rest of Stage 2

The user's Stage 2 mandate bundles two independently testable subsystems: the renderer itself, and the full trainer menu built on top of it. Per writing-plans' Scope Check, and per the user's explicit "Nie zwiększaj zakresu Stage 2A o pełne menu. Najpierw doprowadź renderer do stabilnego działania," this plan covers only the renderer. A second plan (Stage 2B) will cover the menu shell, navigation, full input manager (rebinding, conflict detection), settings persistence, localization and the per-category content pages, written after this plan's real-game test confirms the renderer foundation those features will sit on.

## Verifying the vtable-sharing assumption (answer to correction point 1)

Nothing in this plan treats "patching the dummy's vtable also patches the game's real objects" as given. Three independent, falsifiable checks exist, each producing a distinct, honestly-logged outcome instead of a blind claim:

1. **Mechanical self-test (Task 2, at install time):** immediately after patching each of the four slots, `install()` exercises the *same dummy instance* it just patched (calls `Present(0,0)` on the dummy swap chain once; calls `CreateSwapChainForHwnd` a second time on the dummy factory to create a second throwaway swap chain) and asserts its own trampoline was entered. This proves the patch mechanics are correct — it does **not** prove the assumption, since it is still only touching the dummy's own instance.
2. **Cross-instance liveness diagnostic (Task 7):** a read-only, one-shot background check that, N seconds after a successful `install()`, logs explicitly whether a *second, independent* swap chain/factory pointer (i.e. one that is not the dummy's, implying the game created it) has ever been observed by `on_present`/`on_create_swap_chain`. If not, it logs a specific, named diagnosis ("hook installed but no independent SwapChain observed after Ns — vtable sharing did not hold for this build/driver") instead of leaving the renderer silently stuck in `NotImplemented` with no explanation.
3. **Honest status contract (already a Global Constraint):** `RendererStatus::Active` is reported only once a real, non-dummy `on_present` fires. If the assumption is false, the renderer can never incorrectly claim `Active` — it stays `NotImplemented` forever, and check #2 is what turns that silence into an actionable diagnosis rather than an unexplained gap.

This diagnostic thread is read-only by design (see correction point 3/6 below): it never touches a D3D12/ImGui resource, only atomics and `log::info`, so it introduces none of the cross-thread resource races the user's point 3 and point 6 correctly flag against the renderer's *own* recovery path.

## Global Constraints

- All trainer data stays under `%LOCALAPPDATA%\KCD2Trainer-V2`, never the game folder — already provided by `kt::paths`; nothing here adds a new location.
- Never modify `KCD2Trainer-SP` or overwrite v1 or the completed Stage 1 V2 work; all work happens as new files/additive changes in `KCD2Trainer-V2`.
- No fake "OK" status: `IRenderer::status()` reports `Active` only once the hook is installed and at least one **real, non-dummy** `Present` has gone through it; `Error` (with a specific `unavailable_reason()`) for an install/runtime failure or a detected device loss; `NotImplemented` otherwise.
- The hook's vtable slot numbers (`IDXGIFactory2::CreateSwapChainForHwnd`=15, `IDXGISwapChain::Present`=8, `IDXGISwapChain1::Present1`=22, `IDXGISwapChain::ResizeBuffers`=13, `IDXGISwapChain1::GetHwnd`=20) come from the public, documented COM vtable layout (IUnknown/IDXGIObject/IDXGIDeviceSubObject/IDXGIFactory/IDXGIFactory1/IDXGIFactory2 and IDXGISwapChain/IDXGISwapChain1 base-then-derived method order) — every task touching these constants must say so, not merely assert a number. **No slot is hooked without the vtable-sharing hypothesis it depends on being named as a hypothesis** (see above), and no detail of *why* a given slot is the right one is asserted without being traceable to the documented interface layout.
- All GPU-resource creation, release and re-creation for `Dx12Renderer` happens on the thread that calls `on_present`/`on_resize_buffers`/`on_create_swap_chain` — i.e. the game's own render/DXGI-calling thread — never on a separate timer/watchdog thread. Any background thread this plan adds is read-only with respect to D3D12/ImGui objects (correction points 3 and 6).
- Teardown (`remove()`, `Dx12Renderer`'s destructor, `ShutdownTrainer()`) must guarantee no `on_present`/`on_resize_buffers`/`on_create_swap_chain` trampoline is mid-execution before any D3D12/ImGui object is destroyed, via an explicit `shutting_down_` flag plus an `in_flight_` call counter the teardown waits on with a bounded timeout (correction point 6) — never an unbounded wait, and never a thread join from `DLL_PROCESS_DETACH` that was not already signaled to stop first.
- `ResizeBuffers` handling must release every held COM reference to the swap chain's back buffers (not merely the RTV descriptor-heap slot) before calling through to the original, and must handle a changed buffer *count*, not only a changed width/height (correction point 4).
- The win32 input subclass must gate swallowed mouse messages on `ImGui::GetIO().WantCaptureMouse` and swallowed keyboard messages on `WantCaptureKeyboard`, independently, every message, falling through to the original `WndProc` whenever the matching flag is false; `INSERT`/`ESC` are handled unconditionally by `MenuToggle` before that check (correction point 5).
- `remove()` (hook) and `remove_win32_input()` must refuse and log, rather than restore, when the live slot/WndProc no longer holds this module's own trampoline — the existing contract from `KCD2Trainer-SP/src/trainer/core/hook.cpp`'s `remove()`, extended here to four slots instead of one, and explicitly tested against a hook chained on top of a pre-existing (simulated) other overlay (correction point 7).
- `./scripts/check_distribution.sh` must still pass after this plan: ImGui and the DX12/Win32 backends add no new DLL dependency beyond `d3d12.dll`/`dxgi.dll`, both already present on every Windows 10/11 install.

## Review Focus

- **Vtable-sharing assumption silently false for this GPU driver/build**: covered by the three-layer verification above (Tasks 2 and 7); must produce a named diagnosis, never a silent hang or a false `Active`.
- **Device loss while the menu is open, recovered without a cross-thread race**: covered by Task 3's device/swap-chain pointer-identity check running synchronously inside `on_present`, never a separate recovery thread (Task 3, Task 4).
- **Window resize or buffer-count change invalidating outstanding back-buffer references the trainer still holds**: covered by Task 4's explicit COM-reference release before the original `ResizeBuffers` call and full re-creation (including a changed RTV heap size) after.
- **Input swallowed when ImGui itself does not want it** (e.g. the cursor is over the game view while the menu happens to be open): covered by Task 6's per-message `WantCaptureMouse`/`WantCaptureKeyboard` gating.
- **DLL unload or process exit racing an in-flight Present/ResizeBuffers/CreateSwapChainForHwnd call, or chained on top of (or underneath) another overlay's hook**: covered by Task 2's `in_flight_`/`shutting_down_` quiescence and chain-safe remove, with explicit tests for both the chaining and the "cannot safely remove" cases (Task 2).

---

### Task 1: Vendor ImGui 1.91.9 and wire the DX12/Win32 backends into the V2 build

**Files:**
- Create: `third_party/imgui/` (copy of `KCD2Trainer-SP/third_party/imgui`, unmodified — same `imgui.cpp/imgui_draw.cpp/imgui_tables.cpp/imgui_widgets.cpp`, `backends/imgui_impl_win32.{cpp,h}`, `backends/imgui_impl_dx12.{cpp,h}`)
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: a `kt_v2_imgui` static library target later tasks link against, and the include paths `third_party/imgui` and `third_party/imgui/backends`.

- [ ] **Step 1: Copy the four core ImGui `.cpp` files plus `backends/imgui_impl_win32.{cpp,h}` and `backends/imgui_impl_dx12.{cpp,h}` (and every header the core files include: `imgui.h`, `imgui_internal.h`, `imstb_*.h`) from `KCD2Trainer-SP/third_party/imgui` into `KCD2Trainer-V2/third_party/imgui`, preserving the directory layout.**

- [ ] **Step 2: Add to `CMakeLists.txt`, inside the existing `if(WIN32)` block:**

```cmake
set(KT_V2_IMGUI_DIR ${KT_ROOT}/third_party/imgui)
add_library(kt_v2_imgui STATIC
  ${KT_V2_IMGUI_DIR}/imgui.cpp ${KT_V2_IMGUI_DIR}/imgui_draw.cpp
  ${KT_V2_IMGUI_DIR}/imgui_tables.cpp ${KT_V2_IMGUI_DIR}/imgui_widgets.cpp
  ${KT_V2_IMGUI_DIR}/backends/imgui_impl_win32.cpp ${KT_V2_IMGUI_DIR}/backends/imgui_impl_dx12.cpp)
target_include_directories(kt_v2_imgui PUBLIC ${KT_V2_IMGUI_DIR} ${KT_V2_IMGUI_DIR}/backends)
target_compile_definitions(kt_v2_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_options(kt_v2_imgui PRIVATE ${KT_V2_WIN_LINK})
```
(mirrors `KCD2Trainer-SP`'s own `KT_IMGUI_SOURCES` pattern, substituting the dx12/win32 backends for SP's dx11/win32 ones; `KT_V2_WIN_LINK` already exists from the distribution fix.)

- [ ] **Step 3: Build `kt_v2_imgui` alone and confirm it compiles with zero errors.**
Run: `export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH && export TMP="C:\\Users\\lukib\\AppData\\Local\\Temp" && export TEMP="$TMP" && cmake -S . -B build -G Ninja && ninja -C build -j1 kt_v2_imgui`
Expected: `Linking CXX static library libkt_v2_imgui.a`, exit 0.

- [ ] **Step 4: Commit.**

```bash
git add third_party/imgui CMakeLists.txt
git commit -m "KCD2Trainer-V2: vendor ImGui 1.91.9 + win32/dx12 backends for Stage 2A"
```

---

### Task 2: D3D12/DXGI vtable hook — SwapChain creation capture + Present/Present1/ResizeBuffers, with verification, atomic install/rollback, quiescent teardown, and overlay-conflict safety

**Files:**
- Create: `src/render/dx12_hook.hpp`, `src/render/dx12_hook.cpp`
- Test: `tests/native/test_dx12_hook.cpp`

**Interfaces:**
- Produces:
  ```cpp
  namespace kt::render {

  // One previous vtable entry this module is responsible for restoring. Used for both the
  // atomic-rollback-on-partial-failure path and remove()'s chain-safety check.
  struct PatchedSlot {
      std::uintptr_t* vtable = nullptr;
      std::size_t slot = 0;
      std::uintptr_t original = 0;   // value captured at patch time (may itself be another
                                      // overlay's trampoline if one was already chained in)
      std::uintptr_t our_trampoline = 0;
  };

  struct HookCallbacks {
      // Fired unambiguously paired: `queue` is exactly the ID3D12CommandQueue* the game passed as
      // CreateSwapChainForHwnd's pDevice parameter for this `hwnd` - not inferred from concurrent
      // ExecuteCommandLists traffic, which is ambiguous whenever more than one queue exists
      // (compute/copy queues alongside the direct queue). Only fired once the pDevice argument has
      // been confirmed, via QueryInterface, to actually be an ID3D12CommandQueue - the same hooked
      // factory slot also serves D3D11 swap-chain creation elsewhere in the process, whose pDevice
      // is not a queue at all.
      void (*on_create_swap_chain)(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain);
      // Fired immediately BEFORE the original Present/Present1 call - this is where a renderer
      // builds and submits its draw commands for the frame about to be presented. (A callback that
      // only fired after Present, as this plan's first draft specified, is one frame too late: by
      // the time Present returns, the current back buffer has already been handed to the
      // compositor, so anything drawn from an after-Present callback lands in the *next* back
      // buffer and is then overwritten by the game's own next frame - no overlay would ever be
      // visible. Caught in Task 2's review before Task 3 built anything on the wrong contract.)
      void (*on_before_present)(IDXGISwapChain* swap_chain);
      // Fired immediately AFTER the original Present/Present1 call returns. `hr` is the real
      // HRESULT (S_OK, DXGI_ERROR_DEVICE_REMOVED, ...) - this is the renderer's only source of
      // device-lost detection, which cannot be known before Present runs.
      void (*on_present)(IDXGISwapChain* swap_chain, HRESULT hr);
      // `before` true just before the original ResizeBuffers runs (release outstanding back-buffer
      // references here), false just after it returns successfully (recreate for the new size here).
      void (*on_resize_buffers)(IDXGISwapChain* swap_chain, bool before);
  };

  // Creates throwaway device/queue/window/factory/swap-chain objects purely to read and patch the
  // four vtable slots, self-tests the patch against those same throwaway objects (a *second*
  // throwaway CreateSwapChainForHwnd call, and one dummy Present(0,0)), then destroys them - the
  // patches persist in the shared runtime vtables. The self-test never compares pointers against
  // the (freed, reusable) dummy addresses: every trampoline unconditionally bumps an internal,
  // install()-local hit counter on every call it receives, which the self-test polls directly, and
  // only invokes `callbacks` at all once an internal "armed" flag is set - which install() sets
  // only in its own final, successful return path, strictly after the self-test and dummy teardown
  // are done. This means any call that ever reaches `callbacks` is, by construction, never the
  // self-test's own dummy call: `saw_independent_instance()` can and does just mean "an armed
  // callback has fired at all," with no stale-pointer comparison involved. Patches all four slots
  // or none: if any step after the first successful patch fails, every slot patched so far is
  // rolled back (via the same slot-ownership check `restore_slot_if_ours` uses, not an
  // unconditional write - something else may have legitimately chained on top in the meantime)
  // before returning false, so a partial, inconsistent hook state is never observed by a caller,
  // and `armed` is never set in that case.
  bool install(const HookCallbacks& callbacks, std::string& why);
  // Restores every slot whose live value is still this module's own trampoline; leaves (and logs)
  // any slot that is not, rather than overwriting whatever another module installed on top.
  // Returns false if any slot could not be safely restored.
  bool remove();
  bool is_installed();
  // True once any `on_present`/`on_create_swap_chain` call has reported a pointer other than the
  // dummy's own (Task 7's liveness diagnostic reads this; never writes to it).
  bool saw_independent_instance();

  }  // namespace kt::render
  ```
- Consumes: nothing from earlier tasks (lowest layer).

- [ ] **Step 1: Write the failing tests** — the pure, host-testable parts: `patch_slot`/rollback bookkeeping against fake buffers standing in for real COM vtables, and `remove()`'s chain-safety contract. Live DXGI/D3D12 behavior (the real `install()`/`saw_independent_instance()`) is proven only by Task 2's own self-test at real install time and Task 7's real-game liveness diagnostic, never claimed proven by a native test.

```cpp
// tests/native/test_dx12_hook.cpp
void dx12_hook_patches_and_restores_a_vtable_slot() {
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x1111;  // stand-in "original Present"
    std::uintptr_t original = kt::render::patch_slot(fake_vtable, 8, 0x2222);
    expect(original == 0x1111);
    expect(fake_vtable[8] == 0x2222);
    kt::render::patch_slot(fake_vtable, 8, original);
    expect(fake_vtable[8] == 0x1111);
}
void dx12_hook_remove_refuses_a_slot_that_is_no_longer_ours() {
    // Simulates another overlay re-hooking the same slot after we installed (correction point 7).
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x1111;
    kt::render::PatchedSlot patched{fake_vtable, 8, /*original=*/0x1111, /*our_trampoline=*/0x2222};
    fake_vtable[8] = 0x2222;                 // we installed
    fake_vtable[8] = 0x3333;                 // another module installed on top of us afterward
    expect(!kt::render::restore_slot_if_ours(patched));
    expect(fake_vtable[8] == 0x3333);        // left untouched, not clobbered
}
void dx12_hook_chains_correctly_on_top_of_a_preexisting_hook() {
    // Another overlay's trampoline is already in the slot when we install; our own trampoline must
    // call through to THAT value (correct cooperative chaining), and our remove() must restore
    // exactly that value, not whatever the "deepest" original might have been.
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x9999;  // "another overlay's" trampoline, already installed
    std::uintptr_t captured = kt::render::patch_slot(fake_vtable, 8, 0x2222);
    expect(captured == 0x9999);
    kt::render::patch_slot(fake_vtable, 8, captured);
    expect(fake_vtable[8] == 0x9999);
}
void dx12_hook_rolls_back_every_slot_already_patched_when_a_later_slot_fails() {
    // Atomicity: simulate patching slot A succeeding and slot B failing; A must be restored.
    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[8] = 0x1111;
    fake_vtable[13] = 0x4444;
    std::vector<kt::render::PatchedSlot> done;
    done.push_back({fake_vtable, 8, kt::render::patch_slot(fake_vtable, 8, 0x2222), 0x2222});
    // slot 13's patch is simulated as failing (e.g. VirtualProtect refused) - install() must not
    // leave slot 8 patched in that case:
    kt::render::rollback(done);
    expect(fake_vtable[8] == 0x1111);
}
void dx12_hook_reports_not_installed_before_install_is_called() {
    expect(!kt::render::is_installed());
    expect(!kt::render::saw_independent_instance());
}
```
Expose `patch_slot(std::uintptr_t* vtable, std::size_t slot, std::uintptr_t new_value) -> std::uintptr_t`, `restore_slot_if_ours(const PatchedSlot&) -> bool`, and `rollback(const std::vector<PatchedSlot>&)` as the plain, host-testable building blocks `install()`/`remove()` are built from.

- [ ] **Step 2: Run test to verify it fails.**
Run: `ninja -C build -j1 kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: FAIL — none of these symbols exist yet.

- [ ] **Step 3: Implement `dx12_hook.cpp`.**
`patch_slot`/`restore_slot_if_ours`/`rollback` are the plain-pointer helpers the tests exercise directly (mirroring `KCD2Trainer-SP/src/trainer/core/hook.cpp`'s `write_slot`: `VirtualProtect` to `PAGE_READWRITE`, `InterlockedExchange64`, restore protection, `FlushInstructionCache`).
`install()`: create a hidden `WS_POPUP` window (no `WS_VISIBLE`); `D3D12CreateDevice` (feature level 11_0 is enough — the dummy never renders); a direct `ID3D12CommandQueue`; `CreateDXGIFactory2` → `IDXGIFactory4`; `CreateSwapChainForHwnd(queue, hwnd, ...)` → the dummy `IDXGISwapChain1`. Read and patch, **in this order, pushing each onto a `std::vector<PatchedSlot>` as it succeeds**: Factory's `CreateSwapChainForHwnd` (slot 15), SwapChain's `Present` (slot 8), `Present1` (slot 22), `ResizeBuffers` (slot 13). If any step fails (including the self-test below), call `rollback()` on whatever has been pushed so far and return false with a specific `why` — this is what makes install all-or-nothing. Self-test: call the dummy factory's `CreateSwapChainForHwnd` a second time (second dummy swap chain) and confirm the trampoline observed it (sets an internal flag checked right here, not `saw_independent_instance()` — that flag is reserved for a *non-dummy* instance, see below); call `Present(0,0)` on the first dummy swap chain and confirm the trampoline observed it. Destroy every dummy object (both swap chains, queue, device, factory, window) — the four vtable patches persist.
Each trampoline: increments `in_flight_` (atomic) on entry, decrements on every exit path (RAII guard) — this is the counter `remove()`/`ShutdownTrainer` quiesce against (Global Constraints). If `shutting_down_.load()`, the trampoline calls straight through to the captured original and returns, touching no other module state — this is what makes teardown safe against an in-flight call (correction point 6). The `CreateSwapChainForHwnd` trampoline additionally checks the returned `IDXGISwapChain1*`/the calling `IDXGIFactory*` pointer against the install-time dummy pointers; the first time it sees a *different* pointer, it sets `saw_independent_instance_ = true` before invoking `callbacks.on_create_swap_chain`. The `Present`/`Present1` trampolines store `(hwnd from GetHwnd(), queue from the create-time map)` lookups are not needed here - they invoke `callbacks.on_present` directly with the swap chain and the real HRESULT from the captured original call.
`remove()`: for each `PatchedSlot` captured at install time (in reverse order), call `restore_slot_if_ours`; return false if any refused (leaving that slot alone and logging which one, per the Global Constraints' chain-safety contract) — callers (Task 6) must already have set `shutting_down_` and waited for `in_flight_ == 0` before calling this, so no trampoline can be mid-flight while slots are being restored.

- [ ] **Step 4: Run test to verify it passes.**
Run: same as Step 2.
Expected: PASS.

- [ ] **Step 5: Commit.**

```bash
git add src/render/dx12_hook.hpp src/render/dx12_hook.cpp tests/native/test_dx12_hook.cpp CMakeLists.txt
git commit -m "KCD2Trainer-V2: D3D12/DXGI vtable hook with unambiguous queue capture, atomic install, chain-safe remove"
```

---

### Task 3: `Dx12Renderer` implementing `IRenderer`, with device/swap-chain identity tracking

**Files:**
- Create: `src/render/dx12_renderer.hpp`, `src/render/dx12_renderer.cpp`
- Modify: `src/render/renderer.hpp` (add `RendererStatus::Error`)
- Test: `tests/native/test_dx12_renderer.cpp`

**Interfaces:**
- Consumes: `kt::render::install`/`remove`/`HookCallbacks` (Task 2); `IRenderer`/`RendererStatus` (already defined); ImGui/`ImGui_ImplDX12_*`/`ImGui_ImplWin32_*` (Task 1).
- Produces:
  ```cpp
  namespace kt {
  enum class RendererStatus { Active, NotImplemented, Error };  // Error is new in this task
  class Dx12Renderer final : public IRenderer {
  public:
      Dx12Renderer();
      ~Dx12Renderer() override;
      RendererStatus status() const override;
      std::string unavailable_reason() const override;
      bool try_install();  // called once from InitializeTrainer (Task 7's job, not retried here)
  };
  }  // namespace kt
  ```

- [ ] **Step 1: Write the failing tests**, using a test-only subclass overriding the one seam that talks to `kt::render::install` (`do_install`), and a second seam (`simulate_create_swap_chain`/`simulate_present`) standing in for the real trampoline callbacks — this is how re-initialization on a changed device/swap-chain pointer is proven without a real GPU.

```cpp
// tests/native/test_dx12_renderer.cpp
void dx12_renderer_starts_as_not_implemented() {
    kt::Dx12Renderer r;
    expect(r.status() == kt::RendererStatus::NotImplemented);
    expect(!r.unavailable_reason().empty());
}
void dx12_renderer_reports_install_failure_reason_verbatim() {
    kt::FakeDx12Renderer r;
    r.set_install_result(false, "CreateDXGIFactory2 failed");
    expect(!r.try_install());
    expect(r.status() == kt::RendererStatus::Error);
    expect(r.unavailable_reason() == "CreateDXGIFactory2 failed");
}
void dx12_renderer_is_active_only_after_a_real_present_callback_fires() {
    kt::FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(/*swap_chain_id=*/1);
    expect(r.status() == kt::RendererStatus::NotImplemented);  // installed, no Present yet
    r.simulate_present(/*swap_chain_id=*/1, S_OK);
    expect(r.status() == kt::RendererStatus::Active);
}
void dx12_renderer_reinitializes_synchronously_when_the_swap_chain_identity_changes() {
    // Device-lost recovery: a NEW swap-chain pointer (the game recreating its device) must trigger
    // re-init the next time on_present fires for it - not on a separate thread, not via a retry
    // loop (correction point 3).
    kt::FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    expect(r.status() == kt::RendererStatus::Active);
    r.simulate_present(1, /*DXGI_ERROR_DEVICE_REMOVED=*/0x887A0005);
    expect(r.status() == kt::RendererStatus::Error);
    r.simulate_create_swap_chain(2);       // the game recreated its device/swap chain
    r.simulate_present(2, S_OK);           // same thread, same call, no polling involved
    expect(r.status() == kt::RendererStatus::Active);
    expect(r.reinit_count_for_test() == 2);  // confirms re-init actually ran a second time
}
void dx12_renderer_skips_drawing_on_a_zero_size_back_buffer() {
    kt::FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    expect(r.simulate_present_with_buffer_size(1, 0, 0) == false);  // drew nothing, no divide-by-zero
}
```

- [ ] **Step 2: Run test to verify it fails.**
Run: `ninja -C build -j1 kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: FAIL — `Dx12Renderer`/`FakeDx12Renderer` not defined.

- [ ] **Step 3: Implement.**
Add `Error` to `RendererStatus` in `renderer.hpp`. `Dx12Renderer` tracks `current_swap_chain_` (the last swap-chain pointer it is initialized against, null initially) alongside the SRV/RTV descriptor heaps, per-buffer command allocators/lists, fence and ImGui context. `on_create_swap_chain` (the real `HookCallbacks` member) stores the new `(hwnd, queue, swap_chain)` tuple keyed for `on_before_present` to find. `on_before_present(swap_chain)`: if `swap_chain != current_swap_chain_` (covers both "very first real Present" and "the game recreated its device after a loss"), run the lazy init/reinit block **synchronously, right here**: finish/redo `ImGui::CreateContext`/`ImGui_ImplWin32_Init(hwnd)`/`ImGui_ImplDX12_Init(&info)` against the new device/queue/swap-chain's real buffer count (`IDXGISwapChain1::GetDesc1`), set `current_swap_chain_ = swap_chain`, increment a `reinit_count_` (test-visible). Skip the ImGui frame entirely when the current back buffer's width or height is 0. Otherwise build and submit one ImGui frame via this renderer's own command list on the captured queue — this call happens before the original Present runs, so the frame lands in the back buffer about to be presented, not the next one. `on_present(swap_chain, hr)` (fires right after): if `hr` indicates device removal, release all GPU-side state, set `status_ = Error` with the formatted HRESULT(s), clear `current_swap_chain_` to null (so the next `on_before_present` call, necessarily against a new swap-chain pointer once the game recovers, re-triggers init); otherwise, if a frame was actually submitted this call (tracked via a flag `on_before_present` sets), set `status_ = Active` and increment `frame_count_`.

- [ ] **Step 4: Run test to verify it passes.**
Run: same as Step 2.
Expected: PASS.

- [ ] **Step 5: Commit.**

```bash
git add src/render/dx12_renderer.hpp src/render/dx12_renderer.cpp src/render/renderer.hpp tests/native/test_dx12_renderer.cpp
git commit -m "KCD2Trainer-V2: Dx12Renderer with synchronous, pointer-identity-driven device-loss recovery"
```

---

### Task 4: `ResizeBuffers` — full back-buffer reference release and re-creation

**Files:**
- Modify: `src/render/dx12_renderer.hpp`, `src/render/dx12_renderer.cpp`
- Test: `tests/native/test_dx12_renderer.cpp` (extend)

**Interfaces:**
- Consumes: `Dx12Renderer` (Task 3); `kt::render::HookCallbacks::on_resize_buffers` (Task 2).
- Produces: no new public signatures — behavior and one test-only accessor (`rtv_count_for_test()`, `held_buffer_refs_for_test()`).

- [ ] **Step 1: Write the failing tests.**

```cpp
void dx12_renderer_releases_every_backbuffer_reference_before_resize() {
    // Not just the descriptor-heap slot: ResizeBuffers itself fails if any COM reference to a
    // back buffer is still outstanding (correction point 4) - so the *reference count*, not only
    // the RTV heap's logical size, must reach zero before `before=true` returns.
    kt::FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);
    expect(r.held_buffer_refs_for_test() > 0);
    r.simulate_resize_buffers(1, /*before=*/true, /*new_count=*/2, /*w=*/1920, /*h=*/1080);
    expect(r.held_buffer_refs_for_test() == 0);
    expect(r.rtv_count_for_test() == 0);
}
void dx12_renderer_recreates_rtv_heap_when_buffer_count_changes() {
    kt::FakeDx12Renderer r;
    r.set_install_result(true, "");
    r.try_install();
    r.simulate_create_swap_chain(1);
    r.simulate_present(1, S_OK);  // default fake buffer count, say 2
    r.simulate_resize_buffers(1, true, /*new_count=*/3, 2560, 1440);
    r.simulate_resize_buffers(1, false, /*new_count=*/3, 2560, 1440);
    expect(r.rtv_count_for_test() == 3);  // not still sized for the old count
}
```

- [ ] **Step 2: Run test to verify it fails.**
Run: `ninja -C build -j1 kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: FAIL — new simulate/getter methods not defined.

- [ ] **Step 3: Implement.**
`on_resize_buffers(swap_chain, before=true)`: wait on the renderer's fence for all in-flight command lists (same thread, synchronous — this runs inside the hooked `ResizeBuffers` call, before the original is invoked, so there is no concurrent `on_present` to race against by construction: DXGI serializes a swap chain's own calls), then for every held back-buffer `ID3D12Resource` COM pointer, release it (`Reset()`/`= nullptr`, not merely marking its RTV heap slot free) and drop the corresponding RTV descriptor — this is what lets the game's own, wrapped `ResizeBuffers` call succeed instead of failing with `DXGI_ERROR_INVALID_CALL` because the trainer is still holding a reference the game doesn't know about. `on_resize_buffers(swap_chain, before=false)`: re-query the new buffer count and dimensions via `GetDesc1`; if the count differs from the current RTV heap's capacity, destroy and recreate the RTV descriptor heap sized to the new count (not just re-populate the old one); call `GetBuffer(i, IID_PPV_ARGS(&buffers_[i]))` for each new index and create a fresh RTV for each.

- [ ] **Step 4: Run test to verify it passes.**
Run: same as Step 2.
Expected: PASS.

- [ ] **Step 5: Commit.**

```bash
git add src/render/dx12_renderer.cpp src/render/dx12_renderer.hpp tests/native/test_dx12_renderer.cpp
git commit -m "KCD2Trainer-V2: release every back-buffer reference and resize-safe RTV heap recreation"
```

---

### Task 5: INSERT toggle and click-through input state machine

**Files:**
- Create: `src/render/input_toggle.hpp`, `src/render/input_toggle.cpp`
- Test: `tests/native/test_input_toggle.cpp`

**Interfaces:**
- Produces:
  ```cpp
  namespace kt::render {
  class MenuToggle {
  public:
      void on_key(int vk, bool down, bool repeat);  // repeats never toggle
      bool is_open() const;
  };
  }  // namespace kt::render
  ```

- [ ] **Step 1: Write the failing tests.**

```cpp
void menu_toggle_opens_on_insert_down_edge_only() {
    kt::render::MenuToggle t;
    t.on_key(VK_INSERT, true, false);
    expect(t.is_open());
}
void menu_toggle_ignores_insert_auto_repeat() {
    kt::render::MenuToggle t;
    t.on_key(VK_INSERT, true, false);
    t.on_key(VK_INSERT, true, true);
    t.on_key(VK_INSERT, true, true);
    t.on_key(VK_INSERT, false, false);
    expect(t.is_open());
    t.on_key(VK_INSERT, false, false);
    expect(t.is_open());
}
void menu_toggle_closes_on_escape_but_escape_never_opens_it() {
    kt::render::MenuToggle t;
    t.on_key(VK_ESCAPE, true, false);
    expect(!t.is_open());
    t.on_key(VK_INSERT, true, false);
    expect(t.is_open());
    t.on_key(VK_ESCAPE, true, false);
    expect(!t.is_open());
}
```

- [ ] **Step 2: Run test to verify it fails.**
Run: `ninja -C build -j1 kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: FAIL — `MenuToggle` not defined.

- [ ] **Step 3: Implement.** Toggle `open_` only on `vk == VK_INSERT && down && !repeat`; close (never open) on `vk == VK_ESCAPE && down && !repeat`. Acting only on the down-edge makes repeats and the matching key-up both no-ops by construction.

- [ ] **Step 4: Run test to verify it passes.**
Run: same as Step 2.
Expected: PASS.

- [ ] **Step 5: Commit.**

```bash
git add src/render/input_toggle.hpp src/render/input_toggle.cpp tests/native/test_input_toggle.cpp
git commit -m "KCD2Trainer-V2: INSERT/ESC menu-toggle state machine"
```

---

### Task 6: WndProc subclass gated on ImGui's WantCapture flags, and quiescent shutdown

**Files:**
- Create: `src/render/win32_input.hpp`, `src/render/win32_input.cpp`
- Modify: `src/render/dx12_renderer.hpp`, `src/render/dx12_renderer.cpp`, `src/render/dx12_hook.cpp`, `src/dll/trainer_entry.cpp`
- Test: `tests/native/test_win32_input.cpp`

**Interfaces:**
- Consumes: `kt::render::MenuToggle` (Task 5); the real `HWND` (from `IDXGISwapChain1::GetHwnd()`, valid for swap chains created via `CreateSwapChainForHwnd` — which is exactly what Task 2 hooks).
- Produces:
  ```cpp
  namespace kt::render {
  // Decides, for one message, whether to swallow it (true) or fall through to the original WndProc
  // (false) - pure logic, host-testable without a real window. INSERT/ESC are handled by `toggle`
  // unconditionally (not gated on want_capture_mouse/keyboard, which are ImGui's own notion of
  // whether ITS widgets want the input, not ours). Mouse messages are gated on
  // want_capture_mouse, keyboard messages on want_capture_keyboard - independently, every message
  // (correction point 5): the menu can be open while the cursor is off any ImGui widget, in which
  // case mouse input must still reach the game.
  bool should_swallow(UINT msg, WPARAM wparam, bool want_capture_mouse, bool want_capture_keyboard,
                       MenuToggle& toggle);
  bool install_win32_input(HWND hwnd, MenuToggle& toggle);  // subclasses hwnd's WndProc
  void remove_win32_input();  // restores the original WndProc; refuses+logs if no longer ours
  }  // namespace kt::render
  ```

- [ ] **Step 1: Write the failing tests for `should_swallow` — the one piece of this module plain enough to test without a real window.**

```cpp
// tests/native/test_win32_input.cpp
void insert_is_never_swallowed_by_want_capture_flags() {
    kt::render::MenuToggle t;
    expect(!kt::render::should_swallow(WM_KEYDOWN, VK_INSERT, /*want_mouse=*/false, /*want_kb=*/false, t));
    // ^ INSERT itself always reaches MenuToggle's own on_key path inside should_swallow's caller,
    // and is never "swallowed" in the sense of being hidden from the toggle logic; this test
    // documents that INSERT's own down-edge is processed regardless of either want-capture flag.
}
void mouse_messages_pass_through_when_imgui_does_not_want_the_mouse() {
    kt::render::MenuToggle t;
    t.on_key(VK_INSERT, true, false);  // menu open
    expect(!kt::render::should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/false, /*want_kb=*/true, t));
}
void mouse_messages_are_swallowed_when_imgui_wants_the_mouse_and_menu_is_open() {
    kt::render::MenuToggle t;
    t.on_key(VK_INSERT, true, false);
    expect(kt::render::should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/true, /*want_kb=*/false, t));
}
void nothing_is_swallowed_when_the_menu_is_closed_regardless_of_want_capture_flags() {
    kt::render::MenuToggle t;  // starts closed
    expect(!kt::render::should_swallow(WM_LBUTTONDOWN, 0, /*want_mouse=*/true, /*want_kb=*/true, t));
    expect(!kt::render::should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/true, /*want_kb=*/true, t));
}
void keyboard_messages_respect_want_capture_keyboard_independently_of_mouse() {
    kt::render::MenuToggle t;
    t.on_key(VK_INSERT, true, false);
    expect(kt::render::should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/false, /*want_kb=*/true, t));
    expect(!kt::render::should_swallow(WM_KEYDOWN, 'A', /*want_mouse=*/true, /*want_kb=*/false, t));
}
```

- [ ] **Step 2: Run test to verify it fails.**
Run: `ninja -C build -j1 kt_v2_native_tests && ./build/kt_v2_native_tests.exe`
Expected: FAIL — `should_swallow` not defined.

- [ ] **Step 3: Implement `should_swallow`** as pure logic: if `!toggle.is_open()`, return false unconditionally (true click-through). Else: mouse messages (`WM_MOUSEMOVE`, `WM_LBUTTONDOWN/UP`, `WM_RBUTTONDOWN/UP`, `WM_MBUTTONDOWN/UP`, `WM_MOUSEWHEEL`) return `want_capture_mouse`; keyboard/char messages (`WM_KEYDOWN/UP`, `WM_CHAR`) other than `VK_INSERT`/`VK_ESCAPE` return `want_capture_keyboard`; anything else returns false.

- [ ] **Step 4: Run test to verify it passes.**
Run: same as Step 2.
Expected: PASS.

- [ ] **Step 5: Implement `install_win32_input`/`remove_win32_input` in `win32_input.cpp`.** The subclass proc: calls `toggle.on_key` for every `WM_KEYDOWN`/`WM_KEYUP` (reading the repeat bit from `lParam` bit 30) *before* anything else, so INSERT/ESC are never affected by `should_swallow`'s gating; calls `ImGui_ImplWin32_WndProcHandler` so ImGui's own `WantCaptureMouse`/`WantCaptureKeyboard` are current for this message; calls `should_swallow(msg, wparam, io.WantCaptureMouse, io.WantCaptureKeyboard, toggle)` and returns 0/1 without forwarding when true, else `CallWindowProcW` with the saved original proc. `remove_win32_input`: re-read the live `WndProc`; restore only if it is still this module's subclass proc (else log and leave it — same chain-safety contract as `dx12_hook.cpp`'s `remove()`).

- [ ] **Step 6: Wire quiescent shutdown.** `Dx12Renderer`'s destructor and `ShutdownTrainer()` (`src/dll/trainer_entry.cpp`, before it logs "detaching") call, in order: `remove_win32_input()`; set `dx12_hook`'s `shutting_down_` flag (Task 2); spin-wait on `in_flight_ == 0` with a bounded timeout (e.g. 2 seconds; log a warning and proceed anyway if it never reaches zero, rather than hanging the process on unload — the trampolines' own `shutting_down_` check, set first, means any call that does start after this point is already a safe passthrough, so the bound exists only to let any call already in flight *before* the flag was set finish naturally); wait on the renderer's own fence; `ImGui_ImplDX12_Shutdown()`/`ImGui_ImplWin32_Shutdown()`/`ImGui::DestroyContext()`; `kt::render::remove()`.

- [ ] **Step 7: Build and run the existing native suite to confirm no regression.**
Run: `export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH && ./scripts/test.sh`
Expected: `ALL TEST SUITES PASSED`.

- [ ] **Step 8: Commit.**

```bash
git add src/render/win32_input.hpp src/render/win32_input.cpp src/render/dx12_renderer.hpp src/render/dx12_renderer.cpp src/render/dx12_hook.cpp src/dll/trainer_entry.cpp tests/native/test_win32_input.cpp CMakeLists.txt
git commit -m "KCD2Trainer-V2: WantCapture-gated click-through input and quiescent hook/ImGui teardown"
```

---

### Task 7: Wire `Dx12Renderer` into `InitializeTrainer`, with startup retry and the cross-instance liveness diagnostic

**Files:**
- Modify: `src/dll/trainer_entry.cpp`
- Create: `src/render/liveness_diagnostic.hpp`, `src/render/liveness_diagnostic.cpp`

**Interfaces:**
- Consumes: `kt::Dx12Renderer` (Tasks 3, 4, 6); `kt::render::saw_independent_instance()` (Task 2).
- Produces: `void kt::render::start_liveness_diagnostic(std::chrono::seconds delay);` — spawns a one-shot thread that sleeps once, checks `saw_independent_instance()` once, logs once, and exits; never touches a D3D12/ImGui object (Global Constraints).

- [ ] **Step 1: No native test for the thread itself** (it is a one-shot timed log call; its only logic, "did we see an independent instance," is `saw_independent_instance()` itself, already covered by Task 2's tests) — note this explicitly in the task report rather than writing a test that cannot meaningfully exercise real timing/threading.

- [ ] **Step 2: Replace `NullRenderer g_renderer;` with `Dx12Renderer g_renderer;` in `trainer_entry.cpp`.** After the existing registry/log setup, call `g_renderer.try_install()`. Unlike the original draft of this plan, this does **not** need to retry because it is waiting for the *game's* swap chain to exist — `install()` only depends on *our own* throwaway device/factory/window/swap-chain creation succeeding, which only fails if `d3d12.dll`/`dxgi.dll` are not yet loaded into the process or a GPU adapter is unavailable. Retry up to 5 times on a 200 ms sleep (1 second total) on the same init thread to cover that much narrower race, log the specific failure reason via `log::warn` on final failure, and log the attempt number that succeeded via `log::info` otherwise.

- [ ] **Step 3: On a successful `try_install()`, call `kt::render::start_liveness_diagnostic(std::chrono::seconds(10))`.** Its log line distinguishes three outcomes explicitly: "independent SwapChain observed within 10s" (the vtable-sharing hypothesis held), "no independent SwapChain observed after 10s — hook is installed but has not intercepted the real game; vtable sharing may not hold for this build/driver" (a named, honest diagnosis, not silence), or (implicitly, by its absence) that `try_install()` itself never succeeded, already logged in Step 2.

- [ ] **Step 4: Rebuild and run `./scripts/test.sh`.**
Run: `export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH && ./scripts/test.sh`
Expected: `ALL TEST SUITES PASSED`.

- [ ] **Step 5: Commit.**

```bash
git add src/dll/trainer_entry.cpp src/render/liveness_diagnostic.hpp src/render/liveness_diagnostic.cpp CMakeLists.txt
git commit -m "KCD2Trainer-V2: wire Dx12Renderer into InitializeTrainer with startup retry and a liveness diagnosis"
```

---

### Task 8: Proof-of-life ImGui window

**Files:**
- Create: `src/render/proof_of_life.hpp`, `src/render/proof_of_life.cpp`
- Modify: `src/render/dx12_renderer.cpp`

**Interfaces:**
- Produces: `void kt::render::draw_proof_of_life(std::uint64_t frame_count, RendererStatus status);` — called from `Dx12Renderer`'s `draw_frame()` (which runs inside `handle_before_present()`, never `handle_present()` — see Task 2/3's on_before_present/on_present split: anything drawn after the real Present call is one frame too late to ever be visible), only when `menu_toggle_.is_open()`. (An earlier draft of this task said "called from on_present" — that predates the on_before_present/on_present split this plan corrected during Task 2's review; `draw_frame()` is the already-existing, already-correct call site, consistent with every real draw call this renderer makes.)

- [ ] **Step 1: No native test** (ImGui immediate-mode draw calls have no return value or state to assert outside a live ImGui context/frame) — proven by Task 10's real-game run; stated as such in this task's report.

- [ ] **Step 2: Implement.**
```cpp
ImGui::Begin("KCD2Trainer-V2 - Stage 2A");
ImGui::Text("D3D12 renderer: %s", status == RendererStatus::Active ? "Active" : "Error");
ImGui::Text("Frames presented since last (re)init: %llu", (unsigned long long)frame_count);
ImGui::Text("Press INSERT or ESC to close.");
ImGui::End();
```

- [ ] **Step 3: Wire a `frame_count` member into `Dx12Renderer`, incremented once per successful `on_present`, reset to 0 on every reinit (Task 3), passed to `draw_proof_of_life`.**

- [ ] **Step 4: Build.**
Run: `export PATH=/c/msys64/ucrt64/bin:/c/msys64/usr/bin:$PATH && ./scripts/test.sh`
Expected: `ALL TEST SUITES PASSED`.

- [ ] **Step 5: Commit.**

```bash
git add src/render/proof_of_life.hpp src/render/proof_of_life.cpp src/render/dx12_renderer.cpp
git commit -m "KCD2Trainer-V2: proof-of-life ImGui window for the Stage 2A real-game test"
```

---

### Task 9: Clean-room and distribution re-check

- [ ] **Step 1: Rebuild everything and run `./scripts/test.sh`, confirming `check_distribution: OK` with the new static `kt_v2_imgui` library and `d3d12.dll`/`dxgi.dll` linked in.**
- [ ] **Step 2: Repeat the isolated-folder, MSYS2-free-`PATH` clean-room procedure from the prior distribution fix against the freshly built `KCD2Trainer-V2.exe`/`.dll`.** Expected: process starts, `loader.log`/`trainer.log` created, clean shutdown, no orphan process, `objdump -p` on the DLL shows only `d3d12.dll`/`dxgi.dll` added to the existing system-DLL list.
- [ ] **Step 3: No commit unless a gap is found; fix under its own commit before Task 10.**

---

### Task 10: Real-game verification

**Files:**
- Create: `docs/MANUAL_SMOKE_TEST_STAGE2A.md`

- [ ] **Step 1: Write the manual test procedure**, covering: build and deploy next to a running-game test folder as in `MANUAL_SMOKE_TEST.md`; confirm via `trainer.log` the specific retry/success line from Task 7 and, ten seconds later, the liveness-diagnostic line — recording its *exact* outcome (independent instance observed, or the honest "not observed" diagnosis) rather than assuming the former; press INSERT and confirm the proof-of-life window is drawn over the actual game frame with a non-zero, increasing frame count; confirm mouse-look is captured while open and returns to the game the instant the menu closes (test both INSERT-again and ESC as separate runs); move the mouse off any ImGui widget while the menu is open and confirm camera look resumes immediately (the `WantCaptureMouse`-gated passthrough from Task 6) without having to close the menu; resize/maximize the game window while the menu is open and confirm no crash and continued rendering after; Alt-Tab out and back while the menu is open and confirm no crash and, if the game actually reports a device-removed/reset event, confirm the diagnostic log shows a reinit and the window reappears functional afterward rather than staying in `Error`; leave the menu toggling open/closed for several minutes while watching the game's GPU memory usage in Task Manager for unexplained growth; close the game normally while the trainer is still injected and confirm no crash and that `trainer.log` reaches `KCD2Trainer-V2 detaching` cleanly.
- [ ] **Step 2: Run it in the real game. Record the actual outcome of every bullet — including "could not test X because Y" for anything genuinely blocked, never a presumed pass.**
- [ ] **Step 3: Commit the procedure doc; results go in the final report, not this file.**

```bash
git add docs/MANUAL_SMOKE_TEST_STAGE2A.md
git commit -m "KCD2Trainer-V2: Stage 2A manual real-game verification procedure"
```
