// What the ESP shows, read through the game's own Lua API on the main thread. Single Player only: in a
// KCD:MP session no client script runs (DECISIONS.md D7) and other players are never shown.
//
// The game's Lua state keeps the scanner (KT2ESP): it looks around once a second, remembers what it found
// and reports the camera plus one part of the list every frame, so no single reply gets long.
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "engine/script_channel.hpp"
#include "contracts/availability.hpp"
#include "contracts/esp.hpp"

namespace kt {

std::string build_esp_setup_chunk();
std::string build_esp_frame_chunk(const EspRequest& r, double now, int part_bytes);

struct EspPart {
    Camera camera;
    bool first = false, last = false;
    std::vector<EspEntity> entities;
};
// False when `reply` is not a complete part (a reply cut short lacks its end mark).
bool parse_esp_part(const std::string& reply, EspPart& out);

// The optional Lua provider of IEspSource.
class EspScanner final : public IEspSource {
public:
    EspScanner(IScriptChannel& channel, std::function<bool()> scripts_allowed,
               std::function<void(const std::string&)> log = nullptr);
    void set_unavailable(std::string reason);  // this feature's own failure ("" = no own failure)
    // INDEP-1: whether the game's script channel is ready (engine attached, a tick running). Read at use;
    // the trainer start does not wait for it. Set once before the scanner is used.
    void set_runtime_ready(std::function<bool()> ready);
    // INDEP-2: the engine attach gave up for good this session (permanent, not "not ready yet").
    void set_runtime_failed(std::function<bool()> failed);
    std::string unavailable_reason() const override;
    void set_request(const EspRequest& r) override;  // any thread; nothing runs while it asks for nothing
    EspFrame frame() const override;                 // any thread
    void on_main_tick(double now);

private:
    IScriptChannel& channel_;
    std::function<bool()> scripts_allowed_;
    std::function<bool()> runtime_ready_;
    std::function<bool()> runtime_failed_;
    std::function<void(const std::string&)> log_;

    // main thread only
    std::vector<EspEntity> building_;
    bool collecting_ = false;
    int part_bytes_ = 2400;
    int errors_ = 0;
    double paused_until_ = 0;

    mutable std::mutex mutex_;
    std::string reason_;  // this scanner's own failure; the engine/guard gate is separate (INDEP-1)
    EspRequest request_;
    EspFrame frame_;
};

}  // namespace kt
