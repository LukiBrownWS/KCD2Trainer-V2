// ItemBrowser UI state, without ImGui: the query, the current results, the selected record and the
// export checklist. The ImGui panel (render/item_browser_panel.cpp) only draws this and forwards
// clicks. Searching is in-memory over an immutable snapshot and re-runs only when the query or the
// snapshot changed; no file access happens here (exports are queued to ItemRepository's worker).
#pragma once
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "items/item_repository.hpp"

namespace kt::items {

enum class CopyKind { Id, Xml, Json };

class ItemBrowserModel {
public:
    explicit ItemBrowserModel(ItemRepository& repo) : repo_(repo) {}

    void refresh();  // once per frame
    ItemQuery& query() { return query_; }
    const std::shared_ptr<const LoadedItems>& data() const { return data_; }
    const std::vector<std::uint32_t>& results() const { return results_; }
    int searches_run() const { return searches_; }

    void select(const std::string& id) { selected_ = id; }
    const ItemRecord* selected_record() const;
    std::string copy_text(CopyKind kind) const;  // empty when nothing is selected

    void toggle_checked(const std::string& id);
    bool is_checked(const std::string& id) const { return checked_.count(id) != 0; }
    void check_all_results();
    void clear_checked() { checked_.clear(); }
    std::vector<std::string> checked_ids() const { return {checked_.begin(), checked_.end()}; }
    std::size_t checked_count() const { return checked_.size(); }
    bool export_checked(ExportFormat fmt);  // false when nothing is checked

private:
    static bool same(const ItemQuery& a, const ItemQuery& b);

    ItemRepository& repo_;
    std::shared_ptr<const LoadedItems> data_;
    ItemQuery query_, last_query_;
    bool ran_ = false;
    int searches_ = 0;
    std::vector<std::uint32_t> results_;
    std::string selected_;
    std::set<std::string> checked_;
};

}  // namespace kt::items
