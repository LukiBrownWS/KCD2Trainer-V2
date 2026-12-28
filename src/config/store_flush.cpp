#include "config/store_flush.hpp"

#include <string>

#include "config/settings.hpp"
#include "core/guard.hpp"
#include "core/log.hpp"

namespace kt {

void flush_both_stores(SettingsStore& settings, OperationHistory& history) {
    // Each store is flushed inside its own guard: should one store's flush() throw (e.g. out of memory
    // while serialising), the exception stops there and the other store is still written. The two guards
    // keep independent log budgets, so a store that fails every tick is logged a bounded number of times.
    static std::atomic<int> settings_errors{0};
    static std::atomic<int> history_errors{0};
    run_guarded_counted("stores: settings flush", settings_errors, [&] {
        std::string error;
        settings.flush(error);
        if (!error.empty()) log::warn(error);
    });
    run_guarded_counted("stores: history flush", history_errors, [&] {
        std::string error;
        history.flush(error);
        if (!error.empty()) log::warn(error);
    });
}

}  // namespace kt
