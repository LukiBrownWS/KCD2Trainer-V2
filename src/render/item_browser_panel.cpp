#include "render/item_browser_panel.hpp"

#include <imgui.h>

#include <charconv>
#include <cstdio>

#include "items/item_details.hpp"

namespace kt::render {
namespace {

using namespace kt::items;

const ImVec4 kOrange(1.0f, 0.65f, 0.0f, 1.0f);
const ImVec4 kGrey(0.6f, 0.6f, 0.6f, 1.0f);

std::string fmt_num(const std::optional<double>& v) {
    if (!v) return "-";
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof(buf), *v);
    return r.ec == std::errc() ? std::string(buf, r.ptr) : std::string("?");
}

}  // namespace

void ItemBrowserPanel::draw() {
    ImGui::SetNextWindowPos(ImVec2(80, 80), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(1080, 660), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("KCD2Trainer-V2 - Item Browser")) {
        ImGui::End();
        return;
    }
    model_.refresh();
    status_ = repo_.status();  // one locked copy per frame
    const RepoStatus& st = status_;
    const auto& data = model_.data();
    if (!data) {
        if (st.state == RepoState::Failed) {
            ImGui::TextColored(kOrange, "Unavailable");
            ImGui::TextWrapped("%s", st.message.c_str());
        } else {
            ImGui::TextUnformatted(st.state == RepoState::Loading ? "Loading item data..." : "Item data not loaded yet");
            if (!st.message.empty()) ImGui::TextDisabled("%s", st.message.c_str());
        }
        ImGui::End();
        return;
    }
    ImGui::TextUnformatted(st.message.c_str());
    if (!data->notes.empty() && ImGui::TreeNode("notes", "Data notes (%zu)", data->notes.size())) {
        for (const auto& n : data->notes) ImGui::BulletText("%s", n.c_str());
        ImGui::TreePop();
    }
    draw_filters();
    ImGui::Separator();
    const float details_w = 420.0f;
    ImGui::BeginChild("results", ImVec2(-details_w, -ImGui::GetFrameHeightWithSpacing() * 1.6f), ImGuiChildFlags_Borders);
    draw_results();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("details", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 1.6f), ImGuiChildFlags_Borders);
    draw_details();
    ImGui::EndChild();
    draw_export_bar();
    ImGui::End();
}

void ItemBrowserPanel::draw_filters() {
    ItemQuery& q = model_.query();
    ImGui::SetNextItemWidth(320);
    if (ImGui::InputTextWithHint("##search", "Search: name (EN/PL), internal name or ID", search_, sizeof(search_)))
        q.text = search_;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110);
    const char* langs[] = {"English", "Polski"};
    if (ImGui::Combo("##lang", &language_, langs, 2)) q.language = language_ ? Language::Polish : Language::English;
    q.language = language_ ? Language::Polish : Language::English;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(170);
    const char* sorts[] = {"Sort: name", "Sort: category", "Sort: price (high)", "Sort: price (low)", "Sort: weight (high)"};
    if (ImGui::Combo("##sort", &sort_, sorts, 5)) q.sort = static_cast<ItemSort>(sort_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(190);
    const char* sources[] = {"Source: all", "Source: base game", "Source: KCD:MP server mods"};
    if (ImGui::Combo("##source", &source_, sources, 3)) q.source = static_cast<ItemSourceFilter>(source_);

    for (int f = 0; f < static_cast<int>(ItemFamily::Count); ++f) {
        if (f) ImGui::SameLine();
        bool on = (q.families & family_bit(static_cast<ItemFamily>(f))) != 0;
        if (ImGui::Checkbox(to_string(static_cast<ItemFamily>(f)), &on)) q.families ^= family_bit(static_cast<ItemFamily>(f));
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("All")) q.families = kAllFamilies;
    ImGui::SameLine();
    if (ImGui::SmallButton("None")) q.families = 0;
    ImGui::Checkbox("Quest items only", &q.quest_only);
    ImGui::SameLine();
    ImGui::Checkbox("Include developer/test tables", &q.include_dev);
    ImGui::SameLine();
    ImGui::Checkbox("Include NPC tools", &q.include_npc_tools);
}

