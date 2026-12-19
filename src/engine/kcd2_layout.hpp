// KCD2 engine layout used by the trainer.
//
// Offsets, vtable slots and byte signatures below come from KCD2Tools by Quang Trinh (tkhquang),
// MIT License (https://github.com/tkhquang/KCD2Tools). They are documented there as identical on the
// Steam 1.5.6, GOG 1.5 and Game Pass builds of WHGame.dll. Every use is validated at runtime: a
// pointer must point at an object whose vtable is the one found through RTTI, otherwise the
// feature stays off.
//
// Porting note (KCD2Trainer-V2 Stage 1, Task 2): copied verbatim from KCD2Trainer-SP. Passing the
// ported test_engine.cpp suite (synthetic fixtures) proves this port is byte-identical to v1's
// already-tested code - it is not, on its own, proof these offsets/signatures match any
// particular real build of the game. See KCD2Trainer-SP/CLAUDE.md: "No feature has been verified
// in the real game." The quorum voting (vote_genv), validate_genv, the scan_genv_structural
// fallback, and the version/build checks in install_check.hpp (is_pe64/pe_image_size/same_build,
// ported in Task 3) are kept exactly as they are for that reason: they are what turns a
// wrong-version game, or a moved signature, into a clean, detected failure instead of a wrong read.
#pragma once

#include <cstddef>

namespace kt::layout {

inline constexpr const wchar_t* kGameModule = L"WHGame.dll";
inline constexpr const wchar_t* kGameProcess = L"KingdomCome.exe";

// MSVC RTTI type names.
inline constexpr const char* kRttiScriptSystem = ".?AVCScriptSystem@@";
inline constexpr const char* kRttiConsole = ".?AVCXConsole@@";
inline constexpr const char* kRttiCharacterManager = ".?AVCharacterManager@@";
// The class RegisterString creates; the reply channel's slots below are only valid for it.
inline constexpr const char* kRttiStringCVar = ".?AVCXConsoleVariableString@@";
inline constexpr const char* kRttiSystem = ".?AVCSystem@@";

// SSystemGlobalEnvironment members.
inline constexpr std::ptrdiff_t kGenvScriptSystem = 0x28;
inline constexpr std::ptrdiff_t kGenvConsole = 0xA8;
inline constexpr std::ptrdiff_t kGenvSystem = 0xC0;

// Slots 2, 5, 6, 9 and 23 below, and the System.SetCVar script bind (which reaches the CVar through console
// slot 23 and ICVar slot 9), were checked by disassembling the Game Pass 1.5.6 WHGame.dll (build of 22 Jun 2026,
// release_1_5_1308617_42). That is a read of the file, not a run in the game.
// CScriptSystem::ExecuteBuffer(const char* buffer, size_t size, const char* description, IScriptTable* env).
inline constexpr std::size_t kScriptExecuteBufferSlot = 6;
// CXConsole slots.
inline constexpr std::size_t kConsoleRegisterStringSlot = 2;  // (name, value, flags, help, on_change)
inline constexpr std::size_t kConsoleGetCVarSlot = 23;        // (name) -> ICVar*
inline constexpr std::size_t kConsoleExecuteStringSlot = 35;  // (command, silent, deferred)
// ICVar slots of CXConsoleVariableString: GetString is `mov rax,[rcx+0x48]; ret`, Set(const char*) asks the
// console's OnBeforeVarChange (slot 74) before it stores the value.
inline constexpr std::size_t kCVarGetStringSlot = 5;
inline constexpr std::size_t kCVarSetStringSlot = 9;
// CharacterManager::Update(bool paused), called once per frame on the main thread by CSystem::Update.
inline constexpr std::size_t kCharacterManagerUpdateSlot = 18;

// gEnv: RIP-relative loads of the static SSystemGlobalEnvironment (displacement at +3, length 7).
inline constexpr const char* kGenvPatterns[] = {
    "48 8B 0D ?? ?? ?? ?? 48 8B 01 FF 50 ?? 48 8D 94 24 F0 05 00 00",
    "48 8B C8 FF D2 | 48 8B 0D ?? ?? ?? ?? 48 85 C9 [2-6] 48 8B 01 33 D2",
    "48 8D 05 ?? ?? ?? ?? 48 89 0F 4C 8D 67 ??",
};

// CharacterManager::Update entry (P1) and its body 0x1A bytes in (P2).
inline constexpr const char* kCharacterManagerUpdateP1 =
    "48 8B C4 48 89 58 08 48 89 68 18 56 57 41 56 48 81 EC ?? ?? ?? ?? 0F 29 70 D8 8A DA 0F 29 78 C8 "
    "48 8B F9 88 15 ?? ?? ?? ?? E8";
inline constexpr const char* kCharacterManagerUpdateP2 =
    "8A DA 0F 29 78 C8 48 8B F9 88 15 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B 0D ?? "
    "?? ?? ?? FF 47 70 C7 05 ?? ?? ?? ?? 00 00 80 41";
inline constexpr std::ptrdiff_t kCharacterManagerUpdateP2Back = 0x1A;

}  // namespace kt::layout
