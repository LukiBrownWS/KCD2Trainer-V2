// Guarded memory access. Every read of engine memory goes through a MemoryReader so a stale or
// wrong pointer fails a call instead of crashing the game.
#pragma once

#include <cstddef>
#include <cstdint>

namespace kt {

struct MemoryReader {
    virtual ~MemoryReader() = default;
    virtual bool read(std::uintptr_t address, void* out, std::size_t size) const = 0;

    template <class T>
    bool read_value(std::uintptr_t address, T& out) const { return read(address, &out, sizeof(T)); }

    std::uintptr_t read_ptr(std::uintptr_t address) const {
        std::uintptr_t value = 0;
        return read(address, &value, sizeof(value)) ? value : 0;
    }

    // Reads the vtable of the object stored at `slot` (a pointer to a pointer to the object).
    std::uintptr_t object_vtable(std::uintptr_t object) const { return object ? read_ptr(object) : 0; }
};

#ifdef _WIN32
// Reads the own process through ReadProcessMemory, which returns false on an unmapped page.
struct ProcessMemoryReader final : MemoryReader {
    bool read(std::uintptr_t address, void* out, std::size_t size) const override;
};
const MemoryReader& process_memory();
#endif

}  // namespace kt
