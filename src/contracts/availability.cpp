#include "contracts/availability.hpp"

namespace kt {

const char* provider_name(FeatureProvider provider) {
    switch (provider) {
        case FeatureProvider::ClientLocal: return "ClientLocal";
        case FeatureProvider::GameRuntime: return "GameRuntime";
        case FeatureProvider::LocalData: return "LocalData";
        case FeatureProvider::ServerService: return "ServerService";
    }
    return "?";
}

const char* client_scripts_blocked_reason() {
    return "klient KCD:MP blokuje skrypty klienta (ochrona gry) – trener ich nie używa";
}

FeatureAvailability game_runtime_availability(const std::function<bool()>& script_channel_ready,
                                              const std::function<bool()>& scripts_allowed,
                                              const std::function<bool()>& script_channel_failed) {
    RuntimeInputs in;
    in.script_channel_ready = !script_channel_ready || script_channel_ready();
    in.script_channel_failed = static_cast<bool>(script_channel_failed) && script_channel_failed();
    in.client_blocks_scripts = static_cast<bool>(scripts_allowed) && !scripts_allowed();
    return feature_availability(FeatureProvider::GameRuntime, in);
}

FeatureAvailability feature_availability(FeatureProvider provider, const RuntimeInputs& in) {
    switch (provider) {
        case FeatureProvider::ClientLocal: return {true, {}};
        case FeatureProvider::GameRuntime:
            // The guard is named first: it is the reason that matters when it is on, whatever the channel does.
            if (in.client_blocks_scripts) return {false, client_scripts_blocked_reason()};
            // A permanent failure (the engine was never found, or the tick hook could not be installed) is
            // reported as such - never as the temporary "not ready yet", which would read as a hang.
            if (in.script_channel_failed)
                return {false, "nie udało się połączyć z silnikiem gry w tej sesji – uruchom grę ponownie"};
            if (!in.script_channel_ready) return {false, "kanał skryptowy gry nie jest jeszcze gotowy"};
            return {true, {}};
        case FeatureProvider::LocalData:
            if (!in.local_data_ready) return {false, "pliki danych gry nie zostały wczytane"};
            return {true, {}};
        case FeatureProvider::ServerService:
            if (!in.server_data_ready) return {false, "serwer nie udostępnia danych"};
            return {true, {}};
    }
    return {false, "nieznane źródło danych"};
}

}  // namespace kt
