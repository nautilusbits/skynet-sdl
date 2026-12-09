#pragma once

// Port of SkyNet.Edit/ViewShot.cs: the 3D view's shot. The view target's
// picture (RGBA8, rows top-down) is made opaque and written as a 32-bit BMP,
// as the game's --screenshot writes the whole frame.

#include <cstdint>
#include <string>
#include <vector>

namespace skynet::editor::view_shot {

/// The shot's pixels: RGBA made opaque in place (a picture's alpha is not the
/// shot's).
void opaque(std::vector<std::uint8_t>& rgba);

/// RGBA8 pixels (rows top-down) as an uncompressed 32-bit BMP (BGRA,
/// top-down). Throws when the file cannot be written; the folder is made
/// first.
void write_bmp(const std::string& path, int width, int height,
               const std::vector<std::uint8_t>& rgba);

}  // namespace skynet::editor::view_shot
