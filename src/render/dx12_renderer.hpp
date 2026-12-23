// Dx12Renderer: the real IRenderer backend, built on top of Task 2's kt::render:: vtable hook
// (dx12_hook.hpp). This file owns every D3D12/ImGui resource the trainer's overlay needs - the
// hook module itself touches none of that, it only tells us when a swap chain was created, when a
// Present is about to happen, and when one just did (with the real HRESULT).
//
// Device/swap-chain identity tracking (the "synchronous device-lost recovery" global constraint):
// `current_swap_chain_` is the swap-chain pointer this renderer is currently initialized against,
// compared by identity against every on_before_present() call. A mismatch - which covers both "the
// very first real Present we ever see" (current_swap_chain_ starts null) and "the game recreated
// its device after a loss" (current_swap_chain_ was cleared by a prior on_present's device-removed
// branch) - triggers a synchronous reinit right there, on the same call, same thread: never a
// retry loop, never a background thread. See handle_before_present()/handle_present() below.
//
// Test seam: production code (do_install(), reinit_gpu_resources(), release_gpu_resources(),
// get_back_buffer_size(), draw_frame()) talks to kt::render::install() and real D3D12/ImGui calls.
// A host test without a GPU/game cannot exercise any of that, so every one of those is a protected
// virtual; tests/native/test_dx12_renderer.cpp's FakeDx12Renderer overrides them to fake/no-op
// versions and drives the *same* identity-tracking state machine (handle_create_swap_chain/
// handle_before_present/handle_present, reinit_count_, status_) through simulate_* helpers that
// call those handlers directly instead of going through a real kt::render-installed hook.
//
// Finding C1 (final whole-branch review): the ImGui context and its Win32 backend
// (ImGui_ImplWin32_Init/Shutdown) now live for the entire lifetime of the HWND, not for the
// lifetime of a single reinit cycle. They are created once (the first successful
// reinit_gpu_resources() call) and destroyed only when this renderer itself is destroyed (DLL
// unload path never calls that - see shutdown_hooks_only()'s own doc comment) - never on an
// ordinary device-loss reinit. Only the DX12-specific objects (device, swap chain resources,
// heaps, command lists/allocators, fence, and the ImGui_ImplDX12 backend, which is tied to the
// device/queue) are torn down and rebuilt on every reinit; see release_gpu_resources() and
// reinit_gpu_resources() below for exactly where that split lives. Before this fix,
// release_gpu_resources() called ImGui::DestroyContext() on every reinit/device-loss cycle while
// leaving the Win32 WndProc subclass installed - any input message arriving between that
// DestroyContext() and the next successful reinit would reach win32_input.cpp's subclass, which
// used to call ImGui::GetIO() against a destroyed context: a null-pointer dereference in a Release
// build (IM_ASSERT is compiled out there). Finding C2 additionally means the subclass no longer
// calls any ImGui function at all (see win32_input.hpp), which independently removes that crash
// too, but the context/backend lifetime split above is kept regardless, per the review's own
// instruction, since a destroyed-context GetIO() would still be a latent hazard for any future
// code path that reads ImGui state off the window thread.
//
// Finding I3 (final whole-branch review): set_status() now logs only on an actual status
// *transition* (never every frame), a failing reinit now backs off instead of retrying on every
// single Present/on_before_present call (see kReinitRetryIntervalCalls), and the ImGui
// context/Win32-backend/DX12-backend lifecycles are tracked via three independent flags
// (imgui_context_initialized_/win32_backend_initialized_/dx12_backend_initialized_) so a failed
// DX12-backend init cannot leak the Win32 backend's internal state (each is shut down
// independently of the other's success/failure).
#pragma once

#include "data/data_source.hpp"
#include "render/input_toggle.hpp"
#include "render/main_window.hpp"
#include "render/renderer.hpp"

#include <cstddef>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <d3d12.h>
#include <dxgi1_4.h>
#include <windows.h>

struct ImGui_ImplDX12_InitInfo;

namespace kt {

class Dx12Renderer : public IRenderer {
public:
    Dx12Renderer();
    ~Dx12Renderer() override;

    Dx12Renderer(const Dx12Renderer&) = delete;
    Dx12Renderer& operator=(const Dx12Renderer&) = delete;

    RendererStatus status() const override;
    std::string unavailable_reason() const override;

    // Installs the D3D12/DXGI hook (kt::render::install, via do_install()) and wires this
    // instance's handlers to its callbacks. Called once from InitializeTrainer (Task 7's job);
    // this method does not retry on failure - that policy belongs to the caller, not here.
    bool try_install();

