#include "render/item_browser_panel.hpp"

#include <algorithm>
#include <charconv>

#include "catalog/item_details.hpp"
#include "render/inventory_view.hpp"
#include "render/mp_panel_model.hpp"
#include "catalog/item_catalog.hpp"
#include "render/ui_common.hpp"

namespace kt::render {
namespace {

using namespace kt::items;

std::string fmt_num(const std::optional<double>& v) {
    if (!v) return "–";
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof(buf), *v);
    return r.ec == std::errc() ? std::string(buf, r.ptr) : std::string("?");
}

// Adding is greyed out while it cannot work - a server that turned it off, a silent companion - not only
// while the service is missing; while the rules are still being read the request waits for them.
bool can_add(const GrantServiceView& v) { return grant_availability(v).state != Availability::Unavailable; }

ItemPreset* find_preset(Settings& s, const std::string& name) {
    for (auto& p : s.presets)
        if (p.name == name) return &p;
    return nullptr;
}

}  // namespace

void ItemBrowserPanel::draw(SettingsStore* settings, OperationHistory* history, std::uint64_t icon_texture,
                            const std::function<void()>& own_inventory) {
    icon_texture_ = icon_texture;
    icons_ = repo_.icons();
    // Outside a KCD:MP session the game can only create base-game classes, so hide the mod-only ones by
    // default (SPFIX-1). The Single Player grant service reports local == true; the "Źródło: mody" filter
    // still reveals them. In a KCD:MP session the server decides, so nothing is hidden.
    if (IItemGrantService* s = grant_.load()) model_.query().known_classes_only = s->view().local;
    model_.refresh();
    status_ = repo_.status();  // one locked copy per frame
    if (!ImGui::BeginTabBar("inventory_tabs")) return;
    if (ImGui::BeginTabItem("Przedmioty")) {
        draw_items(settings);
        ImGui::EndTabItem();
    }
    if (own_inventory && ImGui::BeginTabItem("Mój ekwipunek")) {
        own_inventory();
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Presety")) {
        draw_presets(settings);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Historia operacji")) {
        draw_history(history);
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}

void ItemBrowserPanel::draw_items(SettingsStore* settings) {
    const auto& data = model_.data();
    if (!data) {
        // A failed catalogue says so in one word; why is on the Status page and in the log (UI-1).
        if (status_.state == RepoState::Failed) ImGui::TextDisabled("Katalog przedmiotów: %s", kUnavailableLabel);
        else {
            ImGui::TextUnformatted("Wczytuję katalog przedmiotów…");
            if (!status_.message.empty()) ImGui::TextWrapped("%s", status_.message.c_str());
        }
        return;
    }
    draw_filters();
    IItemGrantService* svc = grant_.load();
    const GrantServiceView v = svc ? svc->view() : GrantServiceView{};
    const float bar = ImGui::GetFrameHeightWithSpacing() * 1.4f;
    ImGui::BeginChild("results", ImVec2(-470.0f, -bar), ImGuiChildFlags_Borders);
    if (as_list_) draw_list();
    else draw_grid();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("details", ImVec2(0, -bar), ImGuiChildFlags_Borders);
    draw_details(settings);
    ImGui::EndChild();
    draw_selection_bar(v);
}

void ItemBrowserPanel::draw_filters() {
    ItemQuery& q = model_.query();
    ImGui::SetNextItemWidth(-430);
    if (ImGui::InputTextWithHint("##search", "Szukaj: nazwa (PL/EN), nazwa wewnętrzna albo Item ID", search_, sizeof(search_)))
        q.text = search_;
    ImGui::SameLine();
    bool quest = !q.hide_quest;
    if (ImGui::Checkbox("Przedmioty z zadań", &quest)) q.hide_quest = !quest;
    ImGui::SameLine();
    if (ImGui::Button(as_list_ ? "Widok: lista" : "Widok: ikony")) as_list_ = !as_list_;
    ImGui::SameLine();
    if (ImGui::Button(more_filters_ ? "Mniej filtrów" : "Więcej filtrów")) more_filters_ = !more_filters_;

    // one click = only this group, Ctrl+click = add / remove it
    const auto group = [&q](const char* label, std::uint32_t bits, bool on) {
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::Button(label)) q.families = ImGui::GetIO().KeyCtrl && bits != kAllFamilies ? q.families ^ bits : bits;
        if (on) ImGui::PopStyleColor();
    };
    group("Wszystkie", kAllFamilies, q.families == kAllFamilies);
    for (int f = 0; f < static_cast<int>(ItemFamily::Count); ++f) {
        ImGui::SameLine();
        const std::uint32_t bit = family_bit(static_cast<ItemFamily>(f));
        group(label_pl(static_cast<ItemFamily>(f)), bit, q.families != kAllFamilies && (q.families & bit));
    }
    if (!more_filters_) return;

    ImGui::SetNextItemWidth(230);
    if (ImGui::BeginCombo("##category", q.category < 0 ? "Kategoria: wszystkie" : label_pl(static_cast<ItemCategory>(q.category)))) {
        if (ImGui::Selectable("Kategoria: wszystkie", q.category < 0)) q.category = -1;
        for (int c = 0; c < static_cast<int>(ItemCategory::Count); ++c)
            if (ImGui::Selectable(label_pl(static_cast<ItemCategory>(c)), q.category == c)) q.category = c;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(190);
    const char* sorts[] = {"Sortuj: nazwa", "Sortuj: kategoria", "Sortuj: cena malejąco", "Sortuj: cena rosnąco",
                           "Sortuj: waga malejąco"};
    if (ImGui::Combo("##sort", &sort_, sorts, 5)) q.sort = static_cast<ItemSort>(sort_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(170);
    const char* sources[] = {"Źródło: wszystkie", "Źródło: gra", "Źródło: mody"};
    if (ImGui::Combo("##source", &source_, sources, 3)) q.source = static_cast<ItemSourceFilter>(source_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110);
    const char* langs[] = {"English", "Polski"};
    if (ImGui::Combo("##lang", &language_, langs, 2)) q.language = language_ ? Language::Polish : Language::English;
    ImGui::Checkbox("Tylko przedmioty z zadań", &q.quest_only);
    ImGui::SameLine();
    ImGui::Checkbox("Tabele testowe twórców gry", &q.include_dev);
    ImGui::SameLine();
    ImGui::Checkbox("Narzędzia postaci niezależnych", &q.include_npc_tools);
    ImGui::TextDisabled("%s", status_.message.c_str());
    const auto& notes = model_.data()->notes;
    if (!notes.empty() && ImGui::TreeNode("notes", "Uwagi do danych (%zu)", notes.size())) {
        for (const auto& n : notes) ImGui::BulletText("%s", n.c_str());
        ImGui::TreePop();
    }
}

// The item's icon in the given rectangle; its first letters when the game data has none.
void ItemBrowserPanel::draw_icon(const ItemRecord& r, float x, float y, float size) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const std::string* id = r.attr("IconId");
    const auto uv = icons_ && icon_texture_ && id ? icons_->find(*id) : std::nullopt;
    if (uv) {
        d->AddImage(static_cast<ImTextureID>(icon_texture_), ImVec2(x, y), ImVec2(x + size, y + size), ImVec2(uv->u0, uv->v0),
                    ImVec2(uv->u1, uv->v1));
        return;
    }
    const ImVec4 clip(x + 2, y, x + size - 2, y + size);
    d->AddText(nullptr, 0.0f, ImVec2(x + 3, y + size / 2 - ImGui::GetFontSize() / 2), ImGui::GetColorU32(ImGuiCol_TextDisabled),
               r.display_name(model_.query().language).c_str(), nullptr, 0.0f, &clip);
}

void ItemBrowserPanel::draw_grid() {
    const auto& recs = model_.data()->db.records();
    const auto& hits = model_.results();
    const Language lang = model_.query().language;
    ImGui::TextDisabled("Wyniki: %zu   (Ctrl+klik zaznacza wiele)", hits.size());
    ImGui::BeginChild("grid");
    constexpr float kCell = 60, kGap = 6, kPad = 4;
    const int columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + kGap) / (kCell + kGap)));
    const int count = static_cast<int>(hits.size());
    const ItemRecord* sel = model_.selected_record();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(kGap, kGap));
    ImGuiListClipper clipper;
    clipper.Begin((count + columns - 1) / columns, kCell + kGap);
    while (clipper.Step())
        for (int i = clipper.DisplayStart * columns; i < std::min(clipper.DisplayEnd * columns, count); ++i) {
            const ItemRecord& r = recs[hits[static_cast<std::size_t>(i)]];
            if (i % columns) ImGui::SameLine();
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("cell", ImVec2(kCell, kCell))) {
                if (ImGui::GetIO().KeyCtrl) model_.toggle_checked(r.id);
                else model_.select(r.id);
            }
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            const bool hovered = ImGui::IsItemHovered();
            ImDrawList* d = ImGui::GetWindowDrawList();
            d->AddRectFilled(a, b, ImGui::GetColorU32(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), 6);
            draw_icon(r, a.x + kPad, a.y + kPad, kCell - 2 * kPad);
            if (sel == &r) d->AddRect(a, b, ImGui::GetColorU32(kAccent), 6, 0, 2);
            if (model_.is_checked(r.id)) {
                d->AddCircleFilled(ImVec2(b.x - 9, a.y + 9), 6, ImGui::GetColorU32(kGreen));
                d->AddCircle(ImVec2(b.x - 9, a.y + 9), 6, IM_COL32(0, 0, 0, 255));
            }
            if (hovered) ImGui::SetTooltip("%s", r.display_name(lang).c_str());
            ImGui::PopID();
        }
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

