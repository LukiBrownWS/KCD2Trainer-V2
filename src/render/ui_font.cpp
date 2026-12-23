#include "render/ui_font.hpp"

#include <windows.h>

#include <imgui.h>

#include <string>

#include "core/log.hpp"

namespace kt::render {

void add_ui_font(ImGuiIO& io) {
    // Basic Latin + Latin-1 Supplement + Latin Extended-A (Polish, Czech) + general punctuation + arrows.
    static const ImWchar kRanges[] = {0x0020, 0x017F, 0x2000, 0x206F, 0x2190, 0x2193, 0};
    wchar_t windir[MAX_PATH] = {};
    const UINT n = GetWindowsDirectoryW(windir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        log::warn("ui_font: Windows directory unknown - using ImGui's built-in font (no Polish letters)");
        return;
    }
    const std::wstring wpath = std::wstring(windir, n) + L"\\Fonts\\segoeui.ttf";
    if (GetFileAttributesW(wpath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        log::warn("ui_font: segoeui.ttf not found - using ImGui's built-in font (no Polish letters)");
        return;
    }
    const int len = WideCharToMultiByte(CP_UTF8, 0, wpath.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string path(static_cast<std::size_t>(len > 0 ? len : 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wpath.c_str(), -1, path.data(), len, nullptr, nullptr);
    if (io.Fonts->AddFontFromFileTTF(path.c_str(), 17.0f, nullptr, kRanges)) {
        // the sizes ui_common's small_text() and title_text() use: scaling the 17 px glyphs down loses thin lines
        io.Fonts->AddFontFromFileTTF(path.c_str(), 14.5f, nullptr, kRanges);
        io.Fonts->AddFontFromFileTTF(path.c_str(), 23.0f, nullptr, kRanges);
        log::info("ui_font: Segoe UI loaded (Latin, Latin-1, Latin Extended-A)");
    } else {
        log::warn("ui_font: Segoe UI could not be loaded - using ImGui's built-in font");
        io.Fonts->AddFontDefault();
    }
}

}  // namespace kt::render
