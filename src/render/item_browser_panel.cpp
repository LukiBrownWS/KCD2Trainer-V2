#include "render/item_browser_panel.hpp"

#include <imgui.h>

#include <algorithm>
#include <charconv>
#include <cstdio>

#include "items/item_details.hpp"
#include "items/item_grant_form.hpp"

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
        if (giver_open_ && model_.data()) draw_giver();  // a collapsed browser does not hide the giver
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
    if (giver_open_) draw_giver();  // its own window (Stage 5)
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
    // The direct path: pick, set the amount, click. The result line is what the game / server reported.
    IItemGrantService* svc = grant_.load();
    const GrantServiceView gv = svc ? svc->view() : GrantServiceView{};
    ImGui::SetNextItemWidth(110);
    ImGui::InputInt("##quick_amount", &grant_amount_);
    grant_amount_ = std::clamp(grant_amount_, 1, kGrantAbsoluteMaxAmount);
    ImGui::SameLine();
    ImGui::BeginDisabled(!svc || !gv.available || gv.busy);
    if (ImGui::Button("ADD TO INVENTORY") && svc) {
        GrantForm plain;  // amount only: quality and condition set in the Item Giver never apply unseen
        plain.amount = grant_amount_;
        grant_error_ = svc->submit(make_grant_request(*r, plain, lang));
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("More options...")) giver_open_ = true;
    if (!svc || !gv.available)
        ImGui::TextWrapped("Unavailable: %s", svc ? gv.unavailable_reason.c_str() : "starting up");
    else if (!grant_error_.empty()) ImGui::TextColored(kOrange, "%s", grant_error_.c_str());
    if (gv.current.state != GrantState::Idle) {
        ImGui::TextWrapped("%s", describe_grant_result(gv.current).c_str());
        if (gv.local && gv.busy && ImGui::SmallButton("Cancel##quick")) svc->cancel_remaining();
    }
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

