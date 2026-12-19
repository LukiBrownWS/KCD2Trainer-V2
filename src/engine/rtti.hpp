// MSVC x64 RTTI: finds a class's primary vtable from its mangled type name.
//   TypeDescriptor { void* vftable; void* spare; char name[]; }           (name at +0x10)
//   CompleteObjectLocator { u32 signature=1; u32 offset; u32 cdOffset;
//                           i32 typeRVA; i32 hierarchyRVA; i32 selfRVA; } (0x18 bytes)
//   vtable[-1] = &CompleteObjectLocator
#pragma once

#include <cstdint>
#include <string_view>

#include "engine/pe_image.hpp"

namespace kt {

std::uintptr_t find_type_descriptor(const ImageView& image, std::string_view mangled_name);
// Returns 0 when the name, its locator (offset 0) or the vtable is missing, or vtable[0] is not code.
std::uintptr_t find_vtable_by_rtti(const ImageView& image, std::string_view mangled_name);

// Follows up to two leading `E9 rel32` jumps (incremental-link thunks).
std::uintptr_t follow_jumps(const ImageView& image, std::uintptr_t function);

}  // namespace kt
