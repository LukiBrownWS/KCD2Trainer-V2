// ESP against a FAKE script channel (not the game).
#include "test.hpp"

#include <cstdio>
#include <cstdlib>

#include "engine/esp_scan.hpp"
#include "render/esp_view.hpp"

using namespace kt;
using namespace kt::render;
namespace {
struct Fake final : IScriptChannel {
    std::string out, reply = "esp|0;0;0;0;1;0;60|11||.", last;
    bool set_up = false;
    int runs = 0;
    bool ensure_out_cvar() override { return true; }
    bool exec_lua(const std::string& c, const char*) override {
        ++runs;
        last = c;
        const bool setup = c.find("KT2ESP = {") != std::string::npos;
        out = setup ? "ready" : set_up ? reply : "no_setup";
        set_up = set_up || setup;
        return true;
    }
    std::string read_out() override { return out; }
    void write_out(const char* t) override { out = t; }
};
const char* kHead = "esp|0;0;0;0;1;0;60|";
bool has(const std::string& s, const char* x) { return s.find(x) != std::string::npos; }
LiveOptions& on(LiveOptions& o, std::initializer_list<const char*> ids) {
    for (const char* id : ids) o.set(id, 1);
    return o;
}
EspFrame frame_of(std::vector<EspEntity> e) {
    EspFrame f;
    f.valid = true;
    f.camera = {{0, 0, 1.7}, {0, 1, 0}, 60};
    f.entities = std::make_shared<const std::vector<EspEntity>>(std::move(e));
    return f;
}
}  // namespace

TEST(projection_centre_sides_and_behind) {
    const Camera c{{0, 0, 0}, {0, 1, 0}, 60};
    double x = 0, y = 0;
    CHECK(project(c, {0, 10, 0}, 1600, 900, x, y) && std::fabs(x - 800) < 1e-6 && std::fabs(y - 450) < 1e-6);
    CHECK(project(c, {1, 10, 1}, 1600, 900, x, y) && x > 800 && y < 450);  // right of and above the view
    CHECK(!project(c, {0, -10, 0}, 1600, 900, x, y));
    CHECK(!project({}, {0, 10, 0}, 1600, 900, x, y));
    // the top edge is half the vertical field of view away
    CHECK(project(c, {0, 10, 10 * std::tan(3.14159265358979 / 6)}, 1600, 900, x, y) && std::fabs(y) < 1e-6);
}

TEST(esp_part_is_parsed_and_a_cut_reply_is_refused) {
    EspPart p;
    const std::string whole = std::string(kHead) + "10|p;1.5;-2;3;fn;Jan Ptacek~i;4;5;6;;aaaa-1|.";
    CHECK(parse_esp_part(whole, p));
    CHECK(p.first && !p.last && p.entities.size() == 2);
    CHECK(p.entities[0].kind == 'p' && p.entities[0].pos.y == -2 && p.entities[0].has('n') && p.entities[0].name == "Jan Ptacek");
    CHECK_EQ(p.camera.fov, 60.0);
    for (std::size_t n = 0; n < whole.size(); ++n) CHECK(!parse_esp_part(whole.substr(0, n), p));
    CHECK(!parse_esp_part("no_player", p));
}

TEST(esp_scanner_asks_nothing_until_wanted_and_joins_the_parts) {
    Fake g;
    double now = 10;
    EspScanner s(g, [] { return true; });
    s.set_unavailable("");
    s.on_main_tick(now);
    CHECK_EQ(g.runs, 0);
    s.set_request({50, 0, "p", false});
    g.reply = std::string(kHead) + "10|p;1;2;3;;A|.";
    s.on_main_tick(now += 0.02);
    CHECK(s.frame().valid && !s.frame().entities);  // the camera at once, the list when it is whole
    g.reply = std::string(kHead) + "01|p;4;5;6;;B|.";
    s.on_main_tick(now += 0.02);
    CHECK(s.frame().entities && s.frame().entities->size() == 2);
    g.reply = "no_player";
    s.on_main_tick(now += 0.02);
    CHECK(!s.frame().valid);
    g.reply = std::string(kHead) + "01|p;4;5;6;;B|.";  // the tail of a list whose start was not seen
    s.on_main_tick(now += 1);
    CHECK(s.frame().valid && !s.frame().entities);
    s.set_request({});
    CHECK(!s.frame().valid);
}

TEST(esp_scanner_shortens_cut_replies_and_backs_off) {
    Fake g;
    std::vector<std::string> logs;
    EspScanner s(g, [] { return true; }, [&](const std::string& l) { logs.push_back(l); });
    s.set_unavailable("");
    s.set_request({50, 0, "p", false});
    g.reply = std::string(kHead) + "10|p;1;2;3;;A";
    double now = 1;
    s.on_main_tick(now);
    s.on_main_tick(now += 0.02);
    CHECK(has(g.last, ", 1200, "));
    for (int i = 0; i < 60; ++i) s.on_main_tick(now += 0.02);
    CHECK_EQ(logs.size(), 1u);
    const int runs = g.runs;
    s.on_main_tick(now += 0.02);
    CHECK_EQ(g.runs, runs);
}

