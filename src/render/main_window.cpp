#include "render/main_window.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <vector>

#include "catalog/item_search.hpp"
#include "core/guard.hpp"
#include "core/log.hpp"
#include "render/diagnostics_model.hpp"
#include "render/draw_guard.hpp"
#include "render/item_browser_panel.hpp"
#include "render/menu_model.hpp"
#include "render/mp_panel.hpp"
#include "render/mp_panel_model.hpp"
#include "render/overlay.hpp"
#include "render/player_state_panel.hpp"
#include "render/proof_of_life.hpp"
#include "render/ui_common.hpp"
#include "render/ui_widgets.hpp"

namespace kt::render {
namespace {
const char* status_label(FeatureStatus s) {
    switch (s) {
        case FeatureStatus::Implemented: return "zaimplementowana";
        case FeatureStatus::Tested: return "przetestowana (testy)";
        case FeatureStatus::RealGameVerified: return "potwierdzona w grze";
        case FeatureStatus::Unavailable: return "niedostępna";
        case FeatureStatus::NotImplemented: return "niezaimplementowana";
    }
    return "?";
}
bool is_colour(const std::string& id) {
    const OptionDef* d = find_option(id);
    return d && d->kind == OptionKind::Colour && id != "esp.enemy.colour" && id != "cross.colour";  // the rest sit next to a switch
}
int rows_of(const Page& p) {
    return static_cast<int>(std::count_if(p.ids.begin(), p.ids.end(), [](const std::string& id) { return !is_colour(id); }));
}

void reset_page(const Page& p, RowContext& c) {
    c.options->reset(p.ids);
    for (const std::string& id : p.ids) {
        PlayerToggle t;
        if (!find_toggle(id, t) || !c.actions) continue;
        set_game_toggle(t, false, *c.options, *c.actions);
        if (toggle_info(t).has_value()) set_game_value(t, toggle_info(t).preset, *c.options, *c.actions);
    }
}

bool game_in_front() {
    DWORD pid = 0;
    const HWND w = GetForegroundWindow();
    return w && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId();
}

void card(RowContext& c, const char* title, const std::vector<std::string>& ids, const char* status = nullptr) {
    if (begin_card(title, status))
        for (const std::string& id : ids) any_row(c, id);
    end_card();
}
// Draws the card (page, title) from the shared menu_cards() table - the ids live there, not in a literal
// here, so a card id is checked by the UI-2 test (an unknown id is a test failure, not a silent empty card).
void page_card(RowContext& c, const char* page, const char* title) { card(c, title, card_ids(page, title)); }

// INDEP-3: the ESP provider's unavailable_reason() is a provider call like any other and may throw. It is
// read in several places off the menu path (menu_inputs below, feeding page_availability and the Status
// diagnostics); a throw here must never escape to DrawLatch and switch the whole overlay off. The
// frame-level ESP boundary (MainWindow::frame) is what reports and deduplicates the ESP's errors, so here
// the call is only swallowed and the reason falls back to "" (ready) for this frame.
std::string esp_reason_safe(IEspSource* esp) {
    std::string reason;
    if (esp) {
        // Swallowed on purpose (no logging): the same provider throwing is reported and deduplicated once
        // by the frame-level ESP boundary, so logging here too would flood trainer.log with duplicates.
        try {
            reason = esp->unavailable_reason();
        } catch (...) {
        }
    }
    return reason;
}

// What page_availability() needs to know about the providers - for a page and for search hits alike.
MenuInputs menu_inputs(const UiServices& s, const RowContext& c) {
    MenuInputs in;
    in.multiplayer = s.multiplayer != nullptr;
    in.actions = s.actions ? &c.view : nullptr;
    in.esp_provider = s.esp != nullptr;
    in.esp_reason = esp_reason_safe(s.esp);
    in.items = s.items != nullptr;
    if (s.items) in.catalog = s.items->repo_status();
    return in;
}
}  // namespace

void apply_theme(bool light) {
    if (light) ImGui::StyleColorsLight();
    else ImGui::StyleColorsDark();
    kOrange = light ? ImVec4(0.75f, 0.38f, 0.0f, 1) : ImVec4(1.0f, 0.65f, 0.0f, 1);
    kGrey = light ? ImVec4(0.42f, 0.42f, 0.42f, 1) : ImVec4(0.6f, 0.6f, 0.6f, 1);
    kGreen = light ? ImVec4(0.05f, 0.50f, 0.10f, 1) : ImVec4(0.4f, 1.0f, 0.4f, 1);
    kRed = light ? ImVec4(0.80f, 0.10f, 0.10f, 1) : ImVec4(1.0f, 0.35f, 0.35f, 1);
    kBlue = light ? ImVec4(0.05f, 0.35f, 0.65f, 1) : ImVec4(0.6f, 0.9f, 1.0f, 1);
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = s.ChildRounding = s.PopupRounding = 8;
    s.FrameRounding = s.GrabRounding = s.TabRounding = 5;
    s.FramePadding = ImVec2(9, 5);
    const auto accent = [](float alpha) { return ImVec4(kAccent.x, kAccent.y, kAccent.z, alpha); };
    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg] = c[ImGuiCol_PopupBg] = ImVec4(0.07f, 0.08f, 0.09f, 0.97f);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = ImVec4(0.05f, 0.05f, 0.06f, 1);
    c[ImGuiCol_Border] = c[ImGuiCol_Separator] = ImVec4(1, 1, 1, 0.10f);
    c[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.13f, 0.14f, 1);
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_FrameBgActive] = ImVec4(0.19f, 0.20f, 0.22f, 1);
    c[ImGuiCol_Button] = ImVec4(0.16f, 0.17f, 0.19f, 1);
    c[ImGuiCol_ButtonHovered] = accent(0.55f);
    c[ImGuiCol_ButtonActive] = accent(0.80f);
    c[ImGuiCol_Header] = accent(0.25f);
    c[ImGuiCol_HeaderHovered] = accent(0.40f);
    c[ImGuiCol_HeaderActive] = accent(0.55f);
    c[ImGuiCol_Tab] = ImVec4(0.12f, 0.13f, 0.14f, 1);
    c[ImGuiCol_TabHovered] = accent(0.55f);
    c[ImGuiCol_TabSelected] = accent(0.45f);
    c[ImGuiCol_TabSelectedOverline] = c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_SliderGrabActive] = c[ImGuiCol_PlotHistogram] = kAccent;
    if (!light) return;
    c[ImGuiCol_WindowBg] = c[ImGuiCol_PopupBg] = ImVec4(0.94f, 0.94f, 0.95f, 0.98f);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = ImVec4(0.88f, 0.88f, 0.90f, 1);
    c[ImGuiCol_Border] = c[ImGuiCol_Separator] = ImVec4(0, 0, 0, 0.14f);
    c[ImGuiCol_FrameBg] = ImVec4(0.83f, 0.84f, 0.86f, 1);
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_FrameBgActive] = ImVec4(0.75f, 0.76f, 0.79f, 1);
    c[ImGuiCol_Button] = c[ImGuiCol_Tab] = ImVec4(0.80f, 0.81f, 0.84f, 1);
}

