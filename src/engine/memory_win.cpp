#include "engine/memory.hpp"

#include <windows.h>

namespace kt {

// ReadProcessMemory on the own process fails cleanly on unmapped or guarded pages.
bool ProcessMemoryReader::read(std::uintptr_t address, void* out, std::size_t size) const {
    if (address == 0) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address), out, size, &got) && got == size;
}

const MemoryReader& process_memory() {
    static ProcessMemoryReader reader;
    return reader;
}

}  // namespace kt