    // Explicit-unload teardown only (see src/dll/entry.cpp's DLL_PROCESS_DETACH): quiescent removal
    // of the win32 input subclass and the D3D12/DXGI hook, nothing else. It never calls
    // release_gpu_resources(), wait_for_gpu_idle() or any ImGui shutdown, because those are what
    // deadlock under the loader lock during FreeLibrary. Leaves GPU/ImGui state allocated.
    void shutdown_hooks_only();

    // Test-only, but kept on the real class (not just the fake) because the state machine that
    // increments it - the reinit branch inside handle_before_present() - lives here, in production
    // code; a fake override would only be testing itself.
    int reinit_count_for_test() const { return reinit_count_; }

    // Test-only. Same reasoning as reinit_count_for_test(): the counting itself (not the real
    // D3D12 Release()/GetBuffer()/CreateRenderTargetView() calls, which stay behind the protected
    // virtual seam below) lives in handle_before_present()/handle_resize_buffers(), in production
    // code shared with FakeDx12Renderer's simulate_* helpers.
    // held_buffer_refs_for_test(): how many back-buffer ID3D12Resource COM references this renderer
    // currently holds - must reach 0 before a resize's `before=true` handling returns (correction
    // point 4: any outstanding reference makes the game's own ResizeBuffers call fail).
    unsigned int held_buffer_refs_for_test() const { return held_buffer_refs_; }
    // rtv_count_for_test(): the RTV heap's current logical size (0 while a resize is between its
    // before=true and before=false handling; the new buffer count once before=false completes).
    unsigned int rtv_count_for_test() const { return rtv_count_; }

    // Finding I3: how many consecutive handle_before_present() calls against the same, still-failing
    // swap-chain pointer are skipped before the next reinit attempt - a frame-count-based backoff
    // (not wall-clock: deterministic and host-testable without sleeping in a test) so a failing
    // reinit does not retry on literally every single Present call. Exposed (not just a private
    // constant) so tests/native/test_dx12_renderer.cpp can drive exactly this many simulated calls
    // without hardcoding the number in two places.
    static constexpr int kReinitRetryIntervalCalls = 60;

    // Fix 4 (final whole-branch re-review): small cap on unconsumed pending_swap_chains_ entries -
    // legitimately there should rarely be more than one or two outstanding at once (one real
    // on_create_swap_chain, consumed by the very next handle_before_present for it). Guards against
    // a pathological flood of swap-chain creations that are never consumed (e.g. the hwnd this
    // renderer eventually binds to never matches any of them) growing the map unboundedly for the
    // life of the game process - see handle_create_swap_chain()'s eviction of the oldest unconsumed
    // entry once this cap would otherwise be exceeded. Exposed so
    // tests/native/test_dx12_renderer.cpp can drive exactly this many simulated creations without
    // hardcoding the number in two places.
    static constexpr std::size_t kMaxPendingSwapChains = 8;

    // I-4 (independent review, Important): how many consecutive handle_before_present() calls can
    // go by, while bound to a chain that itself never presents, before Fix 3's "ignore an unrelated
    // swap chain while bound" gate gives up on that binding and allows a pending chain to take over
    // even though current_swap_chain_ is technically still non-null. Reset to 0 every time the
    // actually-bound chain presents (calls_since_bound_chain_presented_), so a second, merely
    // coexisting overlay's own chain interleaving with ours can never trip this as long as our own
    // chain keeps presenting too. 180 calls is ~3 seconds at a steady 60 Present/sec - long enough
    // that no plausible interleaving with a coexisting overlay trips it, short enough that a
    // genuinely dead/replaced window doesn't leave the trainer unresponsive for long. See the
    // combined liveness check in handle_before_present() (is_window_alive() is the other, usually
    // faster-firing half of the same escape).
    static constexpr int kBoundChainLivenessTimeoutCalls = 180;

    // Test-only accessors for Fix 3/Fix 4 coverage - same reasoning as reinit_count_for_test() etc.
    // above: the bookkeeping itself (not any real D3D12/COM call) lives in production code shared
    // with FakeDx12Renderer's simulate_* helpers.
    std::size_t pending_swap_chain_count_for_test() const;
    unsigned long long frame_count_for_test() const { return frame_count_; }
    IDXGISwapChain* current_swap_chain_for_test() const { return current_swap_chain_; }