void MainWindow::frame(const UiServices& s, MenuToggle& toggle, std::uint64_t frame_count, RendererStatus status) {
    if (panicking_) return;
    LiveOptions& o = s.options ? *s.options : no_options_;
    const bool open = toggle.is_open();
    toggle.set_open_key(static_cast<int>(o.get("ui.menu_key")));
    if (const int theme = static_cast<int>(o.get("ui.theme")); theme != theme_) {
        theme_ = theme;
        apply_theme(theme == 1);
    }
    ImGui::GetIO().FontGlobalScale = static_cast<float>(o.get("ui.scale"));

    keys_.update(game_in_front(), [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; });
    if (!open) binding_.clear();
    const bool was_binding = !binding_.empty();
    if (was_binding) take_binding(o);
    HotkeyResult r = handle_hotkeys(keys_, open || was_binding, o, s.actions);
    // STATE-1: each hotkey notice carries its own result - a refusal ("niedostępne") or a "włączam…" is no
    // longer shown as a green success.
    for (HotkeyNotice& m : r.messages) notify(m.result, std::move(m.text));
    // From the menu's own button the panic waits until the menu is closed: closing gives the game its
    // window focus back, and that must happen while the input hook still works.
    if ((r.panic || (panic_wanted_ && !open)) && s.panic) {
        panicking_ = true;
        // Even the tear-down ESP call is a provider call and must not throw out of frame() (INDEP-3).
        if (s.esp) run_guarded("overlay: esp panic set_request", [&] { s.esp->set_request({}); });
        s.panic();
        return;
    }

    // ESP-1 / INDEP-3: the ESP is driven every frame, before and independently of the menu window and of
    // whichever page is open - so it keeps drawing and refreshing whether the menu is closed or open and on
    // any page. Every provider call (unavailable_reason, set_request, frame) and the drawing all sit inside
    // one error boundary, so a throw in ANY of them updates esp_status_ with the concrete reason, is logged
    // once (deduplicated by guard_overlay) and retried on the next frame - it never reaches DrawLatch, which
    // would otherwise switch the whole overlay (menu, crosshair, quick bar, toast) off until the game
    // restarts. The ESP is never disabled: once the provider stops throwing it draws again on its own and
    // esp_status_ returns to the ordinary status line.
    {
        const std::string why = guard_overlay("esp", [&] {
            const EspRequest request = esp_request(o);
            EspFrame esp_frame;
            std::string reason;
            if (s.esp) {
                reason = s.esp->unavailable_reason();
                s.esp->set_request(request);
                esp_frame = s.esp->frame();
            }
            const std::size_t drawn =
                s.esp ? draw_esp(esp_frame, o, [&s](const std::string& id) { return s.items ? s.items->item_name(id) : std::string(); }) : 0;
            esp_status_ = esp_status_text(s.esp != nullptr, reason, request, esp_frame, drawn);
            draw_esp_status(esp_status_);
        });
        if (!why.empty()) {
            esp_status_ = "ESP: błąd rysowania – ponawiam w następnej klatce (" + why + ")";
            draw_in_boundary([&] { draw_esp_status(esp_status_); });  // show the error even for the failing frame
        }
    }
    guard_overlay("crosshair", [&] { draw_crosshair(o); });
    if (r.show_quick_bar) guard_overlay("quick_bar", [&] { draw_quick_bar(o, s.actions ? s.actions->peek() : GameActionsView{}); });
    if (open) draw_window(s, o, frame_count, status);
    guard_overlay("toast", [&] { draw_toast(s.history); });
}

