#pragma once

// Port of SkyNet.App/AppHost.HitFlash.cs: the survived hit's red flash over
// the 3D view, under the panel (#22). Original: DOS's SHADE.003 rows, one
// single-level table each; enhanced: a red fill.

#include <vector>

#include "retroeng/render/handles.h"

namespace retroeng::render {
class Renderer;
}
namespace skynet::formats {
class GameData;
}

namespace skynet::app {

struct FrameSnapshot;

class HitFlashView {
public:
    /// The data set goes: the tables are made again from the next.
    void drop_data() { tables_data_ = nullptr; }

    void draw(retroeng::render::Renderer& renderer,
              const formats::GameData& data, const FrameSnapshot& s);

private:
    /// The SHADE.003 rows' tables, again when a scope freed them or the data
    /// changed; false without SHADE.003.
    bool make_tables(retroeng::render::Renderer& renderer,
                     const formats::GameData& data);

    /// One single-level table per SHADE.003 row, made on first use for the
    /// data they came from.
    std::vector<retroeng::render::TextureHandle> tables_;
    const formats::GameData* tables_data_ = nullptr;
};

}  // namespace skynet::app
