#include "render/item_browser_model.hpp"

namespace kt::items {

bool ItemBrowserModel::same(const ItemQuery& a, const ItemQuery& b) {
    return a.text == b.text && a.families == b.families && a.category == b.category && a.include_dev == b.include_dev &&
           a.include_npc_tools == b.include_npc_tools && a.quest_only == b.quest_only && a.hide_quest == b.hide_quest && a.source == b.source &&
           a.known_classes_only == b.known_classes_only && a.sort == b.sort && a.language == b.language;
}

void ItemBrowserModel::refresh() {
    auto snap = repo_.snapshot();
    const bool new_data = snap != data_;
    data_ = std::move(snap);
    if (!data_ || !data_->index) {
        results_.clear();
        return;
    }
    if (!new_data && ran_ && same(query_, last_query_)) return;
    results_ = data_->index->run(query_);
    last_query_ = query_;
    ran_ = true;
    ++searches_;
}

const ItemRecord* ItemBrowserModel::selected_record() const {
    if (!data_ || selected_.empty()) return nullptr;
    return data_->db.find(selected_);
}

std::string ItemBrowserModel::copy_text(CopyKind kind) const {
    const ItemRecord* r = selected_record();
    if (!r) return {};
    switch (kind) {
        case CopyKind::Id: return r->id;
        case CopyKind::Xml: return item_definition_xml(*r);
        case CopyKind::Json: return item_definition_json(*r);
    }
    return {};
}

void ItemBrowserModel::toggle_checked(const std::string& id) {
    if (!checked_.erase(id)) checked_.insert(id);
}

void ItemBrowserModel::check_all_results() {
    if (!data_) return;
    for (auto i : results_) checked_.insert(data_->db.records()[i].id);
}

bool ItemBrowserModel::export_checked(ExportFormat fmt) {
    if (checked_.empty()) return false;
    repo_.request_export(checked_ids(), fmt);
    return true;
}

}  // namespace kt::items
