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

FeatureAvailability feature_availability(FeatureProvider provider, const RuntimeInputs& in) {
    switch (provider) {
        case FeatureProvider::ClientLocal: return {true, {}};
        case FeatureProvider::GameRuntime:
            // The guard is named first: it is the reason that matters when it is on, whatever the channel does.
            if (in.client_blocks_scripts) return {false, client_scripts_blocked_reason()};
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
