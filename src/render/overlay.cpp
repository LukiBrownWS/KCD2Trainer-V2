#include "render/overlay.hpp"

#include <imgui.h>

#include <algorithm>

#include "render/ui_common.hpp"

namespace kt::render {
namespace {
ImU32 rgb(std::uint32_t c, int alpha = 255) {
    return IM_COL32((c >> 16) & 255, (c >> 8) & 255, c & 255, alpha);
}
void shadowed(ImDrawList* d, ImVec2 at, ImU32 colour, const std::string& text) {
    d->AddText(ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 200), text.c_str());
    d->AddText(at, colour, text.c_str());
}
}  // namespace

void draw_esp_status(const std::string& text) {
    if (text.empty()) return;
    shadowed(ImGui::GetBackgroundDrawList(), ImVec2(12, 12), IM_COL32(242, 242, 242, 230), text);
}

std::size_t draw_esp(const EspFrame& frame, const LiveOptions& o,
                     const std::function<std::string(const std::string&)>& item_name) {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    const auto f = [](double v) { return static_cast<float>(v); };
    const std::vector<EspMark> marks = build_esp_marks(frame, o, screen.x, screen.y, item_name);
    for (const EspMark& m : marks) {
        const ImU32 c = rgb(m.colour, m.dim ? 90 : 255);
        if (m.has_box) {
            d->AddRect(ImVec2(f(m.x0) - 1, f(m.y0) - 1), ImVec2(f(m.x1) + 1, f(m.y1) + 1), IM_COL32(0, 0, 0, m.dim ? 60 : 160));
            d->AddRect(ImVec2(f(m.x0), f(m.y0)), ImVec2(f(m.x1), f(m.y1)), c);
        } else if (m.y0 == m.y1) {
            d->AddCircleFilled(ImVec2(f(m.x), f(m.y)), 3, c);
        }
        if (m.snapline) d->AddLine(ImVec2(screen.x / 2, screen.y), ImVec2(f(m.x), f(m.y)), c);
        const ImVec2 a = ImGui::CalcTextSize(m.text.c_str()), b = ImGui::CalcTextSize(m.warning.c_str());
        const float gap = m.warning.empty() || m.text.empty() ? 0.0f : 8.0f;
        const ImVec2 at(f(m.x) - (a.x + gap + b.x) / 2, f(m.y) + 4);
        if (!m.text.empty()) shadowed(d, at, c, m.text);
        if (!m.warning.empty()) shadowed(d, ImVec2(at.x + a.x + gap, at.y), IM_COL32(255, 60, 60, 255), m.warning);
    }
    return marks.size();
}

CrosshairGeometry crosshair_geometry(const LiveOptions& o, double width, double height) {
    CrosshairGeometry g;
    g.visible = o.on("cross.enabled");
    g.cx = width / 2 + o.get("cross.offset_x");
    g.cy = height / 2 + o.get("cross.offset_y");
    g.size = o.get("cross.size");
    g.thickness = o.get("cross.thickness");
    g.style = static_cast<int>(o.get("cross.style"));
    g.colour = static_cast<std::uint32_t>(o.get("cross.colour"));
    return g;
}

void draw_crosshair(const LiveOptions& o) {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const CrosshairGeometry g = crosshair_geometry(o, screen.x, screen.y);
    if (!g.visible) return;
    const auto f = [](double v) { return static_cast<float>(v); };
    const ImVec2 c(f(g.cx), f(g.cy));
    const float r = f(g.size);
    const float t = f(g.thickness);
    const ImU32 colour = rgb(g.colour);
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    switch (g.style) {
        case 0:
            d->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r + 1, c.y), colour, t);
            d->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r + 1), colour, t);
            break;
        case 1: d->AddCircleFilled(c, std::max(1.0f, r / 3), colour); break;
        default: d->AddCircle(c, r, colour, 0, t); break;
    }
}

void draw_quick_bar(const LiveOptions& o, const GameActionsView& v) {
    const auto ids = quick_bar(o);
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(screen.x / 2, screen.y - 60), ImGuiCond_Always, ImVec2(0.5f, 1));
    ImGui::Begin("##quickbar", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    if (ids.empty()) ImGui::TextUnformatted("Szybki pasek jest pusty – dodaj przełączniki do ulubionych (prawy przycisk myszy w menu)");
    for (std::size_t i = 0; i < ids.size(); ++i)
        ImGui::TextColored(feature_state_colour(quick_bar_state(ids[i], o, v)), "%d  %s", static_cast<int>((i + 1) % 10),
                           label_of(ids[i]).c_str());
    ImGui::End();
}

}  // namespace kt::render
