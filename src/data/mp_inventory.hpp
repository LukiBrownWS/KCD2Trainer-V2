// The linked player's own inventory in KCD:MP, as the server records it: the reply of the kt_vitals
// companion's GET /kt/v1/inventory (kcdmp-companion/kt_vitals, 2.2.0+). Pure parser, no I/O.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "contracts/multiplayer_state.hpp"

namespace kt {

enum class InventoryOutcome { Ok, NotInWorld, NotLinked, RateLimited, NotSupported, ProtocolError };

struct InventoryReply {
    InventoryOutcome outcome = InventoryOutcome::ProtocolError;
    std::string detail;  // why, for ProtocolError
    OwnInventory inventory;
};

InventoryReply parse_inventory_reply(int http_status, const std::string& body);

}  // namespace kt