void ItemBrowserPanel::draw_results() {
    const auto& data = model_.data();
    const auto& recs = data->db.records();
    const auto& hits = model_.results();
    const Language lang = model_.query().language;
    ImGui::Text("%zu result(s)", hits.size());
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                                  ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("items", 6, flags)) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 22);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 3.0f);
    ImGui::TableSetupColumn("Category", ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthStretch, 1.3f);
    ImGui::TableSetupColumn("Price", ImGuiTableColumnFlags_WidthFixed, 60);
    ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, 70);
    ImGui::TableHeadersRow();
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(hits.size()));
    const ItemRecord* sel = model_.selected_record();
    while (clipper.Step()) {
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
            const ItemRecord& r = recs[hits[static_cast<std::size_t>(row)]];
            ImGui::TableNextRow();
            ImGui::PushID(row);
            ImGui::TableSetColumnIndex(0);
            bool checked = model_.is_checked(r.id);
            if (ImGui::Checkbox("##chk", &checked)) model_.toggle_checked(r.id);
            ImGui::TableSetColumnIndex(1);
            if (ImGui::Selectable(r.display_name(lang).c_str(), sel == &r, ImGuiSelectableFlags_SpanAllColumns))
                model_.select(r.id);
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(to_string(r.category));
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(r.type_label.c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(fmt_num(r.price).c_str());
            ImGui::TableSetColumnIndex(5);
            if (r.from_mod) ImGui::TextColored(ImVec4(0.6f, 0.9f, 1.0f, 1.0f), "%s", r.overrides.empty() ? "mod" : "mod*");
            else ImGui::TextColored(kGrey, "%s", r.dev ? "dev" : "game");
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
}

void ItemBrowserPanel::draw_details() {
    const ItemRecord* r = model_.selected_record();
    if (!r) {
        ImGui::TextDisabled("Pick an item on the left.");
        return;
    }
    const Language lang = model_.query().language;
    if (ImGui::Button("Copy ID")) {
        ImGui::SetClipboardText(model_.copy_text(CopyKind::Id).c_str());
        copy_feedback_ = "ID copied";
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy definition (XML)")) {
        ImGui::SetClipboardText(model_.copy_text(CopyKind::Xml).c_str());
        copy_feedback_ = "XML definition copied";
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy JSON")) {
        ImGui::SetClipboardText(model_.copy_text(CopyKind::Json).c_str());
        copy_feedback_ = "JSON copied";
    }
    if (!copy_feedback_.empty()) ImGui::TextDisabled("%s", copy_feedback_.c_str());
    ImGui::Separator();
    if (ImGui::BeginTable("details", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthStretch, 2.2f);
        for (const DetailRow& row : build_item_details(*r, lang)) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(kGrey, "%s", row.label.c_str());
            ImGui::TableSetColumnIndex(1);
            if (row.known) ImGui::TextWrapped("%s", row.value.c_str());
            else ImGui::TextColored(kOrange, "%s", row.value.c_str());
        }
        ImGui::EndTable();
    }
    if (ImGui::TreeNode("attrs", "All attributes (%zu)", r->attributes.size())) {
        for (const auto& a : r->attributes) ImGui::BulletText("%s = %s", a.name.c_str(), a.value.c_str());
        ImGui::TreePop();
    }
}

void ItemBrowserPanel::draw_export_bar() {
    const std::size_t n = model_.checked_count();
    ImGui::Text("Selected for export: %zu", n);
    ImGui::SameLine();
    if (ImGui::SmallButton("Select all results")) model_.check_all_results();
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear selection")) model_.clear_checked();
    ImGui::SameLine();
    ImGui::BeginDisabled(n == 0);
    if (ImGui::SmallButton("Export JSON")) model_.export_checked(ExportFormat::Json);
    ImGui::SameLine();
    if (ImGui::SmallButton("Export XML")) model_.export_checked(ExportFormat::Xml);
    ImGui::EndDisabled();
    const std::string& msg = status_.export_message;
    if (!msg.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", msg.c_str());
    }
}

}  // namespace kt::render
