// Raw DEFLATE (no zlib header) decoding into a buffer of known size. Backed by stb_image's zlib
// decoder (third_party/stb, MIT / public domain - the same decoder V1 uses for the same files).
#pragma once
#include <cstddef>
#include <cstdint>

namespace kt::pak {
// true only when exactly out_size bytes were produced.
bool inflate_raw(const std::uint8_t* in, std::size_t in_size, std::uint8_t* out, std::size_t out_size);
}
