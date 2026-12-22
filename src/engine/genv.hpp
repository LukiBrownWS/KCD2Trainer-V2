// Locating SSystemGlobalEnvironment (gEnv) inside WHGame.dll and the engine objects it holds.
#pragma once

#include <cstdint>
#include <string>

#include "engine/memory.hpp"
#include "engine/pe_image.hpp"

namespace kt {

struct EngineVtables {
    std::uintptr_t script_system = 0;
    std::uintptr_t console = 0;
    std::uintptr_t character_manager = 0;
    std::uintptr_t string_cvar = 0;  // CXConsoleVariableString: the class of the reply channel
};

struct GenvVote {
    std::uintptr_t address = 0;
    int votes = 0;     // candidates that agree on the address
    int resolved = 0;  // candidates that matched exactly once
};

EngineVtables find_engine_vtables(const ImageView& image);

// 2-of-3 quorum over the RIP-relative gEnv loads. address 0 when fewer than two agree.
GenvVote vote_genv(const ImageView& image);

// gEnv is right when its script system and console members point at objects carrying the
// RTTI-resolved vtables. Both members are null early in the boot; callers retry.
bool validate_genv(std::uintptr_t genv, const EngineVtables& vtables, const MemoryReader& memory);
// Why validate_genv() said no, member by member: "ok", "not set yet" (null) or "vtable mismatch".
std::string describe_genv_members(std::uintptr_t genv, const EngineVtables& vtables, const MemoryReader& memory);

// Fallback when the signatures moved: scans writable sections for a structure that validates.
std::uintptr_t scan_genv_structural(const ImageView& image, const EngineVtables& vtables, const MemoryReader& memory);

// CharacterManager::Update address from its signatures (P1 entry or P2 body - 0x1A), 0 if neither
// matches exactly once.
std::uintptr_t find_character_manager_update(const ImageView& image);

}  // namespace kt
