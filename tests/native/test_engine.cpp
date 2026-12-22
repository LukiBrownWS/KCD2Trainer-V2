#include "engine/genv.hpp"
#include "engine/kcd2_layout.hpp"
#include "engine/pattern.hpp"
#include "engine/rtti.hpp"
#include "synthetic_image.hpp"
#include "test.hpp"

using namespace kt;
using kt_test::SyntheticImage;

TEST(pattern_parses_bytes_wildcards_gaps_marker) {
    auto p = parse_pattern("48 8B C8 FF D2 | 48 8B 0D ?? ?? ?? ?? 48 85 C9 [2-6] 48 8B 01 33 D2");
    CHECK(p.has_value());
    CHECK_EQ(p->min_length, std::size_t(5 + 7 + 3 + 2 + 5));
    CHECK(!parse_pattern("4").has_value());
    CHECK(!parse_pattern("48 [3-1] 8B").has_value());
    CHECK(!parse_pattern("| 48 | 8B").has_value());
}

TEST(pattern_finds_marker_with_variable_gap) {
    auto p = parse_pattern("AA | BB ?? [1-3] CC");
    std::vector<std::uint8_t> data = {0x00, 0xAA, 0xBB, 0x11, 0x99, 0x99, 0xCC, 0xAA, 0xBB, 0x22, 0x99, 0xCC};
    auto hits = find_pattern(data.data(), data.size(), *p, 8);
    CHECK_EQ(hits.size(), std::size_t(2));
    CHECK_EQ(hits[0], std::size_t(2));  // marker sits on BB
    CHECK_EQ(hits[1], std::size_t(8));
}

TEST(rip_target_resolves_displacement) {
    SyntheticImage img;
    img.put_bytes(SyntheticImage::kText, {0x48, 0x8B, 0x0D});
    img.put32(SyntheticImage::kText + 3, 0x100);
    auto view = img.view();
    auto t = rip_target(view, SyntheticImage::kBase + SyntheticImage::kText, 3, 7);
    CHECK(t.has_value());
    CHECK_EQ(*t, SyntheticImage::kBase + SyntheticImage::kText + 7 + 0x100);
}

TEST(rtti_finds_primary_vtable) {
    SyntheticImage img;
    const auto vt = img.add_class(".?AVCScriptSystem@@", SyntheticImage::kData + 0x100, SyntheticImage::kRdata + 0x100,
                                  SyntheticImage::kRdata + 0x200, SyntheticImage::kText + 0x10);
    auto view = img.view();
    CHECK_EQ(find_vtable_by_rtti(view, ".?AVCScriptSystem@@"), vt);
    CHECK_EQ(find_vtable_by_rtti(view, ".?AVCXConsole@@"), std::uintptr_t(0));
}

TEST(engine_vtables_include_the_string_cvar_class_of_the_reply_channel) {
    SyntheticImage img;
    EngineVtables none = find_engine_vtables(img.view());
    CHECK_EQ(none.string_cvar, std::uintptr_t(0));
    const auto vt = img.add_class(layout::kRttiStringCVar, SyntheticImage::kData + 0x500, SyntheticImage::kRdata + 0x600,
                                  SyntheticImage::kRdata + 0x700, SyntheticImage::kText + 0x30);
    EngineVtables v = find_engine_vtables(img.view());
    CHECK_EQ(v.string_cvar, vt);
    CHECK_EQ(v.script_system, std::uintptr_t(0));  // the other classes are not mistaken for it
}

TEST(rtti_rejects_vtable_whose_first_slot_is_not_code) {
    SyntheticImage img;
    img.add_class(".?AVCXConsole@@", SyntheticImage::kData + 0x300, SyntheticImage::kRdata + 0x400,
                  SyntheticImage::kRdata + 0x500, SyntheticImage::kData + 0x10);  // slot 0 in .data
    CHECK_EQ(find_vtable_by_rtti(img.view(), ".?AVCXConsole@@"), std::uintptr_t(0));
}

namespace {

// Writes `mov rcx,[rip+X]` style loads for gEnv candidates 1 and 3 pointing at genv_rva.
void emit_genv_loads(SyntheticImage& img, std::uint32_t genv_rva, bool with_third) {
    const std::uint32_t p1 = SyntheticImage::kText + 0x400;
    img.put_bytes(p1, {0x48, 0x8B, 0x0D, 0, 0, 0, 0, 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x10, 0x48, 0x8D, 0x94, 0x24, 0xF0,
                       0x05, 0x00, 0x00});
    img.put32(p1 + 3, genv_rva - (p1 + 7));
    if (with_third) {
        const std::uint32_t p3 = SyntheticImage::kText + 0x800;
        img.put_bytes(p3, {0x48, 0x8D, 0x05, 0, 0, 0, 0, 0x48, 0x89, 0x0F, 0x4C, 0x8D, 0x67, 0x08});
        img.put32(p3 + 3, genv_rva - (p3 + 7));
    }
}

struct Engine {
    SyntheticImage img;
    kt_test::FakeMemory memory;
    EngineVtables vt;
    std::uint32_t genv_rva = SyntheticImage::kData + 0x2000;
    static constexpr std::uintptr_t kHeap = 0x7000'0000ull;