std::string MainWindow::guard_overlay(const char* name, const std::function<void()>& body) {
    const std::string why = draw_in_boundary(body);
    std::string& last = overlay_errors_[name];
    if (why.empty()) {
        if (!last.empty()) {
            kt::log::info(std::string("overlay: ") + name + " is drawing again after an error");
            last.clear();  // recovered: the next failure is logged afresh
        }
        return why;
    }
    if (why != last) {  // only a new (or changed) error is logged, so a section that throws every frame logs once
        last = why;
        kt::log::error(std::string("overlay: ") + name + " threw - retrying every frame: " + why);
    }
    return why;
}

void MainWindow::take_binding(LiveOptions& o) {
    const int vk = keys_.first_pressed();
    if (!vk) return;
    const std::string id = binding_;
    binding_.clear();
    if (vk == VK_ESCAPE) return;
    const int menu = static_cast<int>(o.get("ui.menu_key")), panic = static_cast<int>(o.get("ui.panic_key"));
    if ((vk == menu && id != "ui.menu_key") || (vk == panic && id != "ui.panic_key"))
        return notify(HistoryResult::Failed, key_name(vk) + " jest już klawiszem menu lub wyładowania");
    if (id == "ui.menu_key" && !can_open_menu(vk)) return notify(HistoryResult::Failed, key_name(vk) + " nie może otwierać menu – wybierz inny klawisz");
    const OptionDef* d = find_option(id);
    if (d && d->kind == OptionKind::Key) {
        for (const std::string& other : o.bound_to(vk)) o.set_key(other, 0);
        o.set(id, vk);
    } else {
        o.set_key(id, vk);
    }
    notify(HistoryResult::Ok, label_of(id) + ": " + key_name(vk));
}

void MainWindow::notify(HistoryResult result, std::string text) {
    toast_ = {"", result, std::move(text)};
    toast_until_ = ImGui::GetTime() + 4;
}

void MainWindow::draw_window(const UiServices& s, LiveOptions& o, std::uint64_t frame_count, RendererStatus status) {
    const float u = ImGui::GetFontSize() / 17.0f;
    ImGui::SetNextWindowPos(ImVec2(60, 50), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(1240, 800), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(760, 420), ImVec2(4000, 4000));
    if (ImGui::Begin("KCD2Trainer-V2", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(at, ImVec2(at.x + 30 * u, at.y + 30 * u), ImGui::GetColorU32(kAccent), 6);
        d->AddText(ImVec2(at.x + 6 * u, at.y + 6 * u), IM_COL32(255, 255, 255, 255), "KT");
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 40 * u);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("KCD2Trainer-V2");
        ImGui::SameLine();
        ImGui::TextDisabled(KT_VERSION "   %s", s.multiplayer ? "sesja KCD:MP" : "gra podstawowa");
        ImGui::SameLine(ImGui::GetWindowWidth() - 316 * u);
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F)) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(300 * u);
        ImGui::InputTextWithHint("##find", "Szukaj ustawień   Ctrl+F", search_, sizeof(search_));
        ImGui::Separator();

        ImGui::BeginChild("sidebar", ImVec2(200 * u, 0));
        draw_sidebar(s, o);
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("page");
        RowContext c;
        c.options = &o;
        c.actions = s.actions;
        if (s.actions) c.view = s.actions->view();
        else c.view.reason = "uruchamianie";
        c.error = &player_.error;
        c.binding = &binding_;
        c.esp_unavailable = !page_availability("esp", menu_inputs(s, c)).available;
        draw_page_guarded(s, c, frame_count, status);
        ImGui::EndChild();
    }
    ImGui::End();
}

