#include "pak/inflate.hpp"

#include <climits>

// Only stb_image's zlib decoder is used; the image formats are compiled out except PNG, which is
// what pulls the zlib code in.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_FAILURE_STRINGS
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace kt::pak {

bool inflate_raw(const std::uint8_t* in, std::size_t in_size, std::uint8_t* out, std::size_t out_size) {
    if (in_size > static_cast<std::size_t>(INT_MAX) || out_size > static_cast<std::size_t>(INT_MAX)) return false;
    if (out_size == 0) return in_size > 0;  // an empty member still has a final block
    const int written = stbi_zlib_decode_noheader_buffer(reinterpret_cast<char*>(out), static_cast<int>(out_size),
                                                         reinterpret_cast<const char*>(in), static_cast<int>(in_size));
    return written == static_cast<int>(out_size);
}

}  // namespace kt::pak