    // V1 focus-steal port (win32_input.cpp's foreground_action_on_menu_transition(), wired in via
    // the IsExclusiveFullscreenFn callback install_win32_input() takes): true iff the swap chain
    // this renderer is currently bound to (current_swap_chain_) is right now in DXGI EXCLUSIVE
    // fullscreen (IDXGISwapChain::GetFullscreenState()'s own bFullscreen out-parameter, via the
    // query_exclusive_fullscreen_state() seam below).
    //
    // Fix-loop round 1 (independent review, Important): TRUE if no swap chain is bound yet
    // (current_swap_chain_ == nullptr) - the conservative, "cannot determine" answer, same
    // direction as win32_input.hpp's IsExclusiveFullscreenFn's own nullptr-callback default (see
    // that type's own doc comment). An earlier version of this method returned `false` here
    // ("nothing bound, nothing at risk") - that was wrong: the DXGI risk this guards against
    // belongs to the GAME's real swap chain, which exists (and can be in exclusive fullscreen)
    // whether or not THIS renderer's own current_swap_chain_ happens to be bound at this exact
    // moment - e.g. mid-reinit after a failed ImGui_ImplDX12_Init(), or right after a failed
    // Present(), both real production states that correlate with fullscreen-exclusive transitions/
    // device loss in the first place, not states where it is safe to assume "no risk". Reads
    // current_swap_chain_ under state_mutex_, exactly like every other external accessor on this
    // class (status()/unavailable_reason() above) - this is called from win32_input.cpp's window
    // thread, a different thread from whichever one last wrote current_swap_chain_.
    bool is_exclusive_fullscreen() const;

    // Stage 2B: the source draw_frame() reads from (via get_player_state()) to feed the Player
    // State panel - the renderer still only draws a value it was handed, never fetching one
    // itself off the data source's internals (see docs/DECISIONS.md: no direct game-memory access
    // inside an ImGui callback). Null (the default) means the panel always reports "Unavailable" -
    // every existing test and caller that never calls this keeps working unchanged.
    void set_player_state_source(const IDataSource* source);
    // Test-only. Same reasoning as reinit_count_for_test() etc.: FakeDx12Renderer's draw_frame()
    // override is a no-op (same pre-existing boundary as every other real-GPU call this class
    // makes), so nothing exercises the stored pointer from inside draw_frame() in a host test;
    // this at least lets a test confirm the setter stores what it was given.
    const IDataSource* player_state_source_for_test() const;

    // Stage 2B MP: set only in a KCD:MP session - SP values are never presented as MP ones.
    void set_multiplayer_source(const MultiplayerDataSource* source);
    // What the main window shows and talks to; `change` runs under this renderer's lock.
    void set_ui_services(const std::function<void(kt::render::UiServices&)>& change);
    void set_item_browser(kt::render::ItemBrowserPanel* panel);
    kt::render::ItemBrowserPanel* item_browser_for_test() const;
    const MultiplayerDataSource* multiplayer_source_for_test() const;

protected:
    // ---- test seam: real D3D12/ImGui work, overridden by FakeDx12Renderer in tests ----

    kt::render::MenuToggle& menu_toggle_for_test() { return menu_toggle_; }

    // Installs the hook and registers this instance's static trampolines with it. Real
    // implementation calls kt::render::install(); FakeDx12Renderer's override returns a canned
    // result instead, so tests never touch real DXGI/D3D12.
    virtual bool do_install(std::string& why);

    // Removes the hook this instance installed, if any. Real implementation calls
    // kt::render::remove(); overridden to a no-op in tests.
    virtual void do_remove();

    // Late injection: the window and queue of a swap chain the creation hooks never saw. False while
    // they cannot be determined; the pointers are borrowed, like the creation hook's.
    virtual bool find_existing_swap_chain(IDXGISwapChain* swap_chain, HWND& hwnd, ID3D12CommandQueue*& queue,
                                          IDXGISwapChain1*& swap_chain1);

    // The swap chain now presents on this queue (ResizeBuffers1).
    void handle_present_queue(IDXGISwapChain* swap_chain, ID3D12CommandQueue* queue);

    // (Re)builds every GPU/ImGui resource for the given hwnd/queue/swap-chain triple (the one
    // captured by the most recent on_create_swap_chain for this swap chain). Returns false (with
    // `why` set) on any failure. Called synchronously from handle_before_present() whenever the
    // swap-chain identity changes - never from a background thread.
    //
    // Finding C1: this is also where the ImGui context and its Win32 backend are (first-time only)
    // created - via the private ensure_imgui_context_and_win32_backend() helper, guarded by
    // imgui_context_initialized_/win32_backend_initialized_ so a later reinit does not recreate
    // either. Everything else this method builds (device, heaps, back buffers, command
    // allocators/list, fence, and the ImGui_ImplDX12 backend) is DX12-object-lifecycle state that
    // *is* rebuilt on every reinit, by design - release_gpu_resources() below tears down exactly
    // that same set, and nothing more, on every reinit/device-loss cycle.
    virtual bool reinit_gpu_resources(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain,
                                       std::string& why);

