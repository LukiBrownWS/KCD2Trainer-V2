// Access to the running game's engine objects: WHGame.dll, gEnv, and the script/console bridge
// used to read real player data through the game's own Lua runtime. Ported from
// KCD2Trainer-SP's src/trainer/core/game.cpp (its script/console/channel methods only - not its
// window-finding, which V2 does not need the same way: the game window is already known through
// the hooked swap chain). Every call into the engine must happen on the game's main thread - see
// tick_hook.hpp.
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>

#include "engine/genv.hpp"
#include "engine/memory.hpp"
#include "engine/pe_image.hpp"
#include "engine/script_channel.hpp"

namespace kt {

class GameEngine final : public IScriptChannel {
public:
    explicit GameEngine(const MemoryReader& memory = process_memory()) : memory_(memory) {}

    // Locates WHGame.dll, its engine vtables and gEnv. False and `why` set on any failure.
    bool attach(std::string& why);
    bool attached() const { return genv_ != 0; }

    const EngineVtables& vtables() const { return vtables_; }
    const ImageView& image() const { return image_; }
    // CharacterManager::Update's real entry address (found by AOB, independent of what the vtable
    // slot currently holds) - tick_hook.hpp's install() compares the two before patching anything.
    std::uintptr_t character_manager_update() const { return cm_update_; }

    bool ensure_out_cvar() override;
    bool exec_lua(const std::string& code, const char* description) override;
    std::string read_out() override;
    void write_out(const char* text) override;

    bool channel_dead() const { return channel_dead_; }
    const std::string& channel_note() const { return channel_note_; }

private:
    std::uintptr_t script_system() const;
    std::uintptr_t console() const;

    const MemoryReader& memory_;
    ImageView image_;
    EngineVtables vtables_;
    std::uintptr_t genv_ = 0;
    std::uintptr_t cm_update_ = 0;
    std::uintptr_t out_cvar_ = 0;
    bool channel_dead_ = false;  // the CVar exists but is not the class the slots were written for
    void log_on_change(std::string& last, const std::string& line);
    std::string last_vtables_log_, last_vote_log_;  // attach() detail lines, logged on change only
    std::string channel_note_;  // last reason logged, so a per-frame retry does not repeat it
};

}  // namespace kt