void MainWindow::draw_page_guarded(const UiServices& s, RowContext& c, std::uint64_t frame_count, RendererStatus status) {
    // ESP-1 / audit: an exception in a page's own content disables only that page (with a stated reason),
    // for the rest of the session - not the whole overlay. ImGui's stacks are rewound to the start of the
    // page body (draw_in_boundary), so the menu frame, the ESP, the crosshair and every other page keep
    // drawing. DrawLatch (dx12_hook) remains the last boundary, for the renderer's own failures only.
    const std::string key = search_[0] ? std::string("\x01search") : page_;
    if (const auto it = page_errors_.find(key); it != page_errors_.end()) {
        coloured_text(kOrange, "Ta strona napotkała błąd i jest wyłączona do restartu gry.");
        ImGui::TextDisabled("Powód: %s", it->second.c_str());
        return;
    }
    const std::string why = draw_in_boundary([&] {
        if (search_[0]) draw_search(s, c);
        else draw_page(s, c, frame_count, status);
    });
    if (!why.empty()) {
        page_errors_[key] = why;
        kt::log::error("menu: page \"" + (search_[0] ? std::string("szukaj") : page_) +
                       "\" threw - disabled for this session: " + why);
    }
}

void MainWindow::draw_sidebar(const UiServices& s, LiveOptions& o) {
    const float u = ImGui::GetFontSize() / 17.0f, box = 92 * u;
    ImGui::BeginChild("pages", ImVec2(0, -box));
    const char* group = "";
    for (const Page& p : pages()) {
        if (std::string_view(group) != p.group) {
            group = p.group;
            ImGui::Spacing();
            ImGui::TextDisabled("%s", group);
        }
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = 28 * u;
        const bool selected = page_ == p.id && !search_[0];
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.06f, 0.5f));
        if (ImGui::Selectable(p.label, selected, 0, ImVec2(w, h))) {
            page_ = p.id;
            search_[0] = 0;
        }
        ImGui::PopStyleVar();
        ImDrawList* d = ImGui::GetWindowDrawList();
        if (selected) d->AddRectFilled(at, ImVec2(at.x + 3 * u, at.y + h), ImGui::GetColorU32(kAccent));
        const int n = std::string_view(p.id) == "favourites" ? static_cast<int>(o.profile().favourites.size()) : rows_of(p);
        if (n) {
            const std::string text = std::to_string(n);
            const ImVec2 size = ImGui::CalcTextSize(text.c_str());
            d->AddText(ImVec2(at.x + w - size.x - 8 * u, at.y + (h - size.y) / 2), ImGui::GetColorU32(ImGuiCol_TextDisabled), text.c_str());
        }
    }
    ImGui::EndChild();
    ImGui::Separator();
    const auto line = [](const char* what, const std::string& value) {
        ImGui::TextDisabled("%s", what);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(value.c_str()).x);
        ImGui::TextUnformatted(value.c_str());
    };
    line("Profil", (s.settings ? std::to_string(s.settings->get().profile + 1) : std::string("–")) + (o.changed() ? " (niezapisany)" : ""));
    line("Menu", key_name(static_cast<int>(o.get("ui.menu_key"))));
    line("Wyładowanie", key_name(static_cast<int>(o.get("ui.panic_key"))));
}