    // Releases every DX12-object-lifecycle resource this renderer holds, including the
    // ImGui_ImplDX12 backend (tied to the device/queue being released) - idempotent. Called before
    // a reinit and on device-removed. Finding C1: deliberately does NOT touch the ImGui context or
    // its Win32 backend (ImGui_ImplWin32_Init/Shutdown, CreateContext/DestroyContext) - those live
    // for the HWND's entire lifetime, torn down only by the destructor's
    // shutdown_imgui_context_and_win32_backend() call, never here.
    virtual void release_gpu_resources();

    // Reads the current back-buffer width/height for `swap_chain`. Returns false if it could not
    // be determined (treated the same as a zero size: skip drawing, do not divide by zero).
    virtual bool get_back_buffer_size(IDXGISwapChain* swap_chain, UINT& width, UINT& height) const;

    // Re-queries `swap_chain`'s current buffer count/width/height (real implementation: QueryInterface
    // to IDXGISwapChain1 + GetDesc1). Used both to seed held_buffer_refs_/rtv_count_ right after a
    // normal (non-resize) reinit, and - more importantly - inside handle_resize_buffers(before=false)
    // to independently verify the real ResizeBuffers call actually took effect: HookCallbacks::
    // on_resize_buffers carries no HRESULT, so this is this renderer's only way to detect "asked to
    // handle a resize that didn't actually happen" rather than blindly assuming success. Returns
    // false (or a zero count/width/height) on failure - FakeDx12Renderer's override stands in for
    // GetDesc1's result in tests.
    virtual bool get_swap_chain_buffer_desc(IDXGISwapChain* swap_chain, UINT& count, UINT& width,
                                             UINT& height) const;

    // Releases every back-buffer ID3D12Resource COM reference this renderer holds (Reset()/Release(),
    // not merely marking an RTV heap slot free) - what handle_resize_buffers(before=true) calls
    // before the real, wrapped ResizeBuffers runs, so that call does not fail with
    // DXGI_ERROR_INVALID_CALL because of a reference the game doesn't know about. Does not touch
    // rtv_heap_/command_allocators_/fence_ - those are only resized in recreate_back_buffer_resources()
    // if the buffer count actually changes. No-op override in tests (no real D3D12 object exists).
    virtual void release_back_buffer_resources();

    // Recreates back-buffer resources/RTVs for `new_count` buffers (what handle_resize_buffers
    // (before=false) calls once get_swap_chain_buffer_desc() has confirmed the resize actually took
    // effect): destroys and recreates the RTV descriptor heap itself when new_count differs from the
    // heap's current capacity (a D3D12 descriptor heap's NumDescriptors is fixed at creation time, so
    // a changed buffer count cannot be handled by re-populating the old heap), then GetBuffer()/
    // CreateRenderTargetView() for every new index, then resizes command_allocators_ and
    // frame_fence_values_ to match (a stale fence value from before the resize must never be waited
    // on against a resized/recreated fence-index array). Returns false (with `why` set) on failure.
    virtual bool recreate_back_buffer_resources(IDXGISwapChain* swap_chain, UINT new_count, std::string& why);

    // Builds and submits one ImGui frame into `swap_chain`'s current back buffer, on this
    // renderer's own command list, submitted to the captured queue. Only called when the back
    // buffer is known to be non-zero-sized and gpu resources are initialized.
    virtual void draw_frame(IDXGISwapChain* swap_chain);

    // I-4 (independent review, Important): true iff `hwnd` is still a valid window. Real
    // implementation calls ::IsWindow(hwnd) != FALSE; FakeDx12Renderer overrides with a settable
    // bool, since a real ::IsWindow() call against a fake test HWND would always report false
    // regardless of test intent. Part of handle_before_present()'s liveness escape: a bound chain
    // whose window has been destroyed (e.g. a display-mode/monitor change recreating the window) no
    // longer gets to permanently block a legitimate new chain just because current_swap_chain_ is
    // technically still non-null.
    virtual bool is_window_alive(HWND hwnd) const;

