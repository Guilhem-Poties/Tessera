#pragma once

// The shader library: every assets/shaders/**/*.tsh file, compiled into the
// binary by cmake/EmbedShaders.cmake. Listed by builtinShaders().

#include <cstddef>

namespace tessera::assets {

struct EmbeddedShaderFile {
    const char* path;            // tessera://shaders/<folder>/<name>.tsh
    const unsigned char* data;   // the .tsh text (not null-terminated in `size`)
    std::size_t size;
};

// Ends with an entry whose path is null.
extern const EmbeddedShaderFile kShaderFiles[];

} // namespace tessera::assets
