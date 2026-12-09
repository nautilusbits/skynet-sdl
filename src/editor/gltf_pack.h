#pragma once

// Port of SkyNet.Edit/GltfPack.cs: a .gltf and the files it names as one .glb
// (glTF 2.0, binary container): the game reads a whole-robot replacement from
// one file. Its buffers become one BIN chunk (each 4-byte aligned, the buffer
// views moved along), its images by URI buffer views at the end; data: URIs
// are decoded alike.
//
//   robot.gltf -> buffers[i].uri  "robot.bin" / data:  -+
//                 images[j].uri   "skin.png"  / data:  -+-BIN = buffer 0 | buffer 1 | ... | image views
//                                                      +-JSON: one buffer, no URIs -> GLB

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace skynet::editor {

class GltfPack {
public:
    using Bytes = std::vector<std::uint8_t>;
    /// A relative URI's bytes (a file beside the .gltf).
    using Resolve = std::function<Bytes(const std::string& uri)>;

    /// The file `path` as .glb bytes: a .glb as it is, a .gltf packed with the
    /// files beside it. A runtime_error when a file it names is missing or the
    /// JSON is not glTF.
    static Bytes read_file(const std::filesystem::path& path);

    /// A .gltf's JSON as a .glb, `resolve` giving a relative URI's bytes.
    static Bytes pack(const Bytes& gltf, const Resolve& resolve);
};

}  // namespace skynet::editor