    // V1 focus-steal port: the real-DXGI-call half of is_exclusive_fullscreen() above - calls the
    // real IDXGISwapChain::GetFullscreenState(&fullscreen, nullptr) on `swap_chain` (never null -
    // is_exclusive_fullscreen() already handled the "nothing bound" case before reaching this) and
    // returns its bFullscreen result.
    //
    // Fix-loop round 1 (independent review, Important): TRUE (not false) if the real
    // GetFullscreenState() call itself fails - same "cannot determine -> assume exclusive
    // fullscreen -> skip the foreground steal" direction as is_exclusive_fullscreen()'s own
    // "nothing bound yet" default above; an earlier version of this method defaulted to false
    // ("not exclusive fullscreen") on failure, which this round's review found to be the wrong
    // direction for the same reason given on is_exclusive_fullscreen() above. Separated out as its
    // own protected virtual - same reasoning as get_swap_chain_buffer_desc()/is_window_alive()
    // above - because tests/native/test_dx12_renderer.cpp's fake swap-chain "pointers" are bare
    // integers (reinterpret_cast, never dereferenced), not real COM objects a real
    // GetFullscreenState() call could be made against; FakeDx12Renderer overrides this with a
    // settable bool instead (so this specific failure-path default is not exercised by any test -
    // same pre-existing boundary as the rest of this class's real-DXGI-call seams).
    virtual bool query_exclusive_fullscreen_state(IDXGISwapChain* swap_chain) const;

    // ---- the actual state machine; shared by production and FakeDx12Renderer's simulate_* ----

    // Real HookCallbacks::on_create_swap_chain target: records (hwnd, queue, swap_chain) for
    // handle_before_present() to find once Present is next called on this swap chain.
    void handle_create_swap_chain(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain);

    // Real HookCallbacks::on_before_present target: reinit-on-identity-change, then draw (unless
    // the back buffer is zero-sized).
    void handle_before_present(IDXGISwapChain* swap_chain);

    // Real HookCallbacks::on_present target: device-loss detection (clears current_swap_chain_ so
    // the next on_before_present call, necessarily against a new pointer, re-triggers init) and the
    // Active/frame_count_ bookkeeping for a frame that was actually submitted this call.
    void handle_present(IDXGISwapChain* swap_chain, HRESULT hr);

    // Real HookCallbacks::on_resize_buffers target. `before=true`: wait for the GPU to be done with
    // every back buffer, then release every held back-buffer COM reference (not just its RTV heap
    // slot) - runs before the real, wrapped ResizeBuffers call. `before=false`: independently verify
    // (via get_swap_chain_buffer_desc(), since the callback itself carries no HRESULT) that the
    // resize actually took effect before recreating anything for the new size; on a count change,
    // the RTV heap is destroyed and recreated at the new size, not merely re-populated.
    void handle_resize_buffers(IDXGISwapChain* swap_chain, bool before);

    void set_status(RendererStatus status, std::string reason);

    int reinit_count_ = 0;
    unsigned long long frame_count_ = 0;
    // See held_buffer_refs_for_test()/rtv_count_for_test() above.
    unsigned int held_buffer_refs_ = 0;
    unsigned int rtv_count_ = 0;

private:
    struct PendingSwapChain {
        HWND hwnd = nullptr;
        ID3D12CommandQueue* queue = nullptr;
        IDXGISwapChain1* swap_chain1 = nullptr;
    };

    static void trampoline_on_create_swap_chain(HWND hwnd, ID3D12CommandQueue* queue, IDXGISwapChain1* swap_chain);
    static void trampoline_on_before_present(IDXGISwapChain* swap_chain);
    static void trampoline_on_present(IDXGISwapChain* swap_chain, HRESULT hr);
    static void trampoline_on_resize_buffers(IDXGISwapChain* swap_chain, bool before);
    static void trampoline_on_draw_failed();
    static void trampoline_on_present_queue(IDXGISwapChain* swap_chain, ID3D12CommandQueue* queue);

    // V1 focus-steal port: the IsExclusiveFullscreenFn (win32_input.hpp) passed to install_win32_
    // input() from ensure_imgui_context_and_win32_backend() below - same static-trampoline pattern
    // as the four trampolines above (a raw function pointer cannot carry a `this`, so a static
    // member forwards to s_active instead). Returns true (the conservative "cannot determine,
    // assume unsafe" answer - see IsExclusiveFullscreenFn's own doc comment) if s_active is null,
    // which should not normally happen while this callback is even reachable (it is only ever
    // handed to win32_input.cpp from inside a method this same, already-s_active instance is
    // running), but costs nothing to guard against.
    static bool trampoline_is_exclusive_fullscreen();

