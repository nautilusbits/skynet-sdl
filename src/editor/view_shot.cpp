// Port of SkyNet.Edit/ViewShot.cs: the 3D view's shot written as a BMP.

#include "editor/view_shot.h"

#include <cstddef>
#include <filesystem>
#include <system_error>

#include "retroeng/render/bmp.h"

namespace skynet::editor::view_shot {

void opaque(std::vector<std::uint8_t>& rgba) {
    for (std::size_t i = 3; i < rgba.size(); i += 4) {
        rgba[i] = 255;
    }
}

void write_bmp(const std::string& path, int width, int height,
               const std::vector<std::uint8_t>& rgba) {
    std::error_code error;
    const std::filesystem::path folder =
        std::filesystem::path(path).parent_path();
    if (!folder.empty()) {
        std::filesystem::create_directories(folder, error);
    }

    retroeng::render::bmp::write(path, width, height, rgba);
}

}  // namespace skynet::editor::view_shot
