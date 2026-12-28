// The trainer's one window, for both modes, laid out like BSP's: a top bar with a search box, a sidebar
// with the pages, cards with rows. Also what happens around it every frame: key binds, ESP, crosshair,
// quick bar, notices. Draws only what the services hand it and queues work on them; no file, network or
// game access happens here.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>

#include "config/settings.hpp"
#include "contracts/data_source.hpp"
#include "contracts/game_actions.hpp"
#include "contracts/esp.hpp"
#include "features/registry.hpp"
#include "render/hotkeys.hpp"
#include "render/input_toggle.hpp"
#include "render/player_features_panel.hpp"
#include "render/renderer.hpp"
#include "render/world_panel.hpp"

namespace kt::render {

class ItemBrowserPanel;
struct RowContext;

// Everything may be null: the window can be opened before the start-up thread has built the services.
struct UiServices {
    ItemBrowserPanel* items = nullptr;
    IGameActions* actions = nullptr;
    const IMultiplayerSource* multiplayer = nullptr;  // set = this is a KCD:MP session
    const IDataSource* player_state = nullptr;
    SettingsStore* settings = nullptr;
    OperationHistory* history = nullptr;
    const FeatureRegistry* registry = nullptr;
    LiveOptions* options = nullptr;
    IEspSource* esp = nullptr;
    std::function<void(const MpConfig&)> apply_companion;
    std::function<void()> want_inventory;  // KCD:MP: called every frame the own inventory is shown
    std::function<void()> panic;           // functions off, hooks removed; returns at once
    std::function<void()> open_log_folder;
    std::uint64_t icon_texture = 0;  // set by the renderer once the item icons are on the GPU
};

void apply_theme(bool light = false);  // after ImGui::CreateContext()

class MainWindow {
public:
    // Every frame between ImGui::NewFrame() and ImGui::Render(), menu open or not.
    void frame(const UiServices& s, MenuToggle& toggle, std::uint64_t frame_count, RendererStatus status);
    // The last frame's ESP status line ("" = the ESP asks for nothing). Read-only; set inside frame().
    const std::string& esp_status() const { return esp_status_; }

private:
    void take_binding(LiveOptions& o);
    void draw_window(const UiServices& s, LiveOptions& o, std::uint64_t frame_count, RendererStatus status);
    // Draws the current page (or the search results) inside a per-page error boundary (ESP-1).
    void draw_page_guarded(const UiServices& s, RowContext& c, std::uint64_t frame_count, RendererStatus status);
    // INDEP-3: draws one overlay section (ESP, crosshair, quick bar, toast) inside its own error boundary
    // (draw_in_boundary) and logs a throw once - again only when the message changes or after the section
    // has drawn cleanly again. Returns the reason ("" = drawn). One section's exception never stops the
    // others and never reaches DrawLatch, so a bad frame is retried on the next one, not disabled.
    std::string guard_overlay(const char* name, const std::function<void()>& body);
    void draw_sidebar(const UiServices& s, LiveOptions& o);
    void draw_page(const UiServices& s, RowContext& c, std::uint64_t frame_count, RendererStatus status);
    void draw_search(const UiServices& s, RowContext& c);
    void draw_favourites(RowContext& c);
    void draw_esp_page(const UiServices& s, RowContext& c);
    void draw_survival(const UiServices& s, RowContext& c);
    void draw_movement(RowContext& c);  // SP-4: speed, noclip, super jump
    void draw_stealth(RowContext& c);   // SP-4: invisibility, stealth boost, clear wanted
    void draw_settings(const UiServices& s, RowContext& c);
    void draw_server_section(const UiServices& s);
    void draw_status(const UiServices& s, const RowContext& c, std::uint64_t frame_count, RendererStatus status);
    void draw_diagnostics(const UiServices& s, const RowContext& c);  // the one place that spells a reason out
    void draw_toast(const OperationHistory* history);  // the newest result, for a few seconds
    void notify(HistoryResult result, std::string text);

    LiveOptions no_options_;  // until the services exist
    KeyPoller keys_;
    std::string page_ = "esp";
    char search_[96] = {};
    std::string binding_;
    int theme_ = 0;
    bool panic_wanted_ = false, panicking_ = false;
    std::string esp_status_;  // the last frame's ESP status line ("" = the ESP asks for nothing)
    // ESP-1: pages whose content threw this session; key -> reason. That page is disabled (with its reason)
    // while every other page, and the overlay, keeps drawing. The search view uses the key "\x01search".
    std::map<std::string, std::string> page_errors_;
    // INDEP-3: per overlay section (esp, crosshair, quick_bar, toast) -> the last reason logged ("" = the
    // section is drawing fine). Deduplicates the log so a section that throws every frame logs once, not
    // once per frame; a section is never disabled - it retries every frame and recovers on its own.
    std::map<std::string, std::string> overlay_errors_;

    PlayerTabState player_;
    WorldTabState world_;
    bool companion_loaded_ = false;
    char companion_host_[254] = {};
    int companion_port_ = 0;
    std::string companion_note_;
    std::uint64_t history_seen_ = 0;
    HistoryEntry toast_;
    double toast_until_ = 0;
};

}  // namespace kt::render
