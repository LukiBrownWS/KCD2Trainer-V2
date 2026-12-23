// Lets another thread stop a periodic callback and wait until the call already running has left it.
// Counting, not a lock: the engine can re-enter the tick from inside one of our script calls.
#pragma once
#include <atomic>
#include <chrono>
#include <thread>

namespace kt {

class TickGate {
public:
    class Pass {
    public:
        explicit Pass(TickGate& gate) : gate_(gate) {
            gate_.running_.fetch_add(1);  // counted before the check, so close() cannot miss it
            open_ = !gate_.closed_.load();
        }
        ~Pass() { gate_.running_.fetch_sub(1); }
        Pass(const Pass&) = delete;
        Pass& operator=(const Pass&) = delete;
        explicit operator bool() const { return open_; }

    private:
        TickGate& gate_;
        bool open_ = false;
    };

    Pass enter() { return Pass(*this); }

    // For good. False when a call was still running at the timeout.
    bool close(std::chrono::milliseconds timeout) {
        closed_.store(true);
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (running_.load() != 0) {
            if (std::chrono::steady_clock::now() >= deadline) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return true;
    }

    // close() retried until the running call has left; false only when give_up() says so.
    template <class GiveUp>
    bool drain(std::chrono::milliseconds step, GiveUp give_up) {
        while (!close(step))
            if (give_up()) return false;
        return true;
    }

private:
    std::atomic<bool> closed_{false};
    std::atomic<int> running_{0};
};

}  // namespace kt
