// The linked player's own inventory in KCD:MP, as the server records it: the reply of the kt_vitals
// companion's GET /kt/v1/inventory (kcdmp-companion/kt_vitals, 2.2.0+). Pure parser, no I/O.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace kt {

struct InventoryEntry {  // one stack
    std::string item;    // class GUID
    int amount = 0;
    int condition = -1;  // 0..100, -1 = the server did not say
    int quality = 0;     // 1..4, 0 = the server did not say
    bool worn = false;
    std::string name;    // the server's own name of a tagged item, else empty
};

struct OwnInventory {
    std::vector<InventoryEntry> entries;
    std::size_t total = 0;  // stacks on the server; more than entries.size() = the list was cut
};

enum class InventoryOutcome { Ok, NotInWorld, NotLinked, RateLimited, NotSupported, ProtocolError };

struct InventoryReply {
    InventoryOutcome outcome = InventoryOutcome::ProtocolError;
    std::string detail;  // why, for ProtocolError
    OwnInventory inventory;
};

InventoryReply parse_inventory_reply(int http_status, const std::string& body);

}  // namespace kt
