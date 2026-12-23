// How the trainer is tied to the player's own server-side character, and what the player reads when
// the companion refuses. No chat command: the kt_vitals companion (2.3.0+) links a request to the one
// connected player whose GetPlayerIP is the request's peer address, and refuses when that is not
// exactly one player or the player is already linked to another trainer. The trainer only presents
// its random per-run code (X-KT-Link) so the companion can recognise it on the next request.
#pragma once
#include <string>
#include <string_view>

namespace kt {

// The companion's 403 error codes about the link.
bool is_companion_link_refusal(std::string_view code);

// A Polish reason for one of them (or for an unknown code): what happened and why the feature is not
// available. Never asks the player to type anything in chat.
std::string companion_link_refusal_text(std::string_view code);

// kt_grant's refusal to change a character over a link made from the address alone (it proves only
// "someone at the player's IP"): reading the player's own values works, adding items does not.
inline constexpr const char* kAddressLinkReadOnly = "address_link_read_only";
std::string address_link_read_only_text();

// The error code of a companion 403 JSON body ({"error": "..."}); "not_linked" when it gives none.
std::string companion_refusal_code(const std::string& body);

}  // namespace kt
