#include "engine/tick_hook.hpp"

#include <windows.h>

#include <atomic>

#include "core/guard.hpp"
#include "core/log.hpp"
#include "engine/kcd2_layout.hpp"
#include "engine/rtti.hpp"

extern "C" void kt_v2_tick_trampoline();
extern "C" std::uintptr_t kt_v2_original_update;

namespace kt {
namespace {

void (*g_callback)() = nullptr;
std::uintptr_t* g_slot = nullptr;
// Independent review (Important, Stage 2B): same quiescent-shutdown pair as dx12_hook.cpp's
// g_shutting_down/g_in_flight/InFlightGuard - see tick_hook.hpp's doc comment on
// main_tick_hook_begin_shutdown()/main_tick_hook_wait_for_quiescence().
std::atomic<bool> g_shutting_down{false};
std::atomic<long> g_in_flight{0};

struct InFlightGuard {
    InFlightGuard() { g_in_flight.fetch_add(1, std::memory_order_acq_rel); }
    ~InFlightGuard() { g_in_flight.fetch_sub(1, std::memory_order_acq_rel); }
};

// Same proven technique as dx12_hook.cpp's virtual_protect_patch() and KCD2Trainer-SP's
// hook.cpp's write_slot(): make the page writable, atomically swap the one pointer-sized slot,
// restore the page's original protection, flush the instruction cache for it.
bool write_slot(std::uintptr_t* slot, std::uintptr_t value) {
    DWORD old_protect = 0;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old_protect)) return false;
    InterlockedExchange64(reinterpret_cast<volatile LONG64*>(slot), static_cast<LONG64>(value));
    DWORD tmp = 0;
    VirtualProtect(slot, sizeof(*slot), old_protect, &tmp);
    FlushInstructionCache(GetCurrentProcess(), slot, sizeof(*slot));
    return true;
}

}  // namespace

void set_main_tick_callback(void (*callback)()) { g_callback = callback; }

bool main_tick_hook_install(const ImageView& image, std::uintptr_t character_manager_vtable,
                             std::uintptr_t real_update_entry, std::string& why) {
    if (!character_manager_vtable || !real_update_entry) {
        why = character_manager_vtable ? "Update AOB not found" : "CharacterManager vtable not found";
        return false;
    }
    auto* slot = reinterpret_cast<std::uintptr_t*>(character_manager_vtable) + layout::kCharacterManagerUpdateSlot;
    const std::uintptr_t current = *slot;
    if (follow_jumps(image, current) != real_update_entry || !image.in_exec(current)) {
        why = "Update slot and AOB disagree (another module may already hook it)";
        return false;
    }
    g_shutting_down.store(false, std::memory_order_release);
    kt_v2_original_update = current;
    if (!write_slot(slot, reinterpret_cast<std::uintptr_t>(&kt_v2_tick_trampoline))) {
        why = "vtable slot not writable";
        return false;
    }
    g_slot = slot;
    log::info("tick_hook: CharacterManager::Update slot hooked");
    return true;
}

void main_tick_hook_remove() {
    if (g_slot) {
        write_slot(g_slot, kt_v2_original_update);
        g_slot = nullptr;
    }
}

bool main_tick_hook_installed() { return g_slot != nullptr; }

void main_tick_hook_begin_shutdown() { g_shutting_down.store(true, std::memory_order_release); }

bool main_tick_hook_wait_for_quiescence(std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (g_in_flight.load(std::memory_order_acquire) != 0) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        Sleep(1);  // yields - never a hard busy-loop burning a core
    }
    return true;
}

}  // namespace kt

// Called from kt_v2_tick_trampoline (tick_trampoline.S), once per CharacterManager::Update call,
// i.e. once per frame on the game's real main thread. The InFlightGuard covers this whole call
// (including whatever the registered callback does - a Lua exec_lua() round trip can take
// noticeably longer than a single frame) so main_tick_hook_wait_for_quiescence() can observe a
// call still running here before whoever removed the hook proceeds. g_shutting_down is checked
// AFTER the guard is constructed, so a call that starts just before shutdown is requested is
// still correctly counted as in-flight for the waiter to see. The real CharacterManager::Update
// itself is never skipped by any of this - that unconditional tail-jump lives entirely in
// tick_trampoline.S, after this function returns, regardless of what happens here. A C++
// exception must never cross back into the engine's own frames; this does not catch a hardware
// fault (SEH, e.g. an access violation) - same boundary KCD2Trainer-SP's own tick hook accepts.
// The callback (on_main_tick) already guards each module separately (INDEP-2); run_guarded here is
// the last-resort boundary that still LOGS anything that somehow escaped - never a silent catch (...).
extern "C" void kt_v2_on_main_tick() {
    kt::InFlightGuard guard;
    if (kt::g_shutting_down.load(std::memory_order_acquire)) return;
    kt::run_guarded("tick: main callback", [] {
        if (kt::g_callback) kt::g_callback();
    });
}
