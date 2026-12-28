#include "render/ui_widgets.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

#include "render/menu_model.hpp"
#include "render/status_label.hpp"
#include "render/ui_common.hpp"

namespace kt::render {
namespace {
float unit() { return ImGui::GetFontSize() / 17.0f; }  // 1 at the normal UI scale

struct Row {
    ImVec2 start;
    float width = 0, control = 0, text_bottom = 0;
};
Row g_row;  // rows do not nest

ImVec4 card_colour() {
    const ImVec4 w = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    const float d = w.x > 0.5f ? -0.05f : 0.035f;
    return ImVec4(w.x + d, w.y + d, w.z + d, 1);
}

// Right click on a row: key bind and favourite.
void row_menu(RowContext& c, const std::string& id) {
    ImGui::OpenPopupOnItemClick("row_menu", ImGuiPopupFlags_MouseButtonRight);
    if (!ImGui::BeginPopup("row_menu")) return;
    const int vk = c.options->key(id);
    ImGui::TextDisabled("%s", label_of(id).c_str());
    if (ImGui::MenuItem("Przypisz klawisz…")) *c.binding = id;
    if (ImGui::MenuItem("Usuń klawisz", vk ? key_name(vk).c_str() : nullptr, false, vk != 0)) c.options->set_key(id, 0);
    bool fav = c.options->favourite(id);
    if (ImGui::MenuItem("Ulubione", nullptr, fav)) c.options->set_favourite(id, !fav);
    ImGui::EndPopup();
}

// The row's title area reacts to the right mouse button as a whole.
void row_hit_area(RowContext& c, const std::string& id) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(g_row.start);
    ImGui::InvisibleButton("hit", ImVec2(std::max(1.0f, g_row.width - g_row.control), std::max(1.0f, g_row.text_bottom - g_row.start.y)),
                           ImGuiButtonFlags_MouseButtonRight);
    row_menu(c, id);
    ImGui::SetCursorScreenPos(at);
}

std::string title_with_key(RowContext& c, const std::string& id, const char* label) {
    std::string t = label;
    if (*c.binding == id) return t + "   [naciśnij klawisz, ESC anuluje]";
    if (const int vk = c.options->key(id)) t += "   [" + key_name(vk) + "]";
    if (c.options->favourite(id)) t += "   •";
    return t;
}

void colour_control(RowContext& c, const std::string& id) {
    const auto rgb = static_cast<unsigned>(c.options->get(id));
    float v[3] = {static_cast<float>((rgb >> 16) & 255) / 255, static_cast<float>((rgb >> 8) & 255) / 255, static_cast<float>(rgb & 255) / 255};
    if (!ImGui::ColorEdit3("##colour", v, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_NoTooltip)) return;
    const auto part = [](float f) { return static_cast<unsigned>(std::clamp(f, 0.0f, 1.0f) * 255 + 0.5f); };
    c.options->set(id, static_cast<double>((part(v[0]) << 16) | (part(v[1]) << 8) | part(v[2])));
}
}  // namespace

bool begin_card(const char* title, const char* status) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, card_colour());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * unit(), 10 * unit()));
    ImGui::BeginChild(title, ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGuiStorage* st = ImGui::GetStateStorage();
    const ImGuiID key = ImGui::GetID("open");
    bool open = st->GetBool(key, true);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetTextLineHeight() + 6 * unit();
    if (ImGui::InvisibleButton("header", ImVec2(std::max(1.0f, w), h))) st->SetBool(key, open = !open);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddText(ImVec2(at.x, at.y + 2 * unit()), ImGui::GetColorU32(ImGui::IsItemHovered() ? kAccent : ImGui::GetStyleColorVec4(ImGuiCol_Text)), title);
    const float r = 4 * unit(), cx = at.x + w - 2 * r, cy = at.y + h / 2;
    const ImU32 grey = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    if (open) d->AddTriangleFilled(ImVec2(cx - r, cy - r / 2), ImVec2(cx + r, cy - r / 2), ImVec2(cx, cy + r / 2), grey);
    else d->AddTriangleFilled(ImVec2(cx - r / 2, cy - r), ImVec2(cx + r / 2, cy), ImVec2(cx - r / 2, cy + r), grey);
    if (status && *status) {
        const ImVec2 s = ImGui::CalcTextSize(status);
        d->AddText(ImVec2(cx - 3 * r - s.x, at.y + 2 * unit()), ImGui::GetColorU32(kGreen), status);
    }
    if (open) ImGui::Separator();
    return open;
}
void end_card() {
    ImGui::EndChild();
    ImGui::Spacing();
}

