#include "render/esp_view.hpp"

#include "render/status_label.hpp"

#include <algorithm>
#include <cmath>

namespace kt::render {
namespace {
struct Kind {
    char letter;
    const char* option;  // "<option>.colour" is its colour
    const char* label;   // when there is no better name
    double height;       // metres; the box is drawn for living things only
    double aspect;       // width / height
};
constexpr Kind kKinds[] = {
    {'p', "esp.people", "Człowiek", 1.8, 0.45},   {'w', "esp.predators", "Drapieżnik", 0.9, 1.4},
    {'a', "esp.animals", "Zwierzę", 0.9, 1.2},    {'h', "esp.horses", "Koń", 1.9, 1.1},
    {'c', "loot.chests", "Skrzynia", 0.5, 0},     {'b', "loot.bodies", "Ciało", 0.3, 0},
    {'i', "loot.items", "Przedmiot", 0.1, 0},     {'g', "loot.herbs", "Zioło", 0.3, 0},
    {'l', "loot.locks", "Zamknięte", 0.8, 0},     {'d', "loot.doors", "Drzwi", 1.0, 0},
};
const Kind* find_kind(char c) {
    for (const Kind& k : kKinds)
        if (k.letter == c) return &k;
    return nullptr;
}
}  // namespace

EspRequest esp_request(const LiveOptions& o) {
    EspRequest r;
    const bool actors = o.on("esp.enabled"), loot = o.on("loot.enabled");
    for (const Kind& k : kKinds)
        if (((k.aspect > 0 ? actors : loot) && o.on(k.option)) || (k.letter == 'g' && o.on("herbs.enabled"))) r.kinds += k.letter;
    if (r.kinds.empty()) return r;
    if (actors) {
        r.actor_range = o.get("esp.max_distance");
        r.walls = o.on("esp.wall_check");
    }
    if (loot) r.loot_range = o.get("loot.range");
    if (loot && o.on("loot.herbs")) r.herb_range = r.loot_range;
    if (o.on("herbs.enabled")) r.herb_range = std::max(r.herb_range, o.get("herbs.range"));
    return r;
}

std::vector<EspMark> build_esp_marks(const EspFrame& frame, const LiveOptions& o, double width, double height,
                                     const std::function<std::string(const std::string&)>& item_name) {
    std::vector<EspMark> out;
    if (!frame.valid || !frame.entities) return out;
    const bool actors = o.on("esp.enabled"), loot = o.on("loot.enabled");
    for (const EspEntity& e : *frame.entities) {
        const Kind* k = find_kind(e.kind);
        if (!k) continue;
        const bool living = k->aspect > 0, far_herb = e.kind == 'g' && o.on("herbs.enabled");
        if (!far_herb && (!o.on(k->option) || !(living ? actors : loot))) continue;
        if (e.kind == 'g' && o.on("herb.hide." + e.name)) continue;
        if (e.has('x') && !o.on(living ? "esp.hidden" : "loot.hidden")) continue;
        if (!living) {
            if (e.has('s') && o.on("loot.legal_only")) continue;
            if (e.has('u') && o.on("loot.pickable_only")) continue;
            if (e.has('o') && o.on("loot.hide_searched")) continue;
            if (e.has('e') && o.on("loot.hide_empty")) continue;
        }
        const Vec3& c = frame.camera.pos;
        const double d = std::sqrt((e.pos.x - c.x) * (e.pos.x - c.x) + (e.pos.y - c.y) * (e.pos.y - c.y) +
                                   (e.pos.z - c.z) * (e.pos.z - c.z));
        double fx, fy, hx, hy;
        if (!project(frame.camera, e.pos, width, height, fx, fy) ||
            !project(frame.camera, {e.pos.x, e.pos.y, e.pos.z + k->height}, width, height, hx, hy))
            continue;
        EspMark m;
        m.colour = static_cast<std::uint32_t>(o.get(std::string(k->option) + ".colour"));
        if (living) {
            if (e.has('f') && o.on("esp.relations")) m.colour = static_cast<std::uint32_t>(o.get("esp.enemy.colour"));
            m.dim = e.has('n') && o.on("esp.wall_check");
            m.snapline = o.on("esp.snapline");
            const double h = std::fabs(fy - hy), w = h * k->aspect;
            m.has_box = o.on("esp.box");
            m.x0 = fx - w / 2, m.x1 = fx + w / 2, m.y0 = hy, m.y1 = fy;
        }
        m.x = fx;
        m.y = living ? fy : hy;
        if (m.x < -200 || m.x > width + 200 || m.y < -200 || m.y > height + 200) continue;
        if (o.on(living ? "esp.name" : "loot.names")) {
            const bool item = e.kind == 'i' || e.kind == 'g';
            m.text = item && item_name ? item_name(e.name) : std::string();
            if (m.text.empty()) m.text = living && !e.name.empty() ? e.name : k->label;
        }
        if (o.on(living ? "esp.distance" : "loot.distance"))
            m.text += (m.text.empty() ? "" : "  ") + std::to_string(static_cast<int>(std::lround(d))) + " m";
        if (!living && e.has('s') && o.on("loot.mark_stealing")) m.warning = "kradzież";
        // overlay draws a dot only for a mark without a box at a single point (loot); a living one with
        // every style switched off would draw nothing and must not be counted as on screen
        const bool dot = !m.has_box && m.y0 == m.y1;
        if (!m.has_box && !dot && !m.snapline && m.text.empty() && m.warning.empty()) continue;
        out.push_back(std::move(m));
    }
    return out;
}

namespace {
std::string objects(std::size_t n) {
    const std::size_t tens = n % 100, ones = n % 10;
    const char* word = n == 1                                                  ? "obiekt"
                       : (ones >= 2 && ones <= 4 && (tens < 12 || tens > 14)) ? "obiekty"
                                                                               : "obiektów";
    return std::to_string(n) + " " + word;
}
std::string metres(double v) { return std::to_string(static_cast<long long>(std::lround(v))) + " m"; }
}  // namespace

std::string esp_status_text(bool has_source, const std::string& reason, const EspRequest& request, const EspFrame& frame,
                            std::size_t drawn) {
    if (!request.any()) return {};
    // Drawn over the game: only the short status, one word when unavailable. The reason is in trainer.log.
    if (!has_source || !reason.empty()) return std::string("ESP ") + kUnavailableLabel;
    if (!frame.valid) return "ESP: czekam na dane z gry (brak aktualnego odczytu kamery – np. menu, wczytywanie albo gra nie odpowiada)";
    if (!frame.entities) return "ESP: kamera odczytana, lista obiektów jeszcze nie gotowa";
    const std::size_t total = frame.entities->size();
    if (total == 0) {
        std::string range;
        if (request.actor_range > 0) range += "postacie " + metres(request.actor_range);
        if (request.loot_range > 0) range += (range.empty() ? "" : ", ") + std::string("łupy ") + metres(request.loot_range);
        if (request.herb_range > 0) range += (range.empty() ? "" : ", ") + std::string("zioła ") + metres(request.herb_range);
        return "ESP: 0 obiektów – gra nie zwróciła nic w zasięgu" + (range.empty() ? std::string() : " (" + range + ")");
    }
    std::string s = "ESP: " + objects(total) + " od gry, " + std::to_string(drawn) + " na ekranie";
    if (drawn == 0) s += " – pozostałe są poza ekranem albo odfiltrowane opcjami";
    return s;
}

}  // namespace kt::render
