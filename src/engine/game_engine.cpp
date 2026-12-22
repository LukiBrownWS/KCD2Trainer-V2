#include "engine/game_engine.hpp"

#include <psapi.h>

#include <cstring>

#include "core/log.hpp"
#include "engine/kcd2_layout.hpp"
#include "engine/rtti.hpp"

namespace kt {
namespace {

template <class R, class... A>
R vcall(std::uintptr_t object, std::size_t slot, A... args) {
    auto vtable = *reinterpret_cast<std::uintptr_t* const*>(object);
    using Fn = R (*)(std::uintptr_t, A...);
    return reinterpret_cast<Fn>(vtable[slot])(object, args...);
}

std::string hex(std::uintptr_t v) {
    char b[32];
    std::snprintf(b, sizeof(b), "0x%llx", static_cast<unsigned long long>(v));
    return b;
}

// The console keeps the name and help pointers it is given, so they must never be freed - same
// requirement and same fix as KCD2Trainer-SP's src/trainer/core/game.cpp.
const char* leak_copy(const char* s) {
    std::size_t n = std::strlen(s) + 1;
    char* p = static_cast<char*>(HeapAlloc(GetProcessHeap(), 0, n));
    if (p) std::memcpy(p, s, n);
    return p;
}

}  // namespace

void GameEngine::log_on_change(std::string& last, const std::string& line) {
    if (line == last) return;
    last = line;
    log::info(line);
}

bool GameEngine::attach(std::string& why) {
    HMODULE mod = GetModuleHandleW(layout::kGameModule);
    if (!mod) { why = "WHGame.dll not loaded"; return false; }
    MODULEINFO mi{};
    if (!GetModuleInformation(GetCurrentProcess(), mod, &mi, sizeof(mi))) {
        why = "GetModuleInformation failed";
        return false;
    }
    auto base = reinterpret_cast<std::uintptr_t>(mod);
    auto view = parse_pe_image(reinterpret_cast<const std::uint8_t*>(mod), base, mi.SizeOfImage);
    if (!view) { why = "WHGame.dll headers not readable"; return false; }
    image_ = *view;
    vtables_ = find_engine_vtables(image_);
    // Stage 2B MP: attach() is now retried every second for up to minutes (gEnv's members are
    // populated ~25 s after injection under KCD:MP), so these detail lines are logged only when
    // their content changes, not on every attempt.
    log_on_change(last_vtables_log_, "GameEngine: vtables script=" + hex(vtables_.script_system) +
                                         " console=" + hex(vtables_.console) +
                                         " charmgr=" + hex(vtables_.character_manager));
    if (!vtables_.script_system || !vtables_.console) {
        why = "engine classes not found (unsupported game build)";
        return false;
    }

    GenvVote vote = vote_genv(image_);
    log_on_change(last_vote_log_, "GameEngine: gEnv vote address=" + hex(vote.address) +
                                      " votes=" + std::to_string(vote.votes) +
                                      " resolved=" + std::to_string(vote.resolved));
    std::uintptr_t g = 0;
    if (vote.address && validate_genv(vote.address, vtables_, memory_)) g = vote.address;
    if (!g) {
        g = scan_genv_structural(image_, vtables_, memory_);
        if (g) log::info("GameEngine: gEnv from structural scan: " + hex(g));
    }
    if (!g) {
        why = vote.address ? "gEnv found by vote but not initialised yet - " +
                                 describe_genv_members(vote.address, vtables_, memory_)
                           : "gEnv not found or not initialised yet";
        return false;
    }
    genv_ = g;
    cm_update_ = find_character_manager_update(image_);
    log::info("GameEngine: gEnv=" + hex(genv_) + " CharacterManager::Update AOB=" + hex(cm_update_));
    return true;
}

std::uintptr_t GameEngine::script_system() const { return memory_.read_ptr(genv_ + layout::kGenvScriptSystem); }
std::uintptr_t GameEngine::console() const { return memory_.read_ptr(genv_ + layout::kGenvConsole); }

bool GameEngine::exec_lua(const std::string& code, const char* description) {
    std::uintptr_t ss = script_system();
    if (!ss || memory_.object_vtable(ss) != vtables_.script_system) return false;
    return vcall<bool, const char*, std::size_t, const char*, void*>(ss, layout::kScriptExecuteBufferSlot, code.data(),
                                                                       code.size(), description, nullptr);
}

bool GameEngine::ensure_out_cvar() {
    if (out_cvar_) return true;
    if (channel_dead_) return false;
    auto not_yet = [&](const std::string& why) {
        if (why != channel_note_) {
            channel_note_ = why;
            log::info("GameEngine: channel: " + why);
        }
        return false;
    };
    auto broken = [&](const std::string& why) {
        channel_dead_ = true;
        channel_note_ = why;
        log::error("GameEngine: channel: " + why);
        return false;
    };
    const std::uintptr_t con = console();
    if (!con) return not_yet("the console does not exist yet");
    if (memory_.object_vtable(con) != vtables_.console) return not_yet("gEnv's console is not a CXConsole yet");
    if (!vtables_.string_cvar)
        return broken("the string CVar class (CXConsoleVariableString) was not found by RTTI: unsupported game build");

    std::uintptr_t cvar = vcall<std::uintptr_t, const char*>(con, layout::kConsoleGetCVarSlot, "kt_out");
    if (!cvar) {
        cvar = vcall<std::uintptr_t, const char*, const char*, int, const char*, void*>(
            con, layout::kConsoleRegisterStringSlot, leak_copy("kt_out"), "", 0,
            leak_copy("KCD2Trainer-V2 request channel"), nullptr);
        log::info("GameEngine: channel: RegisterString(kt_out) -> " + hex(cvar));
    }
    if (!cvar) return broken("the console returned no CVar for kt_out");
    const std::uintptr_t vt = memory_.object_vtable(cvar);
    if (vt != vtables_.string_cvar)
        return broken("kt_out is an object with vtable " + hex(vt) + ", not a CXConsoleVariableString (" +
                      hex(vtables_.string_cvar) + "): its slots are not called");
    out_cvar_ = cvar;
    log::info("GameEngine: channel: kt_out ready at " + hex(cvar));
    return true;
}

std::string GameEngine::read_out() {
    if (!out_cvar_) return {};
    const char* s = vcall<const char*>(out_cvar_, layout::kCVarGetStringSlot);
    return s ? std::string(s) : std::string();
}

void GameEngine::write_out(const char* text) {
    if (out_cvar_) vcall<void, const char*>(out_cvar_, layout::kCVarSetStringSlot, text);
}

}  // namespace kt