void ItemBrowserPanel::draw_list() {
    const auto& recs = model_.data()->db.records();
    const auto& hits = model_.results();
    const Language lang = model_.query().language;
    ImGui::Text("Wyniki: %zu", hits.size());
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                                  ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("items", 6, flags)) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 22);
    ImGui::TableSetupColumn("Nazwa", ImGuiTableColumnFlags_WidthStretch, 3.0f);
    ImGui::TableSetupColumn("Kategoria", ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn("Typ", ImGuiTableColumnFlags_WidthStretch, 1.3f);
    ImGui::TableSetupColumn("Cena", ImGuiTableColumnFlags_WidthFixed, 60);
    ImGui::TableSetupColumn("Źródło", ImGuiTableColumnFlags_WidthFixed, 60);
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
            if (ImGui::Selectable(r.display_name(lang).c_str(), sel == &r, ImGuiSelectableFlags_SpanAllColumns)) model_.select(r.id);
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(label_pl(r.category));
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(r.type_label.c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(r.price ? price_text(*r.price).c_str() : "–");
            ImGui::TableSetColumnIndex(5);
            if (r.from_mod) ImGui::TextColored(kBlue, "%s", r.overrides.empty() ? "mod" : "mod*");
            else ImGui::TextColored(kGrey, "%s", r.dev ? "test" : "gra");
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
}

void ItemBrowserPanel::draw_grant_status(const GrantServiceView& v) {
    IItemGrantService* svc = grant_.load();
    if (!svc) {
        ImGui::TextUnformatted("Uruchamianie…");
        return;
    }
    // Whether adding works: one word. Why not (the companion is silent, the server turned it off, ...) is on the
    // Status page and in the log (UI-1). What the player just did (error_, the result below) stays.
    const GrantAvailability can = grant_availability(v);
    if (can.state != Availability::Works) ImGui::TextDisabled("%s", availability_label(can.state));
    if (!error_.empty()) coloured_text(kOrange, error_);
    if (v.current.state != GrantState::Idle) coloured_text(grant_colour(v.current.state), describe_grant_result(v.current));
    if (v.batch.total > 1) ImGui::TextWrapped("%s", describe_batch(v.batch).c_str());
    if (v.busy && ImGui::SmallButton("Anuluj pozostałe")) svc->cancel_remaining();
}

void ItemBrowserPanel::draw_add(const ItemRecord& r, const GrantServiceView& v) {
    IItemGrantService* svc = grant_.load();
    ImGui::SetNextItemWidth(130);
    ImGui::InputInt("Ilość", &amount_, 1, 10);
    amount_ = std::clamp(amount_, 1, v.max_amount);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(170);
    const char* qualities[] = {"Jakość: domyślna", "Jakość: I", "Jakość: II", "Jakość: III", "Jakość: IV"};
    ImGui::Combo("##quality", &quality_, qualities, 5);
    ImGui::Checkbox("Stan przedmiotu", &set_health_);
    ImGui::SameLine();
    ImGui::BeginDisabled(!set_health_);
    ImGui::SetNextItemWidth(170);
    ImGui::SliderInt("##health", &health_, 1, 100, "%d%%");
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!svc || !can_add(v));
    ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.55f, 0.27f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.80f, 0.36f, 0.09f, 1.0f));
    if (ImGui::Button("ADD TO INVENTORY", ImVec2(-1, ImGui::GetFrameHeight() * 1.5f)) && svc)
        error_ = svc->submit(make_grant_request(r, grant_form(), model_.query().language));
    ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    add_x_ = (a.x + b.x) / 2;
    add_y_ = (a.y + b.y) / 2;
    draw_grant_status(v);
}