    // ImGui_ImplDX12_InitInfo::SrvDescriptorAllocFn/FreeFn targets - ImGui asks for
    // exactly one descriptor (its font atlas), so allocation is just "hand back the heap's first
    // slot." (The second slot is the item icons', see upload_item_icons().)
    static void srv_alloc(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* out_cpu,
                           D3D12_GPU_DESCRIPTOR_HANDLE* out_gpu);
    static void srv_free(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu,
                          D3D12_GPU_DESCRIPTOR_HANDLE gpu);

    // Finding C1: creates the ImGui context and its Win32 backend exactly once (imgui_context_
    // initialized_/win32_backend_initialized_ guard each independently - see Finding I3), setting
    // io.IniFilename/io.LogFilename to nullptr right after CreateContext() (Finding I1: without
    // this, ImGui writes imgui.ini/imgui.log into the game's own current working directory,
    // violating this project's rule that all trainer data stays under
    // %LOCALAPPDATA%\KCD2Trainer-V2). If the Win32 backend is already initialized for a *different*
    // hwnd (a reinit bound to a new window - rare, but not impossible), that stale backend is shut
    // down first via release_win32_backend_if_hwnd_changed(). Also (re-)installs the win32_input
    // WndProc subclass for `hwnd` (idempotent if already installed for the same hwnd - see
    // win32_input.cpp's own install_win32_input() contract). Returns false (with `why` set) only on
    // an actual ImGui_ImplWin32_Init() failure; a failed win32_input subclass install is logged but
    // not treated as fatal (same as before this fix - the renderer still draws, just without
    // INSERT/ESC toggle or click-through gating for this window).
    bool ensure_imgui_context_and_win32_backend(HWND hwnd, std::string& why);

    // Shuts down the Win32 ImGui backend (if a different hwnd than the one it is currently bound to
    // is requested) so ensure_imgui_context_and_win32_backend() can cleanly rebind it - idempotent,
    // a no-op if the backend was never initialized or is already bound to `hwnd`.
    void release_win32_backend_if_hwnd_changed(HWND hwnd);

    // Finding C1: destroys the ImGui context and its Win32 backend - the two pieces of state
    // release_gpu_resources() deliberately never touches. Called only from the destructor (real
    // production code never reaches this otherwise: src/dll/trainer_entry.cpp's g_renderer is never
    // deleted, and shutdown_hooks_only() - the explicit-unload path - never calls this either, for
    // the same loader-lock-deadlock reason it never calls release_gpu_resources()).
    void shutdown_imgui_context_and_win32_backend();

    // Finding I4: true iff `swap_chain` is either the swap chain this renderer is currently bound
    // to (current_swap_chain_), or - for an as-yet-unbound renderer (current_swap_chain_ == nullptr)
    // - a swap chain this renderer has at least seen an on_create_swap_chain for (pending_swap_
    // chains_). Used to filter handle_present()'s device-lost branch and handle_resize_buffers()
    // entirely: a resize or present-failure callback on some other, unrelated swap chain (a second
    // overlay, a D3D11 caller sharing the same hooked factory slot, or a foreign chain this renderer
    // was never bound to) must not tear down or rebuild this renderer's own state. Only
    // handle_before_present()'s own identity-change detection is allowed to rebind
    // current_swap_chain_ to a new value.
    bool is_bound_swap_chain(IDXGISwapChain* swap_chain) const;

    // Fix 4: erases `key` from both pending_swap_chains_ and pending_order_ (its insertion-order
    // bookkeeping) in one step - caller must already hold pending_swap_chains_mutex_.
    void erase_pending_locked(void* key);

    D3D12_CPU_DESCRIPTOR_HANDLE rtv_handle_for(UINT buffer_index) const;
    void wait_for_gpu_idle();
    // Blocks (bounded, same fence/event as wait_for_gpu_idle()) until the GPU has reached the
    // fence value that was last recorded for back-buffer index `index` - i.e. until the commands
    // previously recorded into that index's own command allocator have finished executing. Must
    // be called before Reset()-ing that allocator: resetting a command allocator while the GPU may
    // still be executing commands recorded into it is illegal per the D3D12 contract. A no-op if
    // that index was never submitted yet (recorded value is 0, which the fence has trivially
    // already reached).
    void wait_for_frame_fence(UINT index);

    static Dx12Renderer* s_active;