void ItemBrowserPanel::draw_giver() {
    ImGui::SetNextWindowPos(ImVec2(1180, 80), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(520, 640), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("KCD2Trainer-V2 - Item Giver", &giver_open_)) {
        ImGui::End();
        return;
    }
    const ItemRecord* sel = model_.selected_record();
    const Language lang = model_.query().language;
    IItemGrantService* svc = grant_.load();

    // ---- the selected item (local data; nothing here comes from the server) ----
    ImGui::SeparatorText("Item");
    if (!sel) {
        ImGui::TextDisabled("Pick an item in the Item Browser.");
    } else if (ImGui::BeginTable("giver_item", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthStretch, 2.4f);
        auto row = [](const char* k, const std::string& v, bool known = true) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(kGrey, "%s", k);
            ImGui::TableSetColumnIndex(1);
            if (known) ImGui::TextWrapped("%s", v.c_str());
            else ImGui::TextColored(kOrange, "%s", v.c_str());
        };
        row("Icon", "(item icons are not shown in this build)", false);
        row("Name (PL)", sel->name_pl.empty() ? "(not in the localization data)" : sel->name_pl, !sel->name_pl.empty());
        row("Name (EN)", sel->name_en.empty() ? "(not in the localization data)" : sel->name_en, !sel->name_en.empty());
        row("Internal name", sel->internal_name.empty() ? "(not in the item data)" : sel->internal_name,
            !sel->internal_name.empty());
        row("ID", sel->id);
        row("GUID", is_class_guid(sel->id) ? "yes - this ID is the item's class GUID"
                                           : "no - this ID is not a GUID; it will be refused",
            is_class_guid(sel->id));
        row("Category", std::string(to_string(sel->category)) + (sel->type_label.empty() ? "" : " / " + sel->type_label));
        row("Source", sel->from_mod ? "mod (" + sel->origin + ")" : (sel->dev ? "game (developer/test table)" : "game"));
        row("Unit weight", sel->weight ? fmt_num(sel->weight) : std::string("(not in the item data)"), sel->weight.has_value());
        ImGui::EndTable();
    }

    // ---- copy: four different meanings, said plainly ----
    if (sel) {
        if (ImGui::SmallButton("Copy definition")) {
            ImGui::SetClipboardText(model_.copy_text(CopyKind::Xml).c_str());
            giver_feedback_ = "definition copied (text, not an item)";
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", describe_copy_kind(CopyMode::Definition).c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy grant parameters")) {
            ImGui::SetClipboardText(grant_parameters_text(make_grant_request(*sel, grant_form(), lang)).c_str());
            giver_feedback_ = "grant parameters copied (class, amount, quality, condition)";
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", describe_copy_kind(CopyMode::GrantParameters).c_str());
        if (!giver_feedback_.empty()) ImGui::TextDisabled("%s", giver_feedback_.c_str());
        ImGui::TextDisabled("%s", describe_copy_kind(CopyMode::FullInstance).c_str());
    }

    // ---- server side ----
    ImGui::SeparatorText("Add to inventory");
    if (!svc) {
        ImGui::TextWrapped("Starting up...");
        ImGui::End();
        return;
    }
    const GrantServiceView v = svc->view();
    if (!v.available) {
        ImGui::TextColored(kOrange, "Unavailable");
        ImGui::TextWrapped("%s", v.unavailable_reason.c_str());
        ImGui::End();
        return;
    }
    if (v.local) {
        ImGui::TextDisabled("Single Player: the game adds the item to your character.");
    } else if (!v.caps.known) {
        ImGui::TextColored(kOrange, "Server rules unknown");
        ImGui::TextWrapped("%s", v.caps_error.empty() ? "asking the server..." : v.caps_error.c_str());
        if (v.caps_error.find("/kt_link") != std::string::npos)
            ImGui::TextWrapped("Link command: /kt_link %s", v.link_code.c_str());
    } else if (!v.caps.enabled) {
        ImGui::TextColored(kOrange, "Refused by the server");
        ImGui::TextWrapped("%s [%s]", v.caps.message.c_str(), v.caps.code.c_str());
    } else {
        ImGui::TextDisabled("Server allows: %s, up to %d per request%s%s", v.caps.who == "everyone" ? "every player" : "admins",
                            v.caps.max_amount, v.caps.quality ? ", quality" : "", v.caps.health ? ", condition" : "");
    }
    if (!v.local && ImGui::SmallButton("Refresh server rules")) svc->refresh_capabilities();

    // parameters
    const int max_amount = v.caps.known && v.caps.max_amount > 0 ? v.caps.max_amount : kGrantAbsoluteMaxAmount;
    ImGui::SetNextItemWidth(120);
    ImGui::InputInt("Amount", &grant_amount_);
    if (grant_amount_ < 1) grant_amount_ = 1;
    if (grant_amount_ > max_amount) grant_amount_ = max_amount;
    quality_ok_ = !v.caps.known || v.caps.quality;
    health_ok_ = !v.caps.known || v.caps.health;
    ImGui::BeginDisabled(!quality_ok_);
    ImGui::SetNextItemWidth(170);
    const char* qualities[] = {"Quality: item's own", "Quality: I", "Quality: II", "Quality: III", "Quality: IV"};
    ImGui::Combo("##grant_quality", &grant_quality_, qualities, 5);
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!health_ok_);
    ImGui::Checkbox("Health / condition", &grant_set_health_);
    ImGui::SameLine();
    ImGui::BeginDisabled(!grant_set_health_);
    ImGui::SetNextItemWidth(140);
    ImGui::SliderInt("##grant_health", &grant_health_, v.local ? 1 : 0, 100, "%d%%");
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (sel && sel->quest)
        ImGui::TextColored(kOrange, "%s", v.local ? "Quest item: not added in Single Player (a second copy can break its quest)."
                                                  : "Quest item: adding it may confuse the quest that tracks it.");
    if (sel && sel->dev) ImGui::TextColored(kOrange, "Developer/test table item: the game may not know it.");

    const bool blocked = v.busy || (v.caps.known && !v.caps.enabled);
    const std::size_t checked = model_.checked_count();
    ImGui::BeginDisabled(blocked || !sel);
    if (ImGui::Button("Add to Inventory") && sel) {
        grant_pending_ = make_grant_request(*sel, grant_form(), lang);
        grant_error_ = validate_grant_request(grant_pending_, v.caps);
        if (grant_error_.empty()) ImGui::OpenPopup("Confirm: add to inventory");
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(blocked || checked == 0);
    char multi[64];
    std::snprintf(multi, sizeof(multi), "Add Multiple (%zu checked)", checked);
    if (ImGui::Button(multi) && model_.data()) {
        std::vector<std::string> missing;
        grant_batch_ = make_grant_batch(model_.data()->db, model_.checked_ids(), grant_form(), lang, missing);
        grant_error_ = missing.empty() ? std::string() : std::to_string(missing.size()) + " checked id(s) no longer exist - skipped";
        if (!grant_batch_.empty()) ImGui::OpenPopup("Confirm: add multiple");
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(blocked || !v.last_request);
    if (ImGui::Button("Repeat Last Grant") && v.last_request) {
        grant_pending_ = *v.last_request;
        grant_error_ = validate_grant_request(grant_pending_, v.caps);
        if (grant_error_.empty()) ImGui::OpenPopup("Confirm: repeat last grant");
    }
    ImGui::EndDisabled();
    if (!grant_error_.empty()) ImGui::TextColored(kOrange, "%s", grant_error_.c_str());

    if (ImGui::BeginPopupModal("Confirm: add to inventory", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(grant_confirmation_text(grant_pending_, v.character, v.local).c_str());
        if (ImGui::Button("Add")) {
            grant_error_ = svc->submit(grant_pending_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Confirm: repeat last grant", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("This is a NEW grant: the item(s) are added AGAIN.");
        ImGui::TextUnformatted(grant_confirmation_text(grant_pending_, v.character, v.local).c_str());
        if (ImGui::Button("Add again")) {
            grant_error_ = svc->submit(grant_pending_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Confirm: add multiple", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        // what is shown is what will be sent: the stored requests, not the live form
        const ItemGrantRequest& first = grant_batch_.front();
        ImGui::Text("Add %zu different item(s) one after another, each %dx%s%s?", grant_batch_.size(), first.amount,
                    first.quality ? ", chosen quality" : "", first.health ? ", chosen condition" : "");
        std::size_t quest = 0, dev = 0;
        if (model_.data())
            for (const auto& q : grant_batch_)
                if (const ItemRecord* rec = model_.data()->db.find(q.item_id)) {
                    quest += rec->quest ? 1 : 0;
                    dev += rec->dev ? 1 : 0;
                }
        if (quest) ImGui::TextColored(kOrange, "%zu quest item(s): they can break their quests (refused in Single Player).", quest);
        if (dev) ImGui::TextColored(kOrange, "%zu developer/test item(s): the game may not know them.", dev);
        if (!v.local) ImGui::TextDisabled("The server's per-minute limit applies; the batch waits for it. It can be cancelled.");
        const std::size_t shown = std::min<std::size_t>(grant_batch_.size(), 12);
        for (std::size_t i = 0; i < shown; ++i) ImGui::BulletText("%s", grant_batch_[i].item_name.c_str());
        if (grant_batch_.size() > shown) ImGui::TextDisabled("... and %zu more", grant_batch_.size() - shown);
        if (ImGui::Button("Add all")) {
            grant_error_ = svc->submit_batch(grant_batch_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // ---- results: only what the server reported ----
    ImGui::SeparatorText("Result");
    const GrantResult& g = v.current;
    if (g.state == GrantState::Idle) {
        ImGui::TextDisabled("No grant yet in this session.");
    } else {
        const ImVec4 colour = (g.state == GrantState::Granted) ? ImVec4(0.4f, 1.0f, 0.4f, 1.0f)
                              : (g.state == GrantState::Refused || g.state == GrantState::GrantedUnconfirmed ||
                                 g.state == GrantState::NotDelivered)
                                  ? kOrange
                              : (g.state == GrantState::Unknown) ? ImVec4(1.0f, 0.35f, 0.35f, 1.0f)
                                                                 : ImVec4(0.8f, 0.8f, 0.8f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        ImGui::TextWrapped("%s", describe_grant_result(g).c_str());
        ImGui::PopStyleColor();
        if (g.code == "not_linked" || g.code == "link_expired")
            ImGui::TextWrapped("Link command: /kt_link %s", v.link_code.c_str());
    }
    if (v.batch.total > 1) {
        ImGui::TextWrapped("%s", describe_batch(v.batch).c_str());
        if (v.busy && ImGui::SmallButton("Cancel remaining")) svc->cancel_remaining();
    }
    if (!v.history.empty() && ImGui::TreeNode("grant_history", "Recent grants (%zu)", v.history.size())) {
        for (const auto& h : v.history) ImGui::BulletText("%s", describe_grant_result(h).c_str());
        ImGui::TreePop();
    }
    ImGui::End();
}

items::GrantForm ItemBrowserPanel::grant_form() const {
    GrantForm f;
    f.amount = grant_amount_;
    if (quality_ok_ && grant_quality_ > 0) f.quality = grant_quality_;
    if (health_ok_ && grant_set_health_) f.health = grant_health_;
    return f;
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
