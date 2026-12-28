// INDEP-3: the real save path stores_worker (src/dll/trainer_entry.cpp) runs on every tick. It is pulled
// out here as a minimal unit so the DLL worker and the unit test exercise the same code, not a copy.
//
// flush_both_stores() flushes the settings store and the operation history INDEPENDENTLY of each other:
// an exception thrown by one store's flush() must not stop the other store from being written. Combined
// with SettingsStore/OperationHistory::flush() keeping a changed value dirty when a write fails, a single
// failing write neither ends saving nor blocks the other store, and the next successful tick writes it.
#pragma once

namespace kt {

class SettingsStore;
class OperationHistory;

// Flushes both stores; each flush is guarded on its own (run_guarded) so one store throwing cannot block
// the other, and each store's own write-error string is logged. Safe to call every tick.
void flush_both_stores(SettingsStore& settings, OperationHistory& history);

}  // namespace kt
