#include "dll/attach_summary.hpp"

#include <sstream>

namespace kt {

std::string build_attach_summary(const AttachSummary& s) {
    std::ostringstream out;
    out << "KCD2Trainer-V2 attached\n";
    out << "  engine: " << (s.engine_found ? "found (gEnv validated)" : "not found") << "\n";
    out << "  features: " << s.feature_count << " total, " << s.implemented_count << " implemented, "
        << s.tested_count << " tested, " << s.not_implemented_count << " not implemented, "
        << s.unavailable_count << " unavailable\n";
    out << "  data source: " << (s.data_source_status == DataSourceStatus::Available       ? "available"
                                  : s.data_source_status == DataSourceStatus::Unavailable    ? "unavailable"
                                                                                              : "not implemented")
        << "\n";
    out << "  renderer: " << (s.renderer_status == RendererStatus::Active ? "active" : "not implemented");
    return out.str();
}

}  // namespace kt
