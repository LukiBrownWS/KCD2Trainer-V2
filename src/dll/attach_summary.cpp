#include "dll/attach_summary.hpp"

#include <sstream>

namespace kt {

std::string build_attach_summary(const AttachSummary& s) {
    std::ostringstream out;
    out << "KCD2Trainer-V2 attached\n";
    out << "  game mode: " << s.game_mode << "\n";
    out << "  engine: " << (s.engine_found ? "found (gEnv validated)" : "not found")
        << (s.engine_note.empty() ? std::string() : " - " + s.engine_note) << "\n";
    out << "  features: " << s.feature_count << " total, " << s.implemented_count << " implemented, "
        << s.tested_count << " tested, " << s.real_game_verified_count << " real-game verified, "
        << s.not_implemented_count << " not implemented, " << s.unavailable_count << " unavailable\n";
    out << "  data source: " << (s.data_source_status == DataSourceStatus::Available       ? "available"
                                  : s.data_source_status == DataSourceStatus::Unavailable    ? "unavailable"
                                                                                              : "not implemented")
        << "\n";
    // Problem C (real-game report): this used to collapse Error into the exact same text as
    // NotImplemented ("not implemented") - an Error state is a real failure, not "not implemented
    // yet", and conflating them is confusing right where a reader is most likely to actually look
    // at this line. All three RendererStatus values now render distinctly. Feature Registry status
    // text (the "features:" line above) is deliberately untouched by this fix.
    const char* renderer_text = "not implemented yet";
    if (s.renderer_status == RendererStatus::Active) {
        renderer_text = "active";
    } else if (s.renderer_status == RendererStatus::Error) {
        renderer_text = "error (see trainer.log for the specific reason)";
    }
    // This line is an honest snapshot taken at attach time (right after try_install() succeeds),
    // genuinely before the game's own render loop has necessarily started - not stale data, just
    // an early reading. Real-time status transitions (NotImplemented -> Error -> Active) are
    // already logged separately, as they happen, by Dx12Renderer::set_status()'s own
    // transition-only logging (untouched by this fix) - say so here so a reader does not mistake
    // this one-shot line for a live status.
    out << "  renderer: " << renderer_text
        << " (snapshot at attach time; later status transitions are logged separately as they happen)";
    return out.str();
}

}  // namespace kt