TEST(esp_scanner_runs_no_lua_in_a_multiplayer_session) {
    Fake g;
    EspScanner s(g, [] { return false; });
    s.set_unavailable("");
    s.set_request({50, 50, "pi", true});
    for (int i = 0; i < 10; ++i) s.on_main_tick(i);
    CHECK_EQ(g.runs, 0);
    CHECK(!s.unavailable_reason().empty() && !s.frame().valid);
}

TEST(esp_scanner_keeps_the_last_frame_through_a_single_bad_reply) {
    // ESP-1: one unparseable frame must not switch the whole feature off - it keeps the last good frame and
    // goes on refreshing.
    Fake g;
    EspScanner s(g, [] { return true; });
    s.set_unavailable("");
    s.set_request({50, 0, "p", false});
    double now = 1;
    g.reply = std::string(kHead) + "11|p;1;2;3;;A|.";
    s.on_main_tick(now += 0.02);
    CHECK(s.frame().valid && s.frame().entities && s.frame().entities->size() == 1);
    g.reply = "garbage, not an esp reply";
    s.on_main_tick(now += 0.02);
    CHECK(s.frame().valid);  // not dropped by a single bad frame
    g.reply = std::string(kHead) + "11|p;4;5;6;;B|.";
    s.on_main_tick(now += 0.02);
    CHECK(s.frame().valid && s.frame().entities && s.frame().entities->size() == 1);  // still refreshing
}

TEST(esp_scanner_recovers_on_its_own_after_the_error_backoff) {
    // ESP-1: a run of errors backs the scanner off and drops the frame, but it recovers by itself once the
    // game answers again - no manual toggle.
    Fake g;
    std::vector<std::string> logs;
    EspScanner s(g, [] { return true; }, [&](const std::string& l) { logs.push_back(l); });
    s.set_unavailable("");
    s.set_request({50, 0, "p", false});
    double now = 1;
    g.reply = std::string(kHead) + "11|p;1;2;3;;A|.";
    s.on_main_tick(now += 0.02);
    CHECK(s.frame().valid);
    g.reply = "still not an esp reply";
    for (int i = 0; i < 40; ++i) s.on_main_tick(now += 0.02);
    CHECK(!s.frame().valid);       // after the cap it drops and backs off
    CHECK_EQ(logs.size(), 1u);     // said so once
    g.reply = std::string(kHead) + "11|p;4;5;6;;B|.";
    s.on_main_tick(now += 6);      // past the 5 s back-off, the game answers again
    CHECK(s.frame().valid && s.frame().entities && s.frame().entities->size() == 1);
}

TEST(esp_scanner_recovers_after_a_save_load_without_a_manual_toggle) {
    // ESP-1: loading a save means "no player" for a moment and wipes the game's Lua state (KT2ESP gone). The
    // scanner drops the stale frame, sets itself up again and resumes - the request is never touched.
    Fake g;
    EspScanner s(g, [] { return true; });
    s.set_unavailable("");
    s.set_request({50, 0, "p", false});
    double now = 1;
    g.reply = std::string(kHead) + "11|p;1;2;3;;A|.";
    s.on_main_tick(now += 0.02);
    CHECK(s.frame().valid);
    g.reply = "no_player";  // the save is loading
    s.on_main_tick(now += 0.02);
    CHECK(!s.frame().valid);
    g.set_up = false;  // the load reset the Lua state: KT2ESP has to be rebuilt
    g.reply = std::string(kHead) + "11|p;7;8;9;;C|.";
    s.on_main_tick(now += 0.3);  // past the 0.25 s pause the no_player reply set
    CHECK(s.frame().valid && s.frame().entities && s.frame().entities->size() == 1);
    CHECK(g.set_up);  // it ran the setup chunk again by itself
}

TEST(esp_request_follows_the_options) {
    LiveOptions o;
    CHECK(!esp_request(o).any());
    on(o, {"loot.enabled"});
    EspRequest r = esp_request(o);
    CHECK(r.kinds == "cbi" && r.loot_range == 60 && r.actor_range == 0);
    on(o, {"esp.enabled", "esp.wall_check"});
    r = esp_request(o);
    CHECK(r.kinds == "pwcbi" && r.actor_range == 150 && r.walls);
}

