#include "render/item_grant_form.hpp"

namespace kt::items {

ItemGrantRequest make_grant_request(const ItemRecord& r, const GrantForm& f, Language lang) {
    ItemGrantRequest q;
    q.item_id = r.id;
    q.item_name = r.display_name(lang);
    q.amount = f.amount;
    q.quality = f.quality;
    q.health = f.health;
    q.unit_weight = r.weight;
    q.max_quality = r.max_quality.value_or(1);
    q.quest = r.quest;
    q.base_game_known = item_known_to_base_game(r);
    q.origin = r.origin;
    return q;
}

std::vector<ItemGrantRequest> make_grant_batch(const ItemDatabase& db, const std::vector<std::string>& ids,
                                               const GrantForm& f, Language lang, std::vector<std::string>& missing) {
    std::vector<ItemGrantRequest> out;
    missing.clear();
    for (const auto& id : ids) {
        if (const ItemRecord* r = db.find(id)) out.push_back(make_grant_request(*r, f, lang));
        else missing.push_back(id);
    }
    return out;
}

PresetItem make_preset_item(const ItemRecord& r, const GrantForm& f, Language lang) {
    return PresetItem{r.id, r.display_name(lang), f.amount, f.quality, f.health};
}

std::vector<ItemGrantRequest> make_preset_requests(const ItemDatabase* db, const ItemPreset& preset, Language lang) {
    std::vector<ItemGrantRequest> out;
    for (const PresetItem& it : preset.items) {
        const GrantForm f{it.amount, it.quality, it.health};
        if (const ItemRecord* r = db ? db->find(it.id) : nullptr) {
            out.push_back(make_grant_request(*r, f, lang));
            continue;
        }
        ItemGrantRequest q;
        q.item_id = it.id;
        q.item_name = it.name;
        q.amount = it.amount;
        q.quality = it.quality;
        q.health = it.health;
        q.max_quality = 4;
        out.push_back(std::move(q));
    }
    return out;
}

std::string describe_copy_kind(CopyMode m) {
    switch (m) {
        case CopyMode::Definition:
            return "Kopiuje do schowka definicję przedmiotu (jego rekord z tabel gry) – to tekst, a nie przedmiot w ekwipunku.";
        case CopyMode::GrantParameters:
            return "Kopiuje do schowka parametry dodawania: klasę, ilość, jakość i stan.";
        case CopyMode::NewInstance:
            return "Dodaje nowy przedmiot tej samej klasy.";
        case CopyMode::FullInstance:
            return "Kopiowanie konkretnej sztuki z ekwipunku razem z jej indywidualnymi danymi nie jest obsługiwane.";
    }
    return {};
}

}  // namespace kt::items
