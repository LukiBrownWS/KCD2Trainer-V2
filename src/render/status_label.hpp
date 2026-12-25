// The one word the interface shows for a function that cannot be used (UI-1). The reason is never drawn
// next to it: it is on the Status page (render/diagnostics_model) and in the log.
#pragma once

namespace kt::render {

inline constexpr const char* kUnavailableLabel = "niedostępne";

}  // namespace kt::render
