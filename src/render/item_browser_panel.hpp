// The "Ekwipunek" tab: item browser with ADD TO INVENTORY, presets, operation history. Draws
// ItemBrowserModel and forwards clicks; never reads files (the data comes from ItemRepository's snapshot,
// presets and history from the stores, exports are queued to the items worker).
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "config/settings.hpp"
#include "contracts/item_grant.hpp"
#include "contracts/multiplayer_state.hpp"
#include "items/item_browser_model.hpp"
#include "items/item_grant_form.hpp"

namespace kt::render {

class ItemBrowserPanel {
public:
    explicit ItemBrowserPanel(items::ItemRepository& repo) : repo_(repo), model_(repo) {
        model_.query().language = items::Language::Polish;
        model_.query().hide_quest = true;
    }
    // Inside the caller's window. icon_texture: the uploaded icon_atlas(), 0 = not on the GPU yet.
    // own_inventory: draws the "Mój ekwipunek" tab (KCD:MP only); null = no such tab.
    void draw(SettingsStore* settings, OperationHistory* history, std::uint64_t icon_texture,
              const std::function<void()>& own_inventory = nullptr);
    // KCD:MP: the player's own inventory, as the server reported it.
    void draw_own_inventory(const MultiplayerState& state, std::uint64_t icon_texture);
    GrantServiceView grant_view() const {
        IItemGrantService* svc = grant_.load();
        return svc ? svc->view() : GrantServiceView{};
    }
    items::RepoStatus repo_status() const { return repo_.status(); }
    std::string item_name(const std::string& id) const;  // "" = not in the catalogue
    const std::vector<std::pair<std::string, std::string>>& herbs();  // id, name; by name
    std::shared_ptr<const items::IconAtlas> icon_atlas() const { return repo_.icons(); }
    // Who adds the items: the game itself in Single Player, the server's kt_grant companion in KCD:MP.
    // Null = not started yet (set later by the init thread - hence atomic).
    void set_grant_service(IItemGrantService* service) { grant_.store(service); }

    items::ItemBrowserModel& model_for_test() { return model_; }
    float add_button_x_for_test() const { return add_x_; }
    float add_button_y_for_test() const { return add_y_; }

private:
    void draw_items(SettingsStore* settings);
    void draw_filters();
    void draw_grid();
    void draw_list();
    void draw_icon(const items::ItemRecord& r, float x, float y, float size);
    void draw_details(SettingsStore* settings);
    void draw_add(const items::ItemRecord& r, const GrantServiceView& v);
    void draw_selection_bar(const GrantServiceView& v);
    void draw_presets(SettingsStore* settings);
    void draw_history(OperationHistory* history);
    void draw_grant_status(const GrantServiceView& v);  // availability + what the game / server reported
    items::GrantForm grant_form() const;

    items::ItemRepository& repo_;
    items::ItemBrowserModel model_;
    std::shared_ptr<const items::IconAtlas> icons_;
    std::uint64_t icon_texture_ = 0;
    bool as_list_ = false, more_filters_ = false;
    char search_[256] = {};
    int language_ = 1;  // 0 English, 1 Polski
    int sort_ = 0;
    int source_ = 0;
    std::string copy_feedback_;
    items::RepoStatus status_;
    std::atomic<IItemGrantService*> grant_{nullptr};
    int amount_ = 1;
    int quality_ = 0;  // 0 = the item's own, 1..4 = I..IV
    bool set_health_ = false;
    int health_ = 100;
    std::string error_;
    char preset_name_[64] = {};
    char own_filter_[128] = {};
    std::string preset_;  // the selected preset's name
    float add_x_ = 0, add_y_ = 0;
    std::shared_ptr<const items::LoadedItems> herbs_from_;
    std::vector<std::pair<std::string, std::string>> herbs_;
};

}  // namespace kt::render
