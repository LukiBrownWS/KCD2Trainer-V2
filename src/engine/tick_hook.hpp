// A transparent detour on CharacterManager::Update (vtable slot, see kcd2_layout.hpp) so a
// registered callback runs once per frame on the game's real main thread - the only thread
// KCD2Trainer-SP (V1) ever called Lua/script-system functions from (KCD2Trainer-SP/CLAUDE.md:
// "Lua and entity access must stay on the main thread"). Ported from KCD2Trainer-SP's
// src/trainer/core/hook.cpp, VtableSlot mode only: its WindowMessage fallback is not ported in
// this first Stage 2B slice (see docs/KNOWN_ISSUES.md) - if this hook cannot be installed, the
// caller is expected to leave the dependent feature Unavailable, not silently retry with a
// weaker mechanism.
#pragma once
#include <chrono>
#include <cstdint>
#include <string>

#include "engine/pe_image.hpp"

namespace kt {

// Must be set before main_tick_hook_install() for the callback to ever actually run. Replaces
// any callback set earlier (there is only ever one).
void set_main_tick_callback(void (*callback)());

// `character_manager_vtable`/`real_update_entry` must come from the SAME GameEngine::attach()
// call (vtables().character_manager / character_manager_update()) - this function never searches
// for them itself. False and `why` set if either is 0, if the vtable slot's current value does
// not match `real_update_entry` once jump-chains are followed (another module may already own
// this slot), or if the page is not writable.
bool main_tick_hook_install(const ImageView& image, std::uintptr_t character_manager_vtable,
                             std::uintptr_t real_update_entry, std::string& why);

// Restores the original vtable slot. Safe to call even if install() was never called or failed.
void main_tick_hook_remove();

bool main_tick_hook_installed();

// Independent review (Important, Stage 2B): dx12_hook.hpp's begin_shutdown()/wait_for_quiescence()
// exist so a trampoline call already in flight on another thread finishes naturally before this
// DLL's own code can disappear underneath it (FreeLibrary) - main_tick_hook_remove() had no
// equivalent, even though its trampoline (tick_trampoline.S) can be mid-way through a
// longer-than-a-single-call operation (a Lua exec_lua() round trip) when removal happens. Same
// two-call contract as dx12_hook's pair: call main_tick_hook_begin_shutdown() first (new calls
// stop invoking the registered callback, but the trampoline still always tail-jumps to the real
// original CharacterManager::Update - the game itself is never skipped), then
// main_tick_hook_wait_for_quiescence() before main_tick_hook_remove() actually restores the slot.
void main_tick_hook_begin_shutdown();
bool main_tick_hook_wait_for_quiescence(std::chrono::milliseconds timeout);

}  // namespace kt
