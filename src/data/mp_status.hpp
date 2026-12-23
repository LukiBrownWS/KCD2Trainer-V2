// Parsers for the two HTTP documents the multiplayer layer reads:
//  1. KCD:MP's own documented status endpoint (server.toml `[server] http_status`, default true:
//     "answers http://<host>:<port>/ with the server's status as JSON ... a server nobody can join
//     right now answers 503" - docs.kcd-mp.com/getting-started/server-config). Key names below are
//     the ones a real KcdMp.Server 0.52.0 returned on 2026-12-22 (tests/native/test_mp_status.cpp);
//     a key that is missing stays "unknown" (-1 / empty), never guessed.
//  2. The kt_vitals companion's reply (protocol defined by this project, kcdmp-companion/kt_vitals).
#pragma once
#include <string>

#include "contracts/multiplayer_state.hpp"

namespace kt {

ServerStatus parse_server_status(int http_status, const std::string& body);

VitalsReply parse_vitals_reply(int http_status, const std::string& body);

}  // namespace kt
