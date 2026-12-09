#pragma once

// The Terrain panel: the tools, the brush, the tile palette, the heightmap
// files and Generate...

#include <functional>
#include <string>
#include <vector>

#include "retroeng/render/handles.h"

namespace retroeng {
struct Vec2;
}
namespace skynet {
class Level;
}

namespace skynet::editor {

class EditorLayout;
class EditorSession;
class EditorWindow;
class LevelTerrain;
class ShownLevel;
class TerrainTools;
struct HeightGrid;

class TerrainPanel {
public:
    TerrainPanel(EditorSession& session, ShownLevel& shown,
                 EditorWindow& window, EditorLayout& layout,
                 LevelTerrain& terrain, TerrainTools& terrain_tools);

    void draw(const retroeng::Vec2& at, const retroeng::Vec2& size);

    /// The shown level is another one: its tile thumbnails went with it.
    void level_changed();

private:
    struct TileThumb {
        int tile = 0;
        retroeng::render::TextureHandle image;
        int width = 0;
        int height = 0;
    };

    void tool_rows();
    void brush_rows();
    /// The level's TEXTURE.302 tiles as thumbnails; a click picks the tile, the
    /// combo its turn.
    void tile_palette();
    const std::vector<TileThumb>& tile_thumbs();
    void file_rows();
    void ask_file(bool save, const std::string& title,
                  const std::function<void(const std::string&)>& picked);
    static void report(bool done, const std::string& line);
    /// An import or a generated field waiting: its picture, Apply or Discard.
    void pending_rows();
    /// The pending field as gray levels, low black, high white.
    retroeng::render::TextureHandle pending_image(const HeightGrid& grid);
    void generate_window();

    EditorSession& session_;
    ShownLevel& shown_;
    EditorWindow& window_;
    EditorLayout& layout_;
    LevelTerrain& terrain_;
    TerrainTools& terrain_tools_;
    bool show_generate_ = false;
    /// The tile palette's thumbnails, made for one level (released with it).
    Level* tile_thumbs_of_ = nullptr;
    std::vector<TileThumb> tile_thumbs_;
    /// The last pending field's picture (its size and heights identify it).
    int pending_image_size_ = -1;
    std::vector<float> pending_image_heights_;
    retroeng::render::TextureHandle pending_image_;
};

}  // namespace skynet::editor
