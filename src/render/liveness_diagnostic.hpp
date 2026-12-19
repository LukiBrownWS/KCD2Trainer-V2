// Cross-instance liveness diagnostic (Stage 2A Task 7; see the plan's "Verifying the
// vtable-sharing assumption", check #2). A read-only, one-shot background check: it sleeps once,
// then reads kt::render::saw_independent_present()/saw_independent_swap_chain_creation() (Task 2)
// exactly once each and logs one named outcome per signal (Finding I2: these used to be a single
// combined flag, which could make this diagnostic falsely report success - an armed Present
// firing on some vtable-shared-but-unrelated instance - even when the swap-chain-creation hook
// itself never actually fired, meaning no queue/hwnd pairing was ever captured to draw against).
// It never touches a D3D12/ImGui object, and never writes to any dx12_hook/Dx12Renderer state -
// the Global Constraint that any background thread this plan adds is read-only with respect to
// D3D12/ImGui objects applies to this thread by construction, not by convention:
// saw_independent_present()/saw_independent_swap_chain_creation() are the only functions it calls
// into either module.
#pragma once

#include <chrono>

namespace kt::render {

// Spawns a detached, one-shot worker thread that sleeps for `delay`, then logs whether a real
// (non-dummy) swap-chain instance has been observed since a successful try_install(). Safe to
// call only after try_install() has already succeeded (Task 7's InitializeTrainer wiring is the
// only caller). Returns immediately; does not block the calling (init) thread for `delay`.
void start_liveness_diagnostic(std::chrono::seconds delay);

}  // namespace kt::render
