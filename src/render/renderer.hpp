// The slot Stage 2's real D3D12 Present-hook renderer implements against. KCD2Trainer-SP's overlay
// does not hook D3D12 at all - it draws into its own separate layered Win32 window with a private
// D3D11 device (src/trainer/overlay/overlay.cpp). This interface is what lets V2 swap that approach
// for an actual D3D12 swap-chain hook later without the rest of the code depending on which one is
// live.
#pragma once
#include <string>

namespace kt {

enum class RendererStatus {
    Active,          // hooked into the game's swap chain and drawing
    NotImplemented,  // no renderer backend has been built yet
    Error,           // install/runtime failure or a detected device loss - see unavailable_reason()
};

class IRenderer {
public:
    virtual ~IRenderer() = default;
    virtual RendererStatus status() const = 0;
    // Non-empty whenever status() != Active.
    virtual std::string unavailable_reason() const = 0;
};

// Stage 1 stub: honestly NotImplemented. Stage 2 replaces this with the real D3D12 Present-hook
// renderer without changing IRenderer or any of its callers.
class NullRenderer final : public IRenderer {
public:
    RendererStatus status() const override { return RendererStatus::NotImplemented; }
    std::string unavailable_reason() const override {
        return "native D3D12 Present-hook renderer not yet implemented (planned for Stage 2)";
    }
};

}  // namespace kt