TEST(esp_marks_follow_the_options) {
    LiveOptions o;
    on(o, {"esp.enabled", "loot.enabled", "loot.herbs"});
    const auto names = [](const std::string& id) { return id == "guid" ? std::string("Szałwia") : std::string(); };
    const EspFrame f = frame_of({{'p', {0, 10, 0}, "f", "Kuno"}, {'p', {0, -10, 0}, "", "z tyłu"}, {'a', {0, 10, 0}, "", "zając"},
                                 {'g', {1, 10, 0}, "", "guid"}, {'c', {2, 10, 0}, "s", "x"}, {'c', {3, 10, 0}, "e", "pusta"}, {'i', {3, 10, 0}, "u", "?"}});
    auto m = build_esp_marks(f, o, 1600, 900, names);
    CHECK_EQ(m.size(), 3u);
    if (m.size() != 3) return;
    CHECK(m[0].text == "Kuno  10 m" && m[0].colour == 0xFF3B30 && m[0].has_box && m[0].y0 < m[0].y1 && m[0].x0 < m[0].x1);
    CHECK(m[1].text == "Szałwia  10 m" && !m[1].has_box && m[1].warning.empty());
    CHECK(has(m[2].text, "Skrzynia") && m[2].warning == "kradzież");
    on(o, {"loot.legal_only"});
    o.set("esp.relations", 0);
    m = build_esp_marks(f, o, 1600, 900, names);
    CHECK(m.size() == 2 && m[0].colour == 0xF2F2F2);
    o.set("esp.enabled", 0);
    o.set("loot.enabled", 0);
    CHECK(build_esp_marks(f, o, 1600, 900, names).empty());
}

TEST(esp_herbs_far_away_work_without_the_loot_esp) {
    LiveOptions o;
    on(o, {"herbs.enabled"});
    const EspRequest r = esp_request(o);
    CHECK(r.kinds == "g" && r.herb_range == 144 && r.loot_range == 0);
    const EspFrame f = frame_of({{'g', {0, 100, 0}, "", "guid"}, {'c', {0, 10, 0}, "", "x"}});
    CHECK_EQ(build_esp_marks(f, o, 1600, 900, nullptr).size(), 1u);
    on(o, {"herb.hide.guid"});
    CHECK(build_esp_marks(f, o, 1600, 900, nullptr).empty());
}

TEST(esp_marks_leave_out_what_would_draw_nothing) {
    LiveOptions o;
    on(o, {"esp.enabled"});
    for (const char* id : {"esp.box", "esp.name", "esp.distance", "esp.snapline"}) o.set(id, 0);
    const EspFrame f = frame_of({{'p', {0, 10, 0}, "", "Kuno"}});
    CHECK(build_esp_marks(f, o, 1600, 900, nullptr).empty());  // nothing visible: not counted as on screen
    o.set("esp.name", 1);
    CHECK_EQ(build_esp_marks(f, o, 1600, 900, nullptr).size(), 1u);
}

TEST(esp_status_counts_objects_and_never_shows_missing_data_as_zero) {
    EspRequest none, req;
    req.kinds = "pw";
    req.actor_range = 150;
    CHECK(esp_status_text(true, "", none, EspFrame{}, 0).empty());  // ESP switched off: nothing to say
    // UI-1: the line drawn over the game says only that the ESP is unavailable; the reason is on the Status page
    const std::string none_provider = esp_status_text(false, "", req, EspFrame{}, 0);
    CHECK(has(none_provider, "niedostępne") && !has(none_provider, "dostawcy"));
    const std::string mp = esp_status_text(true, "to sesja KCD:MP", req, EspFrame{}, 0);
    CHECK(has(mp, "niedostępne") && !has(mp, "KCD:MP"));
    const std::string wait = esp_status_text(true, "", req, EspFrame{}, 0);
    CHECK(has(wait, "czekam") && !has(wait, "0 obiekt"));
    EspFrame cam;
    cam.valid = true;
    const std::string list = esp_status_text(true, "", req, cam, 0);
    CHECK(has(list, "lista") && !has(list, "0 obiekt"));
    const std::string empty = esp_status_text(true, "", req, frame_of({}), 0);
    CHECK(has(empty, "0 obiektów") && has(empty, "150 m"));
    const std::string some =
        esp_status_text(true, "", req, frame_of({{'p', {0, 10, 0}, "", "a"}, {'p', {0, -10, 0}, "", "b"}}), 1);
    CHECK(has(some, "2 obiekty") && has(some, "1 na ekranie"));
    const std::string off = esp_status_text(true, "", req, frame_of({{'p', {0, -10, 0}, "", "b"}}), 0);
    CHECK(has(off, "1 obiekt ") && has(off, "poza ekranem"));
    const std::string many = esp_status_text(true, "", req, frame_of(std::vector<EspEntity>(12, EspEntity{'p', {0, 10, 0}, "", "x"})), 12);
    CHECK(has(many, "12 obiektów"));
}

TEST(esp_dump_chunks_when_requested) {
    const char* dir = std::getenv("KT_DUMP_SP_GRANT");
    if (!dir || !*dir) SKIP("needs KT_DUMP_SP_GRANT=<folder> (scripts/test.sh sets it)");
    const auto dump = [dir](const char* name, const std::string& code) {
        std::FILE* f = std::fopen((std::string(dir) + "/" + name).c_str(), "wb");
        CHECK(f != nullptr);
        if (!f) return;
        std::fwrite(code.data(), 1, code.size(), f);
        std::fclose(f);
    };
    dump("esp_setup.lua", build_esp_setup_chunk());
    dump("esp_frame.lua", build_esp_frame_chunk({100, 50, "pwahcbigld", true, 50}, 77, 120));
}