bool begin_columns(const char* id) { return ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchSame); }
void next_column() { ImGui::TableNextColumn(); }

float unavailable_width() { return ImGui::CalcTextSize(kUnavailableLabel).x / unit() + 12; }
void unavailable_label() {
    ImGui::TextDisabled("%s", kUnavailableLabel);
    ImGui::SameLine(0, 12 * unit());
}
void unavailable_note() { ImGui::TextDisabled("%s", kUnavailableLabel); }

bool switch_control(const char* id, bool on, bool enabled) {
    const float h = 20 * unit(), w = 38 * unit(), r = h / 2;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    ImGui::EndDisabled();
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImVec4 bg = on ? kAccent : ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered);
    if (!enabled) bg.w *= 0.4f;
    d->AddRectFilled(at, ImVec2(at.x + w, at.y + h), ImGui::GetColorU32(bg), r);
    if (hovered) d->AddRect(at, ImVec2(at.x + w, at.y + h), ImGui::GetColorU32(kAccent), r);
    d->AddCircleFilled(ImVec2(on ? at.x + w - r : at.x + r, at.y + r), r - 3 * unit(), IM_COL32(255, 255, 255, enabled ? 255 : 110));
    return clicked;
}

void row_text(const char* title, const char* note, float control_width) {
    g_row.start = ImGui::GetCursorScreenPos();
    g_row.width = ImGui::GetContentRegionAvail().x;
    g_row.control = control_width * unit() + 10 * unit();
    const float wrap = ImGui::GetCursorPosX() + std::max(80.0f, g_row.width - g_row.control);
    ImGui::BeginGroup();
    ImGui::Dummy(ImVec2(0, 1));
    ImGui::PushTextWrapPos(wrap);
    ImGui::TextUnformatted(title);
    if (note && *note) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        small_text(note);
        ImGui::PopStyleColor();
    }
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    g_row.text_bottom = std::max(ImGui::GetItemRectMax().y, g_row.start.y + 24 * unit());
    const float y = g_row.start.y + std::max(0.0f, (g_row.text_bottom - g_row.start.y - 24 * unit()) / 2);
    ImGui::SetCursorScreenPos(ImVec2(g_row.start.x + g_row.width - control_width * unit(), y));
}
void row_end() {
    const float bottom = std::max(g_row.text_bottom, ImGui::GetItemRectMax().y) + 7 * unit();
    ImGui::SetCursorScreenPos(ImVec2(g_row.start.x, bottom));
    ImGui::Dummy(ImVec2(0, 0));
}

bool button_row(const char* title, const char* note, const char* button) {
    ImGui::PushID(title);
    const float w = std::max(110.0f, ImGui::CalcTextSize(button).x / unit() + 24);
    row_text(title, note, w);
    const bool clicked = ImGui::Button(button, ImVec2(w * unit(), 0));
    row_end();
    ImGui::PopID();
    return clicked;
}