    // Fix 2 (final whole-branch re-review): DXGI does not guarantee ResizeBuffers and Present run on
    // the same thread, and handle_before_present()/handle_present()/handle_resize_buffers() all
    // read/write the same shared state below (current_swap_chain_, bound_hwnd_, held_buffer_refs_,
    // rtv_count_, device_/queue_/back_buffers_/command_allocators_/frame_fence_values_ and friends,
    // reinit/backoff bookkeeping, status_/unavailable_reason_) with no synchronization between them
    // before this fix. One non-recursive mutex, held for each of those three entry points' entire
    // body (never released partway through and reacquired), is sufficient and does not risk
    // deadlock: traced every call those three methods make (release_gpu_resources/
    // reinit_gpu_resources/draw_frame/get_back_buffer_size/get_swap_chain_buffer_desc/
    // recreate_back_buffer_resources/wait_for_gpu_idle/wait_for_frame_fence/is_bound_swap_chain,
    // down into the real D3D12/DXGI/ImGui calls each makes) and none of them calls back into
    // handle_before_present()/handle_present()/handle_resize_buffers() - there is no re-entrant path
    // through which a thread already holding state_mutex_ could try to acquire it again. The only
    // calls inside these bodies that can block at all are the GPU fence waits
    // (wait_for_gpu_idle()/wait_for_frame_fence(), reached from handle_resize_buffers(before=true)
    // and draw_frame()) - each bounded by a 2000ms WaitForSingleObject timeout, never unbounded, so
    // holding the lock across them serializes (rather than deadlocks) a resize and a Present that
    // land concurrently: correct, since both would otherwise race on exactly the same back-buffer/
    // fence state anyway. Lock ordering: these three entry points may additionally take the
    // pre-existing, separate pending_swap_chains_mutex_ for a brief lookup/erase while already
    // holding state_mutex_ (state_mutex_ -> pending_swap_chains_mutex_, never the reverse -
    // handle_create_swap_chain(), the only other place pending_swap_chains_mutex_ is taken, never
    // touches state_mutex_ at all), so no lock-order inversion is possible either.
    mutable std::mutex state_mutex_;

    // The one window and its services: guarded by state_mutex_ like every other field in this block,
    // even though they are only written at startup (set_*()) and read from draw_frame() -
    // consistent with this class's existing rule that nothing reads/writes this block without
    // the lock, rather than a special case for a field that happens to be effectively immutable.
    kt::render::UiServices ui_;
    kt::render::MainWindow main_window_;

    RendererStatus status_ = RendererStatus::NotImplemented;
    std::string unavailable_reason_ = "native D3D12 Present-hook renderer not yet installed";
    bool install_succeeded_ = false;

    IDXGISwapChain* current_swap_chain_ = nullptr;
    // Finding C2 (small instance #4): populated by on_create_swap_chain (whatever thread creates a
    // swap chain - not necessarily the Present thread) and read by handle_before_present()/
    // is_bound_swap_chain() (the Present thread) - guarded by pending_swap_chains_mutex_. Swap-chain
    // creation is rare, so a plain lock around every access is fine.
    std::unordered_map<void*, PendingSwapChain> pending_swap_chains_;
    // Fix 4: insertion order of the keys currently in pending_swap_chains_ (oldest first) - lets
    // handle_create_swap_chain() evict the oldest unconsumed entry in O(1) amortized when the cap
    // (kMaxPendingSwapChains) would otherwise be exceeded, and lets erase_pending_locked() remove a
    // consumed entry's position too, so eviction always targets the genuinely oldest surviving
    // entry. Guarded by the same pending_swap_chains_mutex_ as the map itself - never touched
    // without it.
    std::vector<void*> pending_order_;
    mutable std::mutex pending_swap_chains_mutex_;
    bool frame_submitted_this_call_ = false;

    // Fix 3: the hwnd this renderer is currently bound to, as tracked by the shared state machine
    // itself (handle_before_present()) - distinct from hwnd_ below, which is only ever set by the
    // real reinit_gpu_resources() and therefore never populated when FakeDx12Renderer overrides that
    // method entirely for tests. Used to tell a legitimate same-window swap-chain recreation (while
    // still bound) apart from some entirely unrelated swap chain belonging to a different window.
    HWND bound_hwnd_ = nullptr;

    // C-1 (independent review, Critical): Fix 4 erases a pending_swap_chains_ entry as soon as it is
    // consumed by a successful bind. But the renderer legitimately needs to *re*-bind the exact same
    // swap-chain pointer later - e.g. after recreate_back_buffer_resources() fails inside
    // handle_resize_buffers(before=false), or any FAILED Present in handle_present() - both of which
    // clear current_swap_chain_ to null so the next handle_before_present() for that SAME pointer is
    // necessarily treated as an identity change again, with no new on_create_swap_chain in between
    // (the game didn't recreate the swap chain, this is a transient blip on the existing one). With
    // the pending entry already erased, there would be no hwnd/queue/swap_chain1 left to rebind from.
    // bound_key_/bound_entry_ retain the most recently successfully-consumed entry (overwritten on
    // every successful bind, whichever pointer it was for) specifically so handle_before_present()
    // can fall back to it when the presenting pointer equals bound_key_ but has no pending_swap_chains_
    // entry of its own anymore. Guarded by state_mutex_ (only ever touched from inside
    // handle_before_present(), which already holds it).
    void* bound_key_ = nullptr;
    PendingSwapChain bound_entry_{};