void ItemBrowserPanel::draw_details(SettingsStore* settings) {
    const ItemRecord* r = model_.selected_record();
    IItemGrantService* svc = grant_.load();
    const GrantServiceView v = svc ? svc->view() : GrantServiceView{};
    if (!r) {
        ImGui::TextDisabled("Wybierz przedmiot z listy po lewej.");
        draw_grant_status(v);
        return;
    }
    const Language lang = model_.query().language;
    constexpr float kIcon = 96;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + kIcon, at.y + kIcon), ImGui::GetColorU32(ImGuiCol_FrameBg), 6);
    draw_icon(*r, at.x + 4, at.y + 4, kIcon - 8);
    ImGui::Dummy(ImVec2(kIcon, kIcon));
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::TextWrapped("%s", r->display_name(lang).c_str());
    ImGui::TextDisabled("%s", r->internal_name.c_str());
    ImGui::TextDisabled("%s", label_pl(r->category));
    ImGui::Text("%s gr  |  %s kg", r->price ? price_text(*r->price).c_str() : "–", fmt_num(r->weight).c_str());
    ImGui::EndGroup();
    if (const std::string& text = r->description(lang); !text.empty()) ImGui::TextWrapped("%s", text.c_str());
    ImGui::Spacing();
    draw_add(*r, v);
    if (r->quest) coloured_text(kOrange, "Przedmiot z zadania: druga sztuka może zepsuć zadanie.");
    if (r->dev) coloured_text(kOrange, "Tabela testowa twórców: gra może nie znać tego przedmiotu.");

    if (settings) {
        const Settings cfg = settings->get();
        ImGui::BeginDisabled(cfg.presets.empty());
        ImGui::SetNextItemWidth(220);
        if (ImGui::BeginCombo("##addpreset", "Dodaj do presetu…")) {
            for (const auto& p : cfg.presets)
                if (ImGui::Selectable(p.name.c_str())) {
                    const PresetItem item = make_preset_item(*r, grant_form(), lang);
                    settings->update([&](Settings& s) {
                        if (ItemPreset* t = find_preset(s, p.name)) t->items.push_back(item);
                    });
                    copy_feedback_ = "dodano do presetu: " + p.name;
                }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
    }
    if (!copy_feedback_.empty()) ImGui::TextDisabled("%s", copy_feedback_.c_str());
    if (!ImGui::CollapsingHeader("Wszystkie dane przedmiotu")) return;
    if (ImGui::SmallButton("Kopiuj Item ID")) {
        ImGui::SetClipboardText(model_.copy_text(CopyKind::Id).c_str());
        copy_feedback_ = "skopiowano Item ID";
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Kopiuj XML")) {
        ImGui::SetClipboardText(model_.copy_text(CopyKind::Xml).c_str());
        copy_feedback_ = "skopiowano definicję XML";
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Kopiuj JSON")) {
        ImGui::SetClipboardText(model_.copy_text(CopyKind::Json).c_str());
        copy_feedback_ = "skopiowano JSON";
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Kopiuj parametry")) {
        ImGui::SetClipboardText(grant_parameters_text(make_grant_request(*r, grant_form(), lang)).c_str());
        copy_feedback_ = "skopiowano parametry dodawania";
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", describe_copy_kind(CopyMode::GrantParameters).c_str());
    if (ImGui::BeginTable("details", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthStretch, 2.2f);
        for (const DetailRow& row : build_item_details(*r, lang)) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(kGrey, "%s", row.label.c_str());
            ImGui::TableSetColumnIndex(1);
            if (row.known) ImGui::TextWrapped("%s", row.value.c_str());
            else coloured_text(kOrange, row.value);
        }
        ImGui::EndTable();
    }
    if (ImGui::TreeNode("attrs", "Wszystkie atrybuty (%zu)", r->attributes.size())) {
        for (const auto& a : r->attributes) ImGui::BulletText("%s = %s", a.name.c_str(), a.value.c_str());
        ImGui::TreePop();
    }
}

