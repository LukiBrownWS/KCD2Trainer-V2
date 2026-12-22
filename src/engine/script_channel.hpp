// The narrow interface PlayerStatePoller (and later, other Lua-reading features) depends on,
// instead of the concrete GameEngine - so a fake can stand in for the real game in tests, the same
// way FakeDx12Renderer stands in for a real D3D12 device (tests/native/test_dx12_renderer.cpp).
#pragma once
#include <string>

namespace kt {

class IScriptChannel {
public:
    virtual ~IScriptChannel() = default;

    // Registers (once) or finds the "kt_out" reply CVar. False while not yet possible.
    virtual bool ensure_out_cvar() = 0;
    // CScriptSystem::ExecuteBuffer. False if the script system is gone or the call itself fails.
    virtual bool exec_lua(const std::string& code, const char* description) = 0;
    virtual std::string read_out() = 0;
    virtual void write_out(const char* text) = 0;
};

}  // namespace kt
