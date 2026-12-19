// The stable contract later stages build native feature backends against: a data source reports
// whether it can actually serve requests right now, instead of a backend silently returning nothing.
// Native Core (and the Feature Registry) must not be coupled to any one backend - this interface is
// what lets SinglePlayerDataSource, MultiplayerDataSource, or a later third kind, be swapped freely.
#pragma once
#include <string>

namespace kt {

enum class DataSourceStatus {
    Available,       // ready to serve requests
    Unavailable,     // was built, but cannot serve requests right now (e.g. not attached to a process)
    NotImplemented,  // the backend itself has not been built yet
};

class IDataSource {
public:
    virtual ~IDataSource() = default;
    virtual DataSourceStatus status() const = 0;
    // Non-empty whenever status() != Available.
    virtual std::string unavailable_reason() const = 0;
};

// Stage 1 stub: honestly NotImplemented. Stage 4 replaces this with the real single-player backend
// (native reads through the engine layer) without changing IDataSource or any of its callers.
class SinglePlayerDataSource final : public IDataSource {
public:
    DataSourceStatus status() const override { return DataSourceStatus::NotImplemented; }
    std::string unavailable_reason() const override {
        return "native single-player data source not yet implemented (planned for Stage 4)";
    }
};

// Stage 1 stub: honestly NotImplemented. A real implementation talks to KCD:MP's documented,
// server-authoritative gamemode API rather than any client-side script-guard bypass.
class MultiplayerDataSource final : public IDataSource {
public:
    DataSourceStatus status() const override { return DataSourceStatus::NotImplemented; }
    std::string unavailable_reason() const override {
        return "native multiplayer data source not yet implemented (planned for Stage 4/6, via "
               "KCD:MP's documented server-authoritative gamemode API)";
    }
};

}  // namespace kt
