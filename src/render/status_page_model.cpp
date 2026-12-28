#include "render/status_page_model.hpp"

namespace kt::render {
namespace {

// The trainer's own operational state - not the renderer's internals. One plain word; the frame counter and
// the "Renderer D3D12 ..." technical line are gone (UI-3).
const char* trainer_state_word(RendererStatus status) {
    switch (status) {
        case RendererStatus::Active: return "działa";
        case RendererStatus::Error: return "błąd";
        case RendererStatus::NotImplemented: break;
    }
    return "uruchamianie…";
}

// One short line naming the session. KCD:MP sessions name the game; the client build is added when it is
// known. No companion, no server data, no "Single Player"/"Multiplayer" mode wording (one program, D21).
std::string session_line(const MultiplayerState* mp) {
    if (!mp || !mp->is_multiplayer) return "Sesja: gra podstawowa";
    std::string s = "Sesja: KCD:MP";
    if (!mp->client_version.empty()) s += " " + mp->client_version;
    return s;
}

}  // namespace

std::vector<std::string> status_page_lines(const char* version, RendererStatus status, const MultiplayerState* mp) {
    return {std::string("Wersja: ") + (version ? version : "?"),
            std::string("Stan trainera: ") + trainer_state_word(status),
            session_line(mp)};
}

}  // namespace kt::render
