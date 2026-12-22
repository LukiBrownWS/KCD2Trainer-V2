// Stage 3: the Item Browser window. Draws ItemBrowserModel and forwards clicks; never reads files
// (the data comes from ItemRepository's snapshot; exports are queued to its worker thread).
#pragma once
#include <atomic>

#include "data/mp_item_grant.hpp"
#include "items/item_browser_model.hpp"
#include "items/item_grant_form.hpp"

namespace kt::render {

class ItemBrowserPanel {
public:
    explicit ItemBrowserPanel(items::ItemRepository& repo) : repo_(repo), model_(repo) {}
    void draw();  // between ImGui::NewFrame() and ImGui::Render()
    // Stage 5: "Add to inventory" (KCD:MP, through the server's kt_grant companion). Null = not
    // available in this session (Single Player, or set later by the init thread - hence atomic).
    void set_grant_service(IItemGrantService* service) { grant_.store(service); }

private:
    void draw_filters();
    void draw_results();
    void draw_details();
    void draw_export_bar();
    void draw_giver();  // the "Item Giver" window (Stage 5)
    items::GrantForm grant_form() const;

    items::ItemRepository& repo_;
    items::ItemBrowserModel model_;
    char search_[256] = {};
    int language_ = 1;  // 0 English, 1 Polski
    int sort_ = 0;
    int source_ = 0;
    std::string copy_feedback_;
    items::RepoStatus status_;
    std::atomic<IItemGrantService*> grant_{nullptr};
    int grant_amount_ = 1;
    int grant_quality_ = 0;  // 0 = the item's own, 1..4 = I..IV
    bool grant_set_health_ = false;
    int grant_health_ = 100;
    std::string grant_error_;
    ItemGrantRequest grant_pending_;  // what the confirmation dialog shows
    std::vector<ItemGrantRequest> grant_batch_;  // what the "Add multiple" dialog shows
    bool giver_open_ = false;
    bool quality_ok_ = true, health_ok_ = true;  // what the server allows (last frame)
    std::string giver_feedback_;
};

}  // namespace kt::render