void option_row(RowContext& c, const char* id) {
    const OptionDef* d = find_option(id);
    if (!d) return;
    if (d->kind == OptionKind::Key) return key_row(c, id);
    ImGui::PushID(id);
    const std::string title = title_with_key(c, id, d->label);
    const bool off = c.esp_unavailable && option_needs_esp(id);  // greyed out, with the short status in front
    const float extra = off ? unavailable_width() : 0.0f;
    switch (d->kind) {
        case OptionKind::Switch: {
            const std::string colour = std::string(id) + ".colour";
            const bool has_colour = find_option(colour) != nullptr;
            row_text(title.c_str(), d->note, (has_colour ? 78.0f : 38.0f) + extra);
            if (off) unavailable_label();
            ImGui::BeginDisabled(off);
            if (has_colour) {
                colour_control(c, colour);
                ImGui::SameLine(0, 12 * unit());
            }
            if (switch_control("switch", c.options->on(id), !off)) c.options->set(id, c.options->on(id) ? 0 : 1);
            ImGui::OpenPopupOnItemClick("row_menu", ImGuiPopupFlags_MouseButtonRight);
            ImGui::EndDisabled();
            row_hit_area(c, id);
            break;
        }
        case OptionKind::Number: {
            row_text(title.c_str(), d->note, 190 + extra);
            if (off) unavailable_label();
            float v = static_cast<float>(c.options->get(id));
            ImGui::BeginDisabled(off);
            ImGui::SetNextItemWidth(190 * unit());
            if (ImGui::SliderFloat("##value", &v, static_cast<float>(d->lo), static_cast<float>(d->hi), d->extra, ImGuiSliderFlags_AlwaysClamp))
                c.options->set(id, v);
            ImGui::EndDisabled();
            break;
        }
        case OptionKind::Colour:
            row_text(title.c_str(), d->note, 28 + extra);
            if (off) unavailable_label();
            ImGui::BeginDisabled(off);
            colour_control(c, id);
            ImGui::EndDisabled();
            break;
        case OptionKind::Choice: {
            std::vector<std::string> names;
            for (const char* p = d->extra; *p;) {
                const char* e = p;
                while (*e && *e != '|') ++e;
                names.emplace_back(p, e);
                p = *e ? e + 1 : e;
            }
            const float each = 74;
            row_text(title.c_str(), d->note, each * static_cast<float>(names.size()) + extra);
            if (off) unavailable_label();
            const int now = static_cast<int>(c.options->get(id));
            ImGui::BeginDisabled(off);
            for (int i = 0; i < static_cast<int>(names.size()); ++i) {
                if (i) ImGui::SameLine(0, 2);
                if (i == now) ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
                if (ImGui::Button(names[static_cast<std::size_t>(i)].c_str(), ImVec2(each * unit() - 2, 0))) c.options->set(id, i);
                if (i == now) ImGui::PopStyleColor();
            }
            ImGui::EndDisabled();
            break;
        }
        case OptionKind::Key: break;
    }
    row_end();
    ImGui::PopID();
}

void key_row(RowContext& c, const char* id) {
    const OptionDef* d = find_option(id);
    if (!d) return;
    ImGui::PushID(id);
    row_text(d->label, d->note, 120);
    const std::string text = *c.binding == id ? "naciśnij…" : key_name(static_cast<int>(c.options->get(id)));
    if (ImGui::Button((text + "##key").c_str(), ImVec2(120 * unit(), 0))) *c.binding = id;
    row_end();
    ImGui::PopID();
}

void toggle_row(RowContext& c, PlayerToggle t) {
    const ToggleInfo& info = toggle_info(t);
    if (!c.actions || (c.view.available && !c.view.supports(t))) return;
    const auto i = static_cast<std::size_t>(t);
    ImGui::PushID(info.id);
    const bool off = !c.view.available;  // greyed out, "niedostępne" in front; the reason is on the Status page
    row_text(title_with_key(c, info.id, info.label).c_str(), info.note, (info.has_value() ? 200.0f : 38.0f) + (off ? unavailable_width() : 0.0f));
    if (off) unavailable_label();
    ImGui::BeginDisabled(off);
    if (info.has_value()) {
        float v = static_cast<float>(c.view.value[i]);
        ImGui::SetNextItemWidth(150 * unit());
        if (ImGui::SliderFloat("##value", &v, static_cast<float>(info.lo), static_cast<float>(info.hi), info.format, ImGuiSliderFlags_AlwaysClamp))
            set_game_value(t, v, *c.options, *c.actions);
        ImGui::SameLine(0, 12 * unit());
    }
    if (switch_control("switch", c.view.on[i], c.view.available)) set_game_toggle(t, !c.view.on[i], *c.options, *c.actions);
    ImGui::OpenPopupOnItemClick("row_menu", ImGuiPopupFlags_MouseButtonRight);
    ImGui::EndDisabled();
    row_hit_area(c, info.id);
    row_end();
    // STATE-1: the measured state next to the switch - green "działa" only after a read confirmed the effect,
    // blue for Pending/Sent, the game's own reason in orange on Error. Not while the whole service is
    // unavailable - then the row already says "niedostępne" and the Status page has the reason.
    if (!off) {
        const FeatureState s = c.view.toggle_state[i];
        if (!c.view.toggle_note[i].empty()) coloured_text(feature_state_colour(s), c.view.toggle_note[i]);
        else if (const char* word = feature_state_label(s); *word) coloured_text(feature_state_colour(s), word);
    }
    ImGui::PopID();
}

