#include "engine/sp_data_source.hpp"
#include "data/mp_data_source.hpp"
#include "test.hpp"

using namespace kt;

TEST(single_player_data_source_honestly_reports_not_implemented) {
    SinglePlayerDataSource sp;
    const IDataSource& source = sp;
    CHECK(source.status() == DataSourceStatus::NotImplemented);
    CHECK(!source.unavailable_reason().empty());
}

TEST(multiplayer_data_source_honestly_reports_not_implemented) {
    MultiplayerDataSource mp;
    const IDataSource& source = mp;
    CHECK(source.status() == DataSourceStatus::NotImplemented);
    CHECK(!source.unavailable_reason().empty());
}

TEST(the_two_backends_are_independent_implementations_of_one_contract) {
    SinglePlayerDataSource sp;
    MultiplayerDataSource mp;
    const IDataSource* a = &sp;
    const IDataSource* b = &mp;
    CHECK(a->unavailable_reason() != b->unavailable_reason());
}