    explicit Engine(bool third_load = true) {
        vt.script_system = img.add_class(layout::kRttiScriptSystem, SyntheticImage::kData + 0x100,
                                         SyntheticImage::kRdata + 0x100, SyntheticImage::kRdata + 0x200,
                                         SyntheticImage::kText + 0x10);
        vt.console = img.add_class(layout::kRttiConsole, SyntheticImage::kData + 0x300, SyntheticImage::kRdata + 0x400,
                                   SyntheticImage::kRdata + 0x500, SyntheticImage::kText + 0x20);
        emit_genv_loads(img, genv_rva, third_load);
        // Heap objects whose first qword is their vtable.
        memory.regions[kHeap] = std::vector<std::uint8_t>(0x100, 0);
        memory.put64(kHeap, vt.script_system);
        memory.put64(kHeap + 0x80, vt.console);
        img.put64(genv_rva + layout::kGenvScriptSystem, kHeap);
        img.put64(genv_rva + layout::kGenvConsole, kHeap + 0x80);
        memory.regions[SyntheticImage::kBase] = img.bytes;
    }
};

}  // namespace

TEST(genv_quorum_and_validation) {
    Engine e;
    auto view = e.img.view();
    auto vote = vote_genv(view);
    CHECK_EQ(vote.votes, 2);
    CHECK_EQ(vote.address, SyntheticImage::kBase + e.genv_rva);
    CHECK(validate_genv(vote.address, e.vt, e.memory));
    CHECK_EQ(find_engine_vtables(view).script_system, e.vt.script_system);
}

TEST(genv_single_vote_is_not_enough) {
    Engine e(false);
    auto vote = vote_genv(e.img.view());
    CHECK_EQ(vote.address, std::uintptr_t(0));
    CHECK_EQ(vote.resolved, 1);
}

TEST(genv_validation_fails_on_wrong_vtable) {
    Engine e;
    e.memory.put64(Engine::kHeap, e.vt.console);  // script system object carries the console vtable
    CHECK(!validate_genv(SyntheticImage::kBase + e.genv_rva, e.vt, e.memory));
}

TEST(genv_structural_fallback_finds_struct) {
    Engine e(false);
    auto view = e.img.view();
    CHECK_EQ(scan_genv_structural(view, e.vt, e.memory), SyntheticImage::kBase + e.genv_rva);
}

TEST(character_manager_update_by_p2_body) {
    SyntheticImage img;
    const std::uint32_t fn = SyntheticImage::kText + 0x2000;
    // P2 sits 0x1A bytes into the function.
    img.put_bytes(fn + 0x1A, {0x8A, 0xDA, 0x0F, 0x29, 0x78, 0xC8, 0x48, 0x8B, 0xF9, 0x88, 0x15, 1, 2, 3, 4, 0xE8, 1, 2, 3,
                              4, 0x48, 0x8B, 0xC8, 0xE8, 1, 2, 3, 4, 0x48, 0x8B, 0x0D, 1, 2, 3, 4, 0xFF, 0x47, 0x70, 0xC7,
                              0x05, 1, 2, 3, 4, 0x00, 0x00, 0x80, 0x41});
    CHECK_EQ(find_character_manager_update(img.view()), SyntheticImage::kBase + fn);
}

TEST(follow_jumps_through_thunk) {
    SyntheticImage img;
    const std::uint32_t thunk = SyntheticImage::kText + 0x100, target = SyntheticImage::kText + 0x900;
    img.put_bytes(thunk, {0xE9});
    img.put32(thunk + 1, target - (thunk + 5));
    CHECK_EQ(follow_jumps(img.view(), SyntheticImage::kBase + thunk), SyntheticImage::kBase + target);
}

// Stage 2B MP diagnosis: when the vote finds gEnv but validation fails, say WHICH member is not
// ready yet instead of a generic "not found" (the MP test 2026-12-22 could not tell them apart).
TEST(genv_member_description_names_each_member_state) {
    Engine e;
    const std::uintptr_t g = SyntheticImage::kBase + e.genv_rva;
    CHECK_EQ(describe_genv_members(g, e.vt, e.memory),
             std::string("script system (gEnv+0x28): ok; console (gEnv+0xa8): ok"));
    e.memory.put64(Engine::kHeap, e.vt.console);
    CHECK_EQ(describe_genv_members(g, e.vt, e.memory),
             std::string("script system (gEnv+0x28): vtable mismatch; console (gEnv+0xa8): ok"));
    Engine empty;
    empty.img.put64(empty.genv_rva + layout::kGenvScriptSystem, 0);
    empty.img.put64(empty.genv_rva + layout::kGenvConsole, 0);
    empty.memory.regions[SyntheticImage::kBase] = empty.img.bytes;
    CHECK_EQ(describe_genv_members(SyntheticImage::kBase + empty.genv_rva, empty.vt, empty.memory),
             std::string("script system (gEnv+0x28): not set yet; console (gEnv+0xa8): not set yet"));
}
