#include "catalog/item_search.hpp"

#include <algorithm>

namespace kt::items {
namespace {

// Decodes one UTF-8 code point; invalid bytes come back as themselves (len 1, cp = byte | 0x80000000).
std::uint32_t decode(const std::string& s, std::size_t i, std::size_t& len) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    auto cont = [&](std::size_t k) { return i + k < s.size() && (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80; };
    if (c < 0x80) return len = 1, c;
    if ((c & 0xE0) == 0xC0 && cont(1)) return len = 2, ((c & 0x1Fu) << 6) | (s[i + 1] & 0x3F);
    if ((c & 0xF0) == 0xE0 && cont(1) && cont(2))
        return len = 3, ((c & 0x0Fu) << 12) | ((s[i + 1] & 0x3Fu) << 6) | (s[i + 2] & 0x3F);
    if ((c & 0xF8) == 0xF0 && cont(1) && cont(2) && cont(3))
        return len = 4, ((c & 0x07u) << 18) | ((s[i + 1] & 0x3Fu) << 12) | ((s[i + 2] & 0x3Fu) << 6) | (s[i + 3] & 0x3F);
    return len = 1, 0x80000000u | c;
}

void encode(std::uint32_t cp, std::string& out) {
    if (cp & 0x80000000u) return out += static_cast<char>(cp & 0xFF), void();
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

std::uint32_t lower_cp(std::uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return cp + 32;
    if ((cp >= 0xC0 && cp <= 0xDE) && cp != 0xD7) return cp + 32;  // Latin-1 Supplement
    if (cp >= 0x100 && cp <= 0x137 && (cp % 2) == 0) return cp + 1;  // Latin Extended-A pairs
    if (cp >= 0x139 && cp <= 0x148 && (cp % 2) == 1) return cp + 1;
    if (cp >= 0x14A && cp <= 0x177 && (cp % 2) == 0) return cp + 1;
    if (cp == 0x178) return 0xFF;
    if (cp >= 0x179 && cp <= 0x17E && (cp % 2) == 1) return cp + 1;
    return cp;
}

bool starts_with(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }

}  // namespace

std::string fold_case(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        std::size_t len = 1;
        const std::uint32_t cp = decode(s, i, len);
        encode((cp & 0x80000000u) ? cp : lower_cp(cp), out);
        i += len;
    }
    return out;
}

ItemSearchIndex::ItemSearchIndex(const ItemDatabase& db) : db_(db) {
    const auto& recs = db.records();
    haystack_.reserve(recs.size());
    sort_en_.reserve(recs.size());
    sort_pl_.reserve(recs.size());
    for (const auto& r : recs) {
        haystack_.push_back(fold_case(r.name_en + "\n" + r.name_pl + "\n" + r.internal_name + "\n" + r.id + "\n" + r.kind +
                                      "\n" + r.type_label + "\n" + r.origin));
        id_folded_.push_back(fold_case(r.id));
        internal_folded_.push_back(fold_case(r.internal_name));
        sort_en_.push_back(fold_case(r.display_name(Language::English)));
        sort_pl_.push_back(fold_case(r.display_name(Language::Polish)));
    }
}

std::vector<std::uint32_t> ItemSearchIndex::run(const ItemQuery& q) const {
    std::vector<std::string> words;
    {
        const std::string folded = fold_case(q.text.size() > 512 ? q.text.substr(0, 512) : q.text);
        std::size_t i = 0;
        while (i < folded.size()) {
            while (i < folded.size() && (folded[i] == ' ' || folded[i] == '\t')) ++i;
            const std::size_t b = i;
            while (i < folded.size() && folded[i] != ' ' && folded[i] != '\t') ++i;
            if (i > b) words.push_back(folded.substr(b, i - b));
        }
    }
    const std::string whole = words.size() == 1 ? words[0] : std::string();
    const auto& recs = db_.records();
    std::vector<std::uint32_t> hits;
    std::vector<std::uint8_t> rank(recs.size(), 2);  // 0 exact id, 1 prefix, 2 other
    for (std::uint32_t i = 0; i < recs.size(); ++i) {
        const ItemRecord& r = recs[i];
        if (!(q.families & family_bit(family_of(r.category)))) continue;
        if (q.category >= 0 && q.category != static_cast<int>(r.category)) continue;
        if (r.dev && !q.include_dev) continue;
        if (r.category == ItemCategory::NpcTool && !q.include_npc_tools) continue;
        if (q.quest_only ? !r.quest : q.hide_quest && r.quest) continue;
        if (q.source == ItemSourceFilter::BaseGame && r.from_mod) continue;
        if (q.source == ItemSourceFilter::ServerMods && !r.from_mod) continue;
        // Default outside KCD:MP: only classes the base game can create, unless the player explicitly asked
        // for the server-mod source.
        if (q.known_classes_only && q.source != ItemSourceFilter::ServerMods && !item_known_to_base_game(r)) continue;
        bool ok = true;
        for (const auto& w : words)
            if (haystack_[i].find(w) == std::string::npos) {
                ok = false;
                break;
            }
        if (!ok) continue;
        if (!whole.empty()) {
            const std::string& id = id_folded_[i];
            if (id == whole) rank[i] = 0;
            else if (starts_with(id, whole) || starts_with(sort_en_[i], whole) || starts_with(sort_pl_[i], whole) ||
                     starts_with(internal_folded_[i], whole))
                rank[i] = 1;
        }
        hits.push_back(i);
    }
    const auto& names = q.language == Language::Polish ? sort_pl_ : sort_en_;
    auto key_cmp = [&](std::uint32_t a, std::uint32_t b) {
        const ItemRecord& ra = recs[a];
        const ItemRecord& rb = recs[b];
        auto opt = [](const std::optional<double>& x, const std::optional<double>& y, bool desc) -> int {
            if (x && !y) return -1;  // values first, missing last
            if (!x && y) return 1;
            if (!x && !y) return 0;
            if (*x == *y) return 0;
            return (desc ? *x > *y : *x < *y) ? -1 : 1;
        };
        int c = 0;
        switch (q.sort) {
            case ItemSort::PriceDescending: c = opt(ra.price, rb.price, true); break;
            case ItemSort::PriceAscending: c = opt(ra.price, rb.price, false); break;
            case ItemSort::WeightDescending: c = opt(ra.weight, rb.weight, true); break;
            case ItemSort::Category: c = ra.category == rb.category ? 0 : (ra.category < rb.category ? -1 : 1); break;
            case ItemSort::Name: break;
        }
        if (c != 0) return c < 0;
        if (names[a] != names[b]) return names[a] < names[b];
        return ra.id < rb.id;
    };
    std::stable_sort(hits.begin(), hits.end(), [&](std::uint32_t a, std::uint32_t b) {
        if (rank[a] != rank[b]) return rank[a] < rank[b];
        return key_cmp(a, b);
    });
    return hits;
}

}  // namespace kt::items