void action_row(RowContext& c, ActionKind k, const char* note, const char* button) {
    if (!c.actions || (c.view.available && !c.view.supports(k))) return;
    const char* id = action_id(k);
    ImGui::PushID(id);
    const float w = std::max(110.0f, ImGui::CalcTextSize(button).x / unit() + 24);
    const bool off = !c.view.available;
    row_text(title_with_key(c, id, action_label(k)).c_str(), note, w + (off ? unavailable_width() : 0.0f));
    if (off) unavailable_label();
    ImGui::BeginDisabled(off);
    if (ImGui::Button(button, ImVec2(w * unit(), 0))) *c.error = c.actions->submit({k, 0, 0, 0, false, {}});
    ImGui::OpenPopupOnItemClick("row_menu", ImGuiPopupFlags_MouseButtonRight);
    ImGui::EndDisabled();
    row_hit_area(c, id);
    row_end();
    draw_note(c.view.note(k));
    ImGui::PopID();
}

void value_action_row(RowContext& c, ActionKind k, const char* note, const char* button) {
    if (!c.actions || (c.view.available && !c.view.supports(k))) return;
    const char* id = action_id(k);
    const std::string vkey = std::string(id) + "#";
    ImGui::PushID(id);
    const float bw = std::max(90.0f, ImGui::CalcTextSize(button).x / unit() + 20);
    const bool off = !c.view.available;
    row_text(title_with_key(c, id, action_label(k)).c_str(), note, 130 + bw + (off ? unavailable_width() : 0.0f));
    if (off) unavailable_label();
    ImGui::BeginDisabled(off);
    float v = static_cast<float>(c.options->get(vkey));
    if (v < 1) v = 8;  // never set: the default force
    ImGui::SetNextItemWidth(118 * unit());
    if (ImGui::SliderFloat("##force", &v, 1.0f, 40.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp)) c.options->set(vkey, v);
    ImGui::SameLine(0, 10 * unit());
    if (ImGui::Button(button, ImVec2(bw * unit(), 0))) {
        double force = c.options->get(vkey);
        if (force < 1) force = 8;
        *c.error = c.actions->submit({k, force, 0, 0, false, {}});
    }
    ImGui::OpenPopupOnItemClick("row_menu", ImGuiPopupFlags_MouseButtonRight);
    ImGui::EndDisabled();
    row_hit_area(c, id);
    row_end();
    draw_note(c.view.note(k));
    ImGui::PopID();
}

void bind_row(RowContext& c, const char* id, const char* title) {
    ImGui::PushID(id);
    ImGui::PushID("bind");
    row_text(title, "", 120);
    const std::string text = *c.binding == id ? "naciśnij…" : key_name(c.options->key(id));
    if (ImGui::Button((text + "##key").c_str(), ImVec2(120 * unit(), 0))) *c.binding = id;
    row_end();
    ImGui::PopID();
    ImGui::PopID();
}

bool can_show(const std::string& id) {
    PlayerToggle t;
    ActionKind k;
    return find_toggle(id, t) || find_action(id, k) || find_option(id);
}

void any_row(RowContext& c, const std::string& id) {
    PlayerToggle t;
    ActionKind k;
    if (find_toggle(id, t)) toggle_row(c, t);
    else if (find_action(id, k)) action_row(c, k, "", "Wykonaj");
    else option_row(c, id.c_str());
}

}  // namespace kt::render