void ItemBrowserPanel::draw_selection_bar(const GrantServiceView& v) {
    IItemGrantService* svc = grant_.load();
    const std::size_t n = model_.checked_count();
    ImGui::AlignTextToFramePadding();
    ImGui::Text("Zaznaczone: %zu", n);
    ImGui::SameLine();
    ImGui::BeginDisabled(n == 0 || !svc || !can_add(v));
    if (ImGui::Button("Dodaj zaznaczone") && svc) {
        std::vector<std::string> missing;
        const auto batch = make_grant_batch(model_.data()->db, model_.checked_ids(), grant_form(), model_.query().language, missing);
        error_ = svc->submit_batch(batch);
        if (error_.empty() && !missing.empty())
            error_ = "pominięto " + std::to_string(missing.size()) + " – nie ma ich już w katalogu";
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!svc || !can_add(v) || !v.last_request);
    if (ImGui::Button("Powtórz ostatnie") && svc && v.last_request) error_ = svc->submit(*v.last_request);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Zaznacz wszystkie wyniki")) model_.check_all_results();
    ImGui::SameLine();
    if (ImGui::Button("Odznacz")) model_.clear_checked();
    ImGui::SameLine();
    ImGui::BeginDisabled(n == 0);
    if (ImGui::Button("Eksport JSON")) model_.export_checked(ExportFormat::Json);
    ImGui::SameLine();
    if (ImGui::Button("Eksport XML")) model_.export_checked(ExportFormat::Xml);
    ImGui::EndDisabled();
    if (!status_.export_message.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", status_.export_message.c_str());
    }
}