    // Finding I3: frame-count-based backoff for a failing reinit, so handle_before_present() does
    // not retry on literally every single Present call once a swap chain's reinit has failed.
    // last_failed_swap_chain_ is deliberately a bare pointer used only for identity comparison
    // (never dereferenced) - the same pattern current_swap_chain_ already uses.
    IDXGISwapChain* last_failed_swap_chain_ = nullptr;
    int calls_since_last_failed_reinit_ = 0;

    // I-4: how many consecutive handle_before_present() calls have passed since the currently-bound
    // chain (current_swap_chain_) itself last presented - reset to 0 every time
    // swap_chain == current_swap_chain_, incremented every time a different, otherwise-ignored
    // chain is seen while still bound. See kBoundChainLivenessTimeoutCalls above.
    int calls_since_bound_chain_presented_ = 0;

    // ---- real GPU/ImGui state (never touched by FakeDx12Renderer's overrides) ----
    bool gpu_initialized_ = false;
    ID3D12Device* device_ = nullptr;
    std::set<void*> unsupported_;  // chains with a queue per buffer: not drawn on
    ID3D12CommandQueue* queue_ = nullptr;      // borrowed - the hook's own contract, never Release()d
    HWND hwnd_ = nullptr;
    UINT buffer_count_ = 0;
    UINT rtv_descriptor_size_ = 0;
    ID3D12DescriptorHeap* rtv_heap_ = nullptr;
    ID3D12DescriptorHeap* srv_heap_ = nullptr;
    // The item icons (items/item_icons.hpp): one BC7 texture in the SRV heap's second slot, uploaded once
    // per device by upload_item_icons(). The upload buffer lives until the GPU has copied it.
    void upload_item_icons();
    void release_item_icons();  // the GPU must be idle
    ID3D12Resource* icon_texture_ = nullptr;
    ID3D12Resource* icon_upload_ = nullptr;
    UINT64 icon_upload_fence_ = 0;  // 0 = its frame is not submitted yet
    bool icon_upload_failed_ = false;
    std::vector<ID3D12Resource*> back_buffers_;
    std::vector<ID3D12CommandAllocator*> command_allocators_;
    ID3D12GraphicsCommandList* command_list_ = nullptr;
    ID3D12Fence* fence_ = nullptr;
    UINT64 fence_value_ = 0;
    HANDLE fence_event_ = nullptr;
    // frame_fence_values_[i]: the fence value the GPU must reach before back-buffer index i's
    // command allocator can be Reset() again (the value signaled by the submission that last used
    // it). Sized to buffer_count_ in reinit_gpu_resources(); 0 means "never submitted yet."
    std::vector<UINT64> frame_fence_values_;
    // Finding C1/I3: three independent lifecycle flags, each shut down only when it was actually
    // set (never bundled into one "imgui_initialized_" flag the way this used to be) - see
    // ensure_imgui_context_and_win32_backend()/release_gpu_resources()/
    // shutdown_imgui_context_and_win32_backend(). dx12_backend_initialized_ guards
    // ImGui_ImplDX12_Init/Shutdown (torn down and rebuilt every reinit, tied to the device/queue);
    // imgui_context_initialized_/win32_backend_initialized_ guard ImGui::CreateContext/DestroyContext
    // and ImGui_ImplWin32_Init/Shutdown respectively (created once, for the HWND's entire lifetime).
    bool dx12_backend_initialized_ = false;
    bool imgui_context_initialized_ = false;
    bool win32_backend_initialized_ = false;
    // Which hwnd the Win32 backend (and the win32_input subclass) is currently bound to, if any -
    // lets ensure_imgui_context_and_win32_backend() detect a hwnd change across a reinit.
    HWND imgui_backend_hwnd_ = nullptr;

    // Drives the WndProc subclass (src/render/win32_input.hpp) installed against hwnd_ once it is
    // known (reinit_gpu_resources(), right after ImGui_ImplWin32_Init succeeds). Owned here (not by
    // win32_input.cpp) because its lifetime must outlive the subclass for as long as it is
    // installed, and must never be destroyed before remove_win32_input() runs in the destructor.
    kt::render::MenuToggle menu_toggle_;
};

}  // namespace kt
