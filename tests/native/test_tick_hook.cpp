// The CharacterManager::Update vtable-slot hook: install()'s AOB-consistency check and the
// install/remove round trip, against a fake vtable array and a fake in-memory "image" standing in
// for WHGame.dll - the same technique test_dx12_hook.cpp uses for the DXGI vtable patch. The
// actual trampoline (tick_trampoline.S) is never invoked here: jumping through
// kt_v2_original_update with no real original function would crash the test process. What IS
// exercised directly is kt_v2_on_main_tick() itself (declared extern "C" in tick_hook.cpp) - a
// plain function, safe to call standalone.
#include "engine/tick_hook.hpp"

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>

#include "engine/kcd2_layout.hpp"
#include "test.hpp"

extern "C" void kt_v2_on_main_tick();

using namespace kt;

namespace {

int g_calls = 0;
void record_call() { ++g_calls; }
void throw_on_call() { throw std::runtime_error("boom"); }

std::atomic<bool> g_release_blocking_call{false};
std::atomic<bool> g_blocking_call_entered{false};
void blocking_tick_callback() {
    g_blocking_call_entered.store(true, std::memory_order_release);
    while (!g_release_blocking_call.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

ImageView make_fake_image(std::uintptr_t base, std::uint8_t* code, std::size_t size) {
    ImageView image;
    image.base = base;
    image.size = size;
    image.local = code;
    image.sections.push_back(Section{"text", base, size, /*exec=*/true, /*read=*/true, /*write=*/false});
    return image;
}

}  // namespace

TEST(tick_hook_installs_when_slot_matches_aob_and_remove_restores_it) {
    std::uint8_t code[16] = {0xC3};  // a single `ret` - follow_jumps sees opcode != 0xE9, stops immediately
    const std::uintptr_t real_entry = 0x10000;
    ImageView image = make_fake_image(real_entry, code, sizeof(code));

    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[layout::kCharacterManagerUpdateSlot] = real_entry;

    std::string why;
    CHECK(main_tick_hook_install(image, reinterpret_cast<std::uintptr_t>(fake_vtable), real_entry, why));
    CHECK(main_tick_hook_installed());
    CHECK(fake_vtable[layout::kCharacterManagerUpdateSlot] != real_entry);  // now our trampoline

    main_tick_hook_remove();
    CHECK(!main_tick_hook_installed());
    CHECK_EQ(fake_vtable[layout::kCharacterManagerUpdateSlot], real_entry);
}

TEST(tick_hook_refuses_when_slot_and_aob_disagree) {
    std::uint8_t code[16] = {0xC3};
    const std::uintptr_t real_entry = 0x20000;
    ImageView image = make_fake_image(real_entry, code, sizeof(code));

    std::uintptr_t fake_vtable[25] = {};
    fake_vtable[layout::kCharacterManagerUpdateSlot] = real_entry + 0x999;  // someone else's hook

    std::string why;
    CHECK(!main_tick_hook_install(image, reinterpret_cast<std::uintptr_t>(fake_vtable), real_entry, why));
    CHECK(!why.empty());
    CHECK(!main_tick_hook_installed());
    // Untouched - a refused install must not have written anything into the slot.
    CHECK_EQ(fake_vtable[layout::kCharacterManagerUpdateSlot], real_entry + 0x999);
}

TEST(tick_hook_refuses_when_vtable_or_aob_is_null) {
    std::uint8_t code[16] = {0xC3};
    ImageView image = make_fake_image(0x30000, code, sizeof(code));
    std::string why;
    CHECK(!main_tick_hook_install(image, 0, 0x30000, why));
    CHECK(!why.empty());
    why.clear();
    std::uintptr_t fake_vtable[25] = {};
    CHECK(!main_tick_hook_install(image, reinterpret_cast<std::uintptr_t>(fake_vtable), 0, why));
    CHECK(!why.empty());
}

TEST(main_tick_callback_runs_on_every_call_and_exceptions_never_escape) {
    g_calls = 0;
    set_main_tick_callback(&record_call);
    kt_v2_on_main_tick();
    kt_v2_on_main_tick();
    CHECK_EQ(g_calls, 2);

    set_main_tick_callback(&throw_on_call);
    kt_v2_on_main_tick();  // must not throw/crash - reaching the next line proves it didn't
    CHECK(true);

    set_main_tick_callback(nullptr);  // leave a clean slate for any test that runs after this one
    kt_v2_on_main_tick();             // a null callback must also be a safe no-op
}

// Independent review (Important): main_tick_hook_begin_shutdown()/wait_for_quiescence() - the same
// quiescent-shutdown pair dx12_hook.cpp already has for its own trampolines, ported here so a call
// already in flight on another thread (the game's real main thread) is observed and waited for,
// not raced against, when the hook is being removed.
TEST(main_tick_hook_wait_for_quiescence_returns_true_immediately_when_nothing_is_in_flight) {
    CHECK(main_tick_hook_wait_for_quiescence(std::chrono::milliseconds(50)));
}

TEST(main_tick_hook_wait_for_quiescence_waits_for_an_in_flight_call_then_succeeds) {
    g_release_blocking_call.store(false, std::memory_order_release);
    g_blocking_call_entered.store(false, std::memory_order_release);
    set_main_tick_callback(&blocking_tick_callback);

    std::thread caller([] { kt_v2_on_main_tick(); });
    while (!g_blocking_call_entered.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // The call is in flight right now (blocked inside blocking_tick_callback): a short wait must
    // time out, not falsely report quiescence.
    CHECK(!main_tick_hook_wait_for_quiescence(std::chrono::milliseconds(50)));

    g_release_blocking_call.store(true, std::memory_order_release);
    caller.join();

    // The call has now actually finished: a wait must succeed, immediately.
    CHECK(main_tick_hook_wait_for_quiescence(std::chrono::milliseconds(50)));

    set_main_tick_callback(nullptr);  // leave a clean slate for any test that runs after this one
}
