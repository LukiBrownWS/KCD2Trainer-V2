// The one word the interface shows for a function that cannot be used (UI-1). The reason is never drawn
// next to it: it is in trainer.log (logged once per state change), not in the menu (UI-3).
#pragma once

namespace kt::render {

inline constexpr const char* kUnavailableLabel = "niedostępne";

}  // namespace kt::render
