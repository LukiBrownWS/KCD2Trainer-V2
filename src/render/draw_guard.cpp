#include "render/draw_guard.hpp"

#include <exception>

#include <imgui.h>
#include <imgui_internal.h>

namespace kt::render {

std::string draw_in_boundary(const std::function<void()>& body) {
    ImGuiErrorRecoveryState snapshot;
    ImGui::ErrorRecoveryStoreState(&snapshot);
    try {
        if (body) body();
        return {};
    } catch (const std::exception& e) {
        ImGui::ErrorRecoveryTryToRecoverState(&snapshot);
        const char* w = e.what();
        return w && *w ? std::string(w) : std::string("błąd rysowania");
    } catch (...) {
        ImGui::ErrorRecoveryTryToRecoverState(&snapshot);
        return "nieznany błąd rysowania";
    }
}

}  // namespace kt::render
