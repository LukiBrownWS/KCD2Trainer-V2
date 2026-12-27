// UNIFY-1: whether a feature can be used is worked out at run time from what works right now (the
// game's script channel, the KCD:MP client's guard, the server's data, the local files) - never from a
// "mode" the program is in.
#include "contracts/availability.hpp"
#include "features/registry.hpp"
#include "test.hpp"

using namespace kt;

namespace {
RuntimeInputs everything_works() {
    RuntimeInputs in;
    in.script_channel_ready = true;
    in.client_blocks_scripts = false;
    in.server_data_ready = true;
    in.local_data_ready = true;
    return in;
}
}  // namespace

TEST(client_local_features_need_nothing) {
    const RuntimeInputs in;  // nothing works
    const FeatureAvailability a = feature_availability(FeatureProvider::ClientLocal, in);
    CHECK(a.available);
    CHECK(a.reason.empty());
}

TEST(game_runtime_features_need_the_script_channel) {
    RuntimeInputs in = everything_works();
    CHECK(feature_availability(FeatureProvider::GameRuntime, in).available);
    in.script_channel_ready = false;
    const FeatureAvailability a = feature_availability(FeatureProvider::GameRuntime, in);
    CHECK(!a.available);
    CHECK(!a.reason.empty());
}

TEST(a_kcdmp_client_that_blocks_client_scripts_makes_game_runtime_features_unavailable_for_that_reason) {
    RuntimeInputs in = everything_works();
    in.client_blocks_scripts = true;  // the channel may even answer; the guard is respected, never worked around
    const FeatureAvailability a = feature_availability(FeatureProvider::GameRuntime, in);
    CHECK(!a.available);
    CHECK(a.reason.find("KCD:MP") != std::string::npos);
    CHECK(a.reason.find("skrypt") != std::string::npos);
    // the block is an input to availability, not a mode: the other providers do not care about it
    CHECK(feature_availability(FeatureProvider::LocalData, in).available);
    CHECK(feature_availability(FeatureProvider::ServerService, in).available);
    CHECK(feature_availability(FeatureProvider::ClientLocal, in).available);
}

TEST(the_block_wins_over_a_missing_channel_in_the_reason) {
    RuntimeInputs in;  // channel not ready AND blocked: the guard is the reason that matters to the user
    in.client_blocks_scripts = true;
    const FeatureAvailability a = feature_availability(FeatureProvider::GameRuntime, in);
    CHECK(!a.available);
    CHECK(a.reason.find("KCD:MP") != std::string::npos);
}

TEST(server_services_need_the_servers_data_and_local_data_needs_the_files) {
    RuntimeInputs in = everything_works();
    in.server_data_ready = false;
    const FeatureAvailability server = feature_availability(FeatureProvider::ServerService, in);
    CHECK(!server.available);
    CHECK(!server.reason.empty());
    CHECK(feature_availability(FeatureProvider::LocalData, in).available);
    in = everything_works();
    in.local_data_ready = false;
    CHECK(!feature_availability(FeatureProvider::LocalData, in).available);
    CHECK(feature_availability(FeatureProvider::ServerService, in).available);
}

TEST(no_reason_names_a_mode_of_the_program) {
    RuntimeInputs in;
    in.client_blocks_scripts = true;
    for (const FeatureProvider p : {FeatureProvider::ClientLocal, FeatureProvider::GameRuntime, FeatureProvider::LocalData,
                                    FeatureProvider::ServerService}) {
        const std::string why = feature_availability(p, in).reason;
        CHECK(why.find("Single Player") == std::string::npos);
        CHECK(why.find("Multiplayer") == std::string::npos);
        CHECK(why.find("tryb") == std::string::npos);
    }
}

TEST(every_registry_entry_gets_an_availability_through_its_provider) {
    const FeatureRegistry reg = build_default_registry();
    const RuntimeInputs in = everything_works();
    for (const FeatureDescriptor& f : reg.all()) CHECK(feature_availability(f.provider, in).available);
    RuntimeInputs blocked = everything_works();
    blocked.client_blocks_scripts = true;
    CHECK(!feature_availability(reg.find("player.god_mode")->provider, blocked).available);
    CHECK(feature_availability(reg.find("items.browser")->provider, blocked).available);
    CHECK(feature_availability(reg.find("overlay.crosshair")->provider, blocked).available);
}

TEST(provider_names_are_stable_text_for_the_feature_matrix) {
    CHECK_EQ(std::string(provider_name(FeatureProvider::ClientLocal)), std::string("ClientLocal"));
    CHECK_EQ(std::string(provider_name(FeatureProvider::GameRuntime)), std::string("GameRuntime"));
    CHECK_EQ(std::string(provider_name(FeatureProvider::LocalData)), std::string("LocalData"));
    CHECK_EQ(std::string(provider_name(FeatureProvider::ServerService)), std::string("ServerService"));
}
