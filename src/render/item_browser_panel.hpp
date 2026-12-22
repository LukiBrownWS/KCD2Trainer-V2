// Stage 3: the Item Browser window. Draws ItemBrowserModel and forwards clicks; never reads files
// (the data comes from ItemRepository's snapshot; exports are queued to its worker thread).
#pragma once
#include "items/item_browser_model.hpp"

namespace kt::render {

class ItemBrowserPanel {
public:
    explicit ItemBrowserPanel(items::ItemRepository& repo) : repo_(repo), model_(repo) {}
    void draw();  // between ImGui::NewFrame() and ImGui::Render()

private:
    void draw_filters();
    void draw_results();
    void draw_details();
    void draw_export_bar();

    items::ItemRepository& repo_;
    items::ItemBrowserModel model_;
    char search_[256] = {};
    int language_ = 1;  // 0 English, 1 Polski
    int sort_ = 0;
    int source_ = 0;
    std::string copy_feedback_;
    items::RepoStatus status_;
};

}  // namespace kt::render
