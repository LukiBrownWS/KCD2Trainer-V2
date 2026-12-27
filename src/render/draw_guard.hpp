// A per-section error boundary for ImGui drawing. ESP-1: one page that throws, or one bad overlay
// frame, must not take the whole overlay down. draw_in_boundary() runs `body` between an ImGui stack
// snapshot and, on a throw, an ImGui stack recovery (ErrorRecovery, 1.91.9), so a failing section
// leaves no half-open window / unbalanced id or table stack behind - and never lets the exception
// reach DrawLatch (dx12_hook), which would otherwise switch ALL drawing (menu, ESP, crosshair) off
// until the game restarts. DrawLatch stays as the last boundary for the renderer's own failures.
#pragma once
#include <functional>
#include <string>

namespace kt::render {

// Draws `body` inside an ImGui error boundary. Returns "" on success, or the exception's reason.
// Must be called between ImGui::NewFrame() and ImGui::Render(); the ImGui stacks are rewound to the
// state they had when this call began, so drawing can safely continue afterwards.
std::string draw_in_boundary(const std::function<void()>& body);

}  // namespace kt::render