void ItemBrowserPanel::draw_presets(SettingsStore* settings) {
    if (!settings) {
        ImGui::TextUnformatted("Uruchamianie…");
        return;
    }
    IItemGrantService* svc = grant_.load();
    const GrantServiceView v = svc ? svc->view() : GrantServiceView{};
    const Settings cfg = settings->get();
    const ItemDatabase* db = model_.data() ? &model_.data()->db : nullptr;
    const Language lang = model_.query().language;

    ImGui::SetNextItemWidth(260);
    ImGui::InputTextWithHint("##presetname", "Nazwa nowego presetu", preset_name_, sizeof(preset_name_));
    ImGui::SameLine();
    const std::string name = preset_name_;
    bool taken = false;
    for (const auto& p : cfg.presets) taken = taken || p.name == name;
    ImGui::BeginDisabled(name.empty() || taken);
    char label[96];
    std::snprintf(label, sizeof(label), "Utwórz z zaznaczonych (%zu)###create", model_.checked_count());
    if (ImGui::Button(label)) {
        ItemPreset p;
        p.name = name;
        if (db)
            for (const auto& id : model_.checked_ids())
                if (const ItemRecord* r = db->find(id)) p.items.push_back(make_preset_item(*r, grant_form(), lang));
        settings->update([&p](Settings& s) { s.presets.push_back(p); });
        preset_ = name;
        preset_name_[0] = 0;
    }
    ImGui::EndDisabled();
    if (taken) {
        ImGui::SameLine();
        ImGui::TextColored(kOrange, "taka nazwa już istnieje");
    }

    ImGui::BeginChild("presetlist", ImVec2(260, 0), ImGuiChildFlags_Borders);
    if (cfg.presets.empty()) ImGui::TextWrapped("Brak presetów. Zaznacz przedmioty w zakładce „Przedmioty” i utwórz pierwszy.");
    for (const auto& p : cfg.presets)
        if (ImGui::Selectable((p.name + "  (" + std::to_string(p.items.size()) + ")###" + p.name).c_str(), preset_ == p.name))
            preset_ = p.name;
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("presetitems", ImVec2(0, 0), ImGuiChildFlags_Borders);
    const ItemPreset* cur = nullptr;
    for (const auto& p : cfg.presets)
        if (p.name == preset_) cur = &p;
    if (!cur) {
        ImGui::TextDisabled("Wybierz preset z listy po lewej.");
        ImGui::EndChild();
        return;
    }
    ImGui::BeginDisabled(!svc || !can_add(v) || cur->items.empty());
    if (ImGui::Button("ADD TO INVENTORY – cały preset") && svc) error_ = svc->submit_batch(make_preset_requests(db, *cur, lang));
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Usuń preset"))
        settings->update([this](Settings& s) { std::erase_if(s.presets, [this](const ItemPreset& p) { return p.name == preset_; }); });
    draw_grant_status(v);
    if (ImGui::BeginTable("presettable", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Nazwa", ImGuiTableColumnFlags_WidthStretch, 3.0f);
        ImGui::TableSetupColumn("Ilość", ImGuiTableColumnFlags_WidthFixed, 130);
        ImGui::TableSetupColumn("Jakość / stan", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 60);
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < cur->items.size(); ++i) {
            const PresetItem& it = cur->items[i];
            const auto change = [&](const std::function<void(std::vector<PresetItem>&)>& f) {
                settings->update([&](Settings& s) {
                    ItemPreset* p = find_preset(s, preset_);
                    if (p && i < p->items.size() && p->items[i] == it) f(p->items);
                });
            };
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const ItemRecord* r = db ? db->find(it.id) : nullptr;
            ImGui::TextUnformatted(r ? r->display_name(lang).c_str() : (it.name + " (nie ma w katalogu)").c_str());
            ImGui::TableSetColumnIndex(1);
            int amount = it.amount;
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputInt("##amount", &amount, 1, 10))
                change([&](std::vector<PresetItem>& items) { items[i].amount = std::max(1, amount); });
            ImGui::TableSetColumnIndex(2);
            ImGui::Text("%s / %s", it.quality ? std::to_string(*it.quality).c_str() : "domyślna",
                        it.health ? (std::to_string(*it.health) + "%").c_str() : "nowy");
            ImGui::TableSetColumnIndex(3);
            if (ImGui::SmallButton("Usuń"))
                change([&](std::vector<PresetItem>& items) { items.erase(items.begin() + static_cast<std::ptrdiff_t>(i)); });
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

void ItemBrowserPanel::draw_history(OperationHistory* history) {
    if (!history) {
        ImGui::TextUnformatted("Uruchamianie…");
        return;
    }
    const auto entries = history->entries();
    ImGui::Text("Operacje: %zu", entries.size());
    ImGui::SameLine();
    if (ImGui::SmallButton("Wyczyść historię")) history->clear();
    if (!ImGui::BeginTable("history", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp)) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Czas", ImGuiTableColumnFlags_WidthFixed, 160);
    ImGui::TableSetupColumn("Wynik", ImGuiTableColumnFlags_WidthFixed, 110);
    ImGui::TableSetupColumn("Operacja", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableHeadersRow();
    for (const auto& e : entries) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(e.time.c_str());
        ImGui::TableSetColumnIndex(1);
        if (e.result == HistoryResult::Ok) ImGui::TextColored(kGreen, "wykonano");
        else if (e.result == HistoryResult::Failed) ImGui::TextColored(kOrange, "nie wykonano");
        else ImGui::TextColored(kBlue, "bez pewności");
        ImGui::TableSetColumnIndex(2);
        ImGui::TextWrapped("%s", e.text.c_str());
    }
    ImGui::EndTable();
}

std::string ItemBrowserPanel::item_name(const std::string& id) const {
    const auto snap = repo_.snapshot();
    const ItemRecord* r = snap ? snap->db.find(id) : nullptr;
    return r ? r->display_name(Language::Polish) : std::string();
}

const std::vector<std::pair<std::string, std::string>>& ItemBrowserPanel::herbs() {
    const auto snap = repo_.snapshot();
    if (snap != herbs_from_) {
        herbs_from_ = snap;
        herbs_.clear();
        if (snap)
            for (const ItemRecord& r : snap->db.records())
                if (r.category == ItemCategory::Herb && !r.quest && !r.dev) herbs_.emplace_back(r.id, r.display_name(Language::Polish));
        std::sort(herbs_.begin(), herbs_.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    }
    return herbs_;
}

void ItemBrowserPanel::draw_own_inventory(const MultiplayerState& state, std::uint64_t icon_texture) {
    icon_texture_ = icon_texture;
    if (const Availability a = own_inventory_availability(state); a != Availability::Works) {
        // one word; the server's reason is on the Status page (UI-1)
        ImGui::TextDisabled("%s", a == Availability::Checking ? "Czekam na odpowiedź serwera…" : kUnavailableLabel);
        return;
    }
    ImGui::SetNextItemWidth(320);
    ImGui::InputTextWithHint("##own", "Szukaj w moim ekwipunku", own_filter_, sizeof(own_filter_));
    const auto snap = repo_.snapshot();
    const auto rows = build_inventory_view(*state.inventory, snap ? &snap->db : nullptr, Language::Polish, own_filter_);
    ImGui::SameLine();
    ImGui::TextDisabled("Pozycje: %zu z %zu", rows.size(), state.inventory->total);
    if (state.inventory->total > state.inventory->entries.size()) ImGui::TextDisabled("Serwer przysłał tylko część listy.");
    if (!ImGui::BeginTable("own_inventory", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp)) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 34);
    ImGui::TableSetupColumn("Nazwa", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Ilość", ImGuiTableColumnFlags_WidthFixed, 80);
    ImGui::TableSetupColumn("Stan", ImGuiTableColumnFlags_WidthFixed, 80);
    ImGui::TableSetupColumn("Jakość", ImGuiTableColumnFlags_WidthFixed, 80);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 90);
    ImGui::TableHeadersRow();
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows.size()), 34);
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const InventoryRow& r = rows[static_cast<std::size_t>(i)];
            ImGui::TableNextRow(0, 34);
            ImGui::TableSetColumnIndex(0);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            if (r.record) draw_icon(*r.record, at.x, at.y, 28);
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(r.name.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::Text("%d", r.entry.amount);
            ImGui::TableSetColumnIndex(3);
            if (r.entry.condition >= 0) ImGui::Text("%d%%", r.entry.condition);
            else ImGui::TextUnformatted("–");
            ImGui::TableSetColumnIndex(4);
            if (r.entry.quality > 0) ImGui::Text("%d", r.entry.quality);
            else ImGui::TextUnformatted("–");
            ImGui::TableSetColumnIndex(5);
            if (r.entry.worn) ImGui::TextColored(kGreen, "założone");
        }
    ImGui::EndTable();
}

GrantForm ItemBrowserPanel::grant_form() const {
    GrantForm f;
    f.amount = amount_;
    if (quality_ > 0) f.quality = quality_;
    if (set_health_) f.health = health_;
    return f;
}

}  // namespace kt::render