void MainWindow::draw_page(const UiServices& s, RowContext& c, std::uint64_t frame_count, RendererStatus status) {
    const Page& p = find_page(page_);
    const float u = ImGui::GetFontSize() / 17.0f;
    title_text(p.label);
    const float save_w = 160 * u, reset_w = 80 * u;
    ImGui::SameLine(ImGui::GetWindowWidth() - save_w - reset_w - 22 * u);
    ImGui::BeginDisabled(p.ids.empty());
    if (ImGui::Button("Reset", ImVec2(reset_w, 0))) reset_page(p, c);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
    ImGui::BeginDisabled(!s.settings || !s.options);
    if (ImGui::Button("Zapisz konfigurację", ImVec2(save_w, 0))) {
        const OptionProfile now = c.options->profile();
        s.settings->update([&now](Settings& cfg) { cfg.profiles[static_cast<std::size_t>(cfg.profile)] = now; });
        c.options->mark_saved();
        notify(HistoryResult::Ok, "Konfiguracja zapisana");
    }
    ImGui::EndDisabled();
    ImGui::PopStyleColor(2);
    ImGui::TextDisabled("%s", p.subtitle);
    ImGui::Spacing();

    const std::string id = p.id;
    const PageAvailability avail = page_availability(id, menu_inputs(s, c));
    ImGui::BeginChild(p.id);  // each page scrolls on its own
    // The page still opens: what does not need the missing provider (the crosshair, settings) stays usable.
    // What cannot be used is greyed out and says "niedostępne" in its own row; why is spelled out once, on
    // the Status page (draw_diagnostics) and in the log - never as a block at the top of a page (UI-1).
    // The item browser shows its catalogue's state itself.
    if (id == "items") {
        if (!s.items) ImGui::TextUnformatted("Uruchamianie…");
        else if (!s.multiplayer) s.items->draw(s.settings, s.history, s.icon_texture);
        else
            s.items->draw(s.settings, s.history, s.icon_texture, [&s] {
                if (s.want_inventory) s.want_inventory();
                s.items->draw_own_inventory(s.multiplayer->get_multiplayer_state(), s.icon_texture);
            });
    } else if (id == "status") {
        draw_status(s, c, frame_count, status);
    } else if (id == "favourites") {
        draw_favourites(c);
    } else if (id == "settings") {
        draw_settings(s, c);
    } else if (id == "esp") {
        draw_esp_page(s, c);
    } else {
        if (avail.available && c.view.waiting) coloured_text(kOrange, "Czekam na postać – wczytaj zapis.");
        if (!player_.error.empty()) coloured_text(kOrange, player_.error);
        if (id == "world") draw_world_tab(c, s.settings, world_);
        else if (id == "survival") draw_survival(s, c);
        else if (id == "ruch") draw_movement(c);
        else if (id == "stealth") draw_stealth(c);
        else if (begin_columns("columns")) {
            next_column();
            if (id == "sword") {
                page_card(c, "sword", "Walka");
                next_column();
                page_card(c, "sword", "Umiejętności");
            } else if (id == "ranged") {
                page_card(c, "ranged", "Celowanie");
                next_column();
                page_card(c, "ranged", "Umiejętności");
            } else if (id == "visuals") {
                page_card(c, "visuals", "Pole widzenia");
                page_card(c, "visuals", "Interfejs");
                next_column();
                page_card(c, "visuals", "Postać");
            } else if (id == "damage") {
                page_card(c, "damage", "Otrzymywane");
                next_column();
                page_card(c, "damage", "Zadawane");
                next_column();
                page_card(c, "damage", "Cel na muszce");
            } else if (id == "progress") {
                draw_values_card(c, player_);
                page_card(c, "progress", "Rozwój");
                draw_attributes_card(c, player_);
                next_column();
                draw_skills_card(c, player_);
            } else {
                page_card(c, "crafting", "Kowalstwo");
                next_column();
                page_card(c, "crafting", "Ostrzenie");
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
}

void MainWindow::draw_search(const UiServices&, RowContext& c) {
    const std::string wanted = items::fold_case(search_);
    bool any = false;
    for (const Page& p : pages()) {
        std::vector<std::string> hits;
        for (const std::string& id : p.ids) {
            PlayerToggle t;
            const OptionDef* d = find_option(id);
            const std::string note = find_toggle(id, t) ? toggle_info(t).note : d ? d->note : "";
            if (!is_colour(id) && items::fold_case(label_of(id) + " " + note + " " + p.label).find(wanted) != std::string::npos) hits.push_back(id);
        }
        if (hits.empty()) continue;
        any = true;
        if (begin_card(p.label))
            for (const std::string& id : hits) any_row(c, id);  // an unusable row says "niedostępne" itself
        end_card();
    }
    if (!any) ImGui::TextDisabled("Nic nie znaleziono.");
}

void MainWindow::draw_favourites(RowContext& c) {
    draw_actions_header(c.view);
    const OptionProfile p = c.options->profile();
    if (p.favourites.empty()) return ImGui::TextWrapped("Brak ulubionych. Kliknij funkcję prawym przyciskiem myszy i wybierz „Ulubione”.");
    if (begin_card("Ulubione"))
        for (const std::string& id : p.favourites)
            if (can_show(id)) {
                ImGui::PushID(id.c_str());
                if (id == "esp.enabled" || id == "loot.enabled" || id == "cross.enabled") ImGui::TextDisabled("%s", label_of(id).c_str());
                any_row(c, id);
                ImGui::PopID();
            }
    end_card();
}

void MainWindow::draw_esp_page(const UiServices& s, RowContext& c) {
    // Unavailable: the ESP rows are greyed out and say "niedostępne" (c.esp_unavailable); the reason is on the
    // Status page. The crosshair is drawn locally and keeps working.
    if (s.esp && esp_reason_safe(s.esp).empty() && !s.multiplayer && !esp_status_.empty())
        ImGui::TextWrapped("%s", esp_status_.c_str());
    if (!begin_columns("columns")) return;
    next_column();
    page_card(c, "esp", "ESP postaci");
    page_card(c, "esp", "Styl");
    page_card(c, "esp", "Cele");
    if (begin_card("Celownik")) {
        for (const char* id : {"cross.enabled", "cross.style", "cross.size", "cross.colour"}) option_row(c, id);
        bind_row(c, "cross.enabled", "Klawisz");
    }
    end_card();
    next_column();
    if (begin_card("Łupy i obiekty")) {
        option_row(c, "loot.enabled");
        bind_row(c, "loot.enabled", "Klawisz");
        for (const char* id : {"loot.range", "loot.chests", "loot.bodies", "loot.items", "loot.herbs", "loot.locks", "loot.doors"}) option_row(c, id);
    }
    end_card();
    page_card(c, "esp", "Opis i filtry");
    ImGui::EndTable();
}

void MainWindow::draw_survival(const UiServices& s, RowContext& c) {
    if (!begin_columns("columns")) return;
    next_column();
    if (begin_card("Przetrwanie")) {
        action_row(c, ActionKind::Heal, "", "Ulecz");
        action_row(c, ActionKind::RestoreNeeds, "", "Uzupełnij");
        for (const PlayerToggle t : {PlayerToggle::GodMode, PlayerToggle::InfiniteStamina, PlayerToggle::NoExhaustion, PlayerToggle::NoHunger,
                                     PlayerToggle::NoAlcoholism, PlayerToggle::NoBleeding, PlayerToggle::HealthRegen, PlayerToggle::NeedsRate})
            toggle_row(c, t);
    }
    end_card();
    if (begin_card("Czyszczenie i naprawa")) {
        action_row(c, ActionKind::Wash, "", "Umyj");
        action_row(c, ActionKind::RepairAll, "Założone rzeczy trzeba potem założyć ponownie", "Napraw");
    }
    end_card();
    next_column();
    if (begin_card("Dolegliwości")) {
        toggle_row(c, PlayerToggle::ImmuneAilments);
        for (const ActionKind k : {ActionKind::StopBleeding, ActionKind::HealInjuries, ActionKind::CurePoison, ActionKind::SoberUp,
                                   ActionKind::CureAlcoholism, ActionKind::RemoveOvereating, ActionKind::CurePlague, ActionKind::CureAll})
            action_row(c, k, "", "Usuń");
    }
    end_card();
    if (begin_card("Zioła z daleka")) {
        option_row(c, "herbs.enabled");
        option_row(c, "herbs.range");
        option_row(c, "loot.herbs.colour");
        if (s.items && s.esp) {
            for (const auto& [id, name] : s.items->herbs()) {
                const std::string hide = "herb.hide." + id;
                ImGui::PushID(id.c_str());
                row_text(name.c_str(), "", 38 + (c.esp_unavailable ? unavailable_width() : 0.0f));
                if (c.esp_unavailable) unavailable_label();
                if (switch_control("switch", !c.options->on(hide), !c.esp_unavailable)) c.options->set(hide, c.options->on(hide) ? 0 : 1);
                row_end();
                ImGui::PopID();
            }
        }
    }
    end_card();
    ImGui::EndTable();
}

// SP-4: movement features. Speed and noclip are game toggles; super jump is a value action (force slider +
// button) because V2 has no overlay path to amplify the game's own jump key on the fly - the button applies
// the configured upward impulse on demand (KNOWN_ISSUES.md SP-4).
void MainWindow::draw_movement(RowContext& c) {
    if (!begin_columns("columns")) return;
    next_column();
    if (begin_card("Ruch")) {
        toggle_row(c, PlayerToggle::MoveSpeed);
        toggle_row(c, PlayerToggle::Noclip);
    }
    end_card();
    next_column();
    if (begin_card("Skok")) {
        value_action_row(c, ActionKind::SuperJump, "Podrzuca postać w górę; siłę ustawia suwak (klawisz: siła domyślna)", "Skocz");
    }
    end_card();
    ImGui::EndTable();
}

// SP-4: stealth features and the wanted-level reset.
void MainWindow::draw_stealth(RowContext& c) {
    if (!begin_columns("columns")) return;
    next_column();
    if (begin_card("Skradanie")) {
        toggle_row(c, PlayerToggle::StealthInvisible);
        toggle_row(c, PlayerToggle::StealthBoost);
    }
    end_card();
    next_column();
    if (begin_card("Prawo")) {
        action_row(c, ActionKind::ClearWanted, "Zeruje poziom poszukiwania przez straż", "Wyczyść");
    }
    end_card();
    ImGui::EndTable();
}

void MainWindow::draw_settings(const UiServices& s, RowContext& c) {
    if (!begin_columns("columns")) return;
    next_column();
    if (begin_card("Wyładowanie")) {
        key_row(c, "ui.panic_key");
        ImGui::BeginDisabled(!s.panic || panic_wanted_);
        if (button_row("Wyładuj teraz", "Ponowne włączenie wymaga restartu gry", "Wyładuj")) {
            panic_wanted_ = true;
            // the same way the player closes the menu: through the window that has the keyboard
            if (game_in_front()) PostMessageW(GetForegroundWindow(), WM_KEYDOWN, static_cast<WPARAM>(c.options->get("ui.menu_key")), 0);
        }
        ImGui::EndDisabled();
    }
    end_card();
    if (begin_card("Szybki pasek")) {
        option_row(c, "ui.quickbar");
        key_row(c, "ui.quickbar_key");
    }
    end_card();
    if (begin_card("Klawisze funkcji")) {
        ImGui::TextWrapped("Prawy przycisk myszy na przełączniku lub przycisku przypisuje klawisz. Klawisze działają przy zamkniętym menu.");
        for (const auto& [id, vk] : c.options->profile().keys) {
            ImGui::PushID(id.c_str());
            row_text((label_of(id) + "   [" + key_name(vk) + "]").c_str(), "", 80);
            if (ImGui::Button("Usuń")) c.options->set_key(id, 0);
            row_end();
            ImGui::PopID();
        }
        if (ImGui::Button("Usuń wszystkie klawisze")) c.options->clear_keys();
    }
    end_card();
    if (begin_card("Plik dziennika")) {
        if (button_row("Folder dziennika", "%LOCALAPPDATA%\\KCD2Trainer-V2\\logs", "Otwórz folder") && s.open_log_folder) s.open_log_folder();
    }
    end_card();
    next_column();
    if (begin_card("Klawisze i wygląd")) {
        key_row(c, "ui.menu_key");
        bind_row(c, "cross.enabled", "Celownik");
        option_row(c, "ui.theme");
        option_row(c, "ui.scale");
        if (s.settings) {
            const Settings cfg = s.settings->get();
            row_text("Profil", "Zmiana wczytuje zapisany profil", 156);
            for (int i = 0; i < kOptionProfiles; ++i) {
                if (i) ImGui::SameLine(0, 2);
                const bool now = i == cfg.profile;
                if (now) ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
                const std::string name = std::to_string(i + 1);
                if (ImGui::Button(name.c_str(), ImVec2(50 * ImGui::GetFontSize() / 17.0f, 0)) && !now) {
                    s.settings->update([i](Settings& x) { x.profile = i; });
                    c.options->load(cfg.profiles[static_cast<std::size_t>(i)]);
                    if (c.actions) apply_game_toggles(*c.options, *c.actions);
                }
                if (now) ImGui::PopStyleColor();
            }
            row_end();
        }
    }
    end_card();
    ImGui::EndTable();
}

void MainWindow::draw_toast(const OperationHistory* history) {
    if (!history) return;
    const double now = ImGui::GetTime();
    if (auto e = history->added_since(history_seen_)) {
        toast_ = std::move(*e);
        toast_until_ = now + 4;
    }
    if (now >= toast_until_) return;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(screen.x - 16, screen.y - 16), ImGuiCond_Always, ImVec2(1, 1));
    ImGui::Begin("##toast", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImGui::PushTextWrapPos(460);
    ImGui::TextColored(toast_.result == HistoryResult::Ok ? kGreen : toast_.result == HistoryResult::Failed ? kOrange : kBlue,
                       "%s", toast_.text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::End();
}

// The server session and companion live on the Status page now - there is no separate Multiplayer tab
// (UNIFY-1). The session card shows whatever this session is; the companion settings are always usable.
void MainWindow::draw_server_section(const UiServices& s) {
    const MultiplayerState state = s.multiplayer ? s.multiplayer->get_multiplayer_state() : MultiplayerState{};
    if (begin_card("Sesja")) draw_multiplayer_panel(state);
    end_card();
    if (!s.settings) return;
    if (!companion_loaded_) {
        const Settings c = s.settings->get();
        std::snprintf(companion_host_, sizeof(companion_host_), "%s", c.companion_host.c_str());
        companion_port_ = c.companion_port;
        companion_loaded_ = true;
    }
    if (begin_card("Companion serwera (kt_vitals)")) {
        ImGui::SetNextItemWidth(280);
        ImGui::InputTextWithHint("Adres", "puste = companion wyłączony", companion_host_, sizeof(companion_host_));
        ImGui::SetNextItemWidth(140);
        ImGui::InputInt("Port TCP", &companion_port_, 0);
        if (ImGui::Button("Zapisz i połącz")) {
            const std::string host = companion_host_;
            if (!host.empty() && !valid_companion_host(host)) companion_note_ = "nieprawidłowy adres";
            else if (companion_port_ < 1 || companion_port_ > 65535) companion_note_ = "port musi być w zakresie 1–65535";
            else {
                s.settings->update([&](Settings& c) {
                    c.companion_host = host;
                    c.companion_port = static_cast<std::uint16_t>(companion_port_);
                });
                if (s.apply_companion) s.apply_companion(s.settings->get().mp_config());
                companion_note_ = "zapisano";
            }
        }
        if (!companion_note_.empty()) {
            ImGui::SameLine();
            ImGui::TextUnformatted(companion_note_.c_str());
        }
    }
    end_card();
}

// The one place where the reason a function is unavailable is spelled out (UI-1); every other page only
// greys the function out and says "niedostępne". The same reasons are in trainer.log.
void MainWindow::draw_diagnostics(const UiServices& s, const RowContext& c) {
    ImGui::SeparatorText("Diagnostyka: dlaczego coś jest niedostępne");
    const std::vector<DiagnosticLine> lines =
        build_diagnostics(menu_inputs(s, c), s.multiplayer ? s.multiplayer->get_multiplayer_state() : MultiplayerState{},
                          s.items ? s.items->grant_view() : GrantServiceView{});
    if (lines.empty()) {
        ImGui::TextDisabled("Nic nie jest niedostępne.");
        return;
    }
    if (!ImGui::BeginTable("diagnostics", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
        return;
    ImGui::TableSetupColumn("Gdzie", ImGuiTableColumnFlags_WidthStretch, 1.2f);
    ImGui::TableSetupColumn("Powód", ImGuiTableColumnFlags_WidthStretch, 4.0f);
    ImGui::TableHeadersRow();
    for (const DiagnosticLine& l : lines) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextWrapped("%s", l.area.c_str());
        ImGui::TableSetColumnIndex(1);
        ImGui::TextWrapped("%s", l.reason.c_str());
    }
    ImGui::EndTable();
}

void MainWindow::draw_status(const UiServices& s, const RowContext& c, std::uint64_t frame_count, RendererStatus status) {
    draw_proof_of_life(frame_count, status);
    draw_server_section(s);
    if (!s.multiplayer && s.player_state) draw_player_state_panel(s.player_state->get_player_state());
    draw_diagnostics(s, c);
    if (!s.registry) return;
    ImGui::SeparatorText("Funkcje");
    if (!ImGui::BeginTable("features", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
        return;
    ImGui::TableSetupColumn("Funkcja", ImGuiTableColumnFlags_WidthStretch, 1.2f);
    ImGui::TableSetupColumn("Stan", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Uwagi", ImGuiTableColumnFlags_WidthStretch, 3.0f);
    ImGui::TableHeadersRow();
    for (const auto& f : s.registry->all()) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(f.id.c_str());
        ImGui::TableSetColumnIndex(1);
        ImGui::TextUnformatted(status_label(f.status));
        ImGui::TableSetColumnIndex(2);
        ImGui::TextWrapped("%s", f.reason.c_str());
    }
    ImGui::EndTable();
}

}  // namespace kt::render
