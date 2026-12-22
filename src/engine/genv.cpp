#include "engine/genv.hpp"

#include <cstdio>

#include <map>

#include "engine/kcd2_layout.hpp"
#include "engine/pattern.hpp"
#include "engine/rtti.hpp"

namespace kt {

EngineVtables find_engine_vtables(const ImageView& image) {
    EngineVtables v;
    v.script_system = find_vtable_by_rtti(image, layout::kRttiScriptSystem);
    v.console = find_vtable_by_rtti(image, layout::kRttiConsole);
    v.character_manager = find_vtable_by_rtti(image, layout::kRttiCharacterManager);
    v.string_cvar = find_vtable_by_rtti(image, layout::kRttiStringCVar);
    return v;
}

GenvVote vote_genv(const ImageView& image) {
    std::map<std::uintptr_t, int> tally;
    GenvVote vote;
    for (const char* text : layout::kGenvPatterns) {
        auto pattern = parse_pattern(text);
        if (!pattern) continue;
        auto hits = find_in_code(image, *pattern, 2);
        if (hits.size() != 1) continue;  // a rung must match exactly once
        auto target = rip_target(image, hits[0], 3, 7);
        if (!target || !image.contains(*target, 0x100)) continue;
        const Section* s = image.section_of(*target);
        if (!s || s->exec) continue;
        ++vote.resolved;
        ++tally[*target];
    }
    for (const auto& [address, count] : tally) {
        if (count > vote.votes) {
            vote.votes = count;
            vote.address = address;
        }
    }
    if (vote.votes < 2) vote.address = 0;
    return vote;
}

bool validate_genv(std::uintptr_t genv, const EngineVtables& vtables, const MemoryReader& memory) {
    if (!genv || !vtables.script_system || !vtables.console) return false;
    const std::uintptr_t scripts = memory.read_ptr(genv + layout::kGenvScriptSystem);
    const std::uintptr_t console = memory.read_ptr(genv + layout::kGenvConsole);
    return scripts && console && memory.object_vtable(scripts) == vtables.script_system &&
           memory.object_vtable(console) == vtables.console;
}

std::string describe_genv_members(std::uintptr_t genv, const EngineVtables& vtables, const MemoryReader& memory) {
    auto one = [&](std::size_t offset, std::uintptr_t expected_vtable) -> const char* {
        const std::uintptr_t obj = memory.read_ptr(genv + offset);
        if (!obj) return "not set yet";
        return memory.object_vtable(obj) == expected_vtable ? "ok" : "vtable mismatch";
    };
    char head[96];
    std::string out;
    std::snprintf(head, sizeof(head), "script system (gEnv+0x%zx): ", static_cast<std::size_t>(layout::kGenvScriptSystem));
    out += head;
    out += one(layout::kGenvScriptSystem, vtables.script_system);
    std::snprintf(head, sizeof(head), "; console (gEnv+0x%zx): ", static_cast<std::size_t>(layout::kGenvConsole));
    out += head;
    out += one(layout::kGenvConsole, vtables.console);
    return out;
}

std::uintptr_t scan_genv_structural(const ImageView& image, const EngineVtables& vtables, const MemoryReader& memory) {
    if (!vtables.script_system || !vtables.console) return 0;
    for (const Section& s : image.sections) {
        if (!s.write || s.exec || s.size < layout::kGenvConsole + 8) continue;
        for (std::uintptr_t a = s.start; a + layout::kGenvConsole + 8 <= s.start + s.size; a += 8) {
            std::uint64_t scripts = 0;
            if (!image.read(a + layout::kGenvScriptSystem, scripts) || !scripts) continue;
            if (memory.object_vtable(scripts) != vtables.script_system) continue;
            if (validate_genv(a, vtables, memory)) return a;
        }
    }
    return 0;
}

std::uintptr_t find_character_manager_update(const ImageView& image) {
    if (auto p1 = parse_pattern(layout::kCharacterManagerUpdateP1)) {
        auto hits = find_in_code(image, *p1, 2);
        if (hits.size() == 1) return hits[0];
    }
    if (auto p2 = parse_pattern(layout::kCharacterManagerUpdateP2)) {
        auto hits = find_in_code(image, *p2, 2);
        if (hits.size() == 1) return hits[0] - static_cast<std::uintptr_t>(layout::kCharacterManagerUpdateP2Back);
    }
    return 0;
}

}  // namespace kt
