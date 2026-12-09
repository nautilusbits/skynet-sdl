#pragma once

// Port of SkyNet.Game/Automap/AutomapView.cs: draws the automap the way
// SKYNET.EXE v1.01 does (FUN_0013dc00). First the 2D art (0x13df3c),
// MAPGRID.IMG between MAPBAR1.IMG (the buttons, the hovered one lit from
// MAPBTN.CFA) and MAPBAR2.IMG; then the 3D over it in MAPGRID's window
// (0x14fbd0: half 160 x 83, centre (160, 100)), no haze: outdoors the whole
// terrain, the seen meshes of the 5 x 5 cells round the kept eye
// (AutomapIndex::shown) where they stand now, and ARROW.3D 40 below the kept
// eye, turned the soldier's way.
//
//   y 0   + MAPBAR1.IMG  <- -> up down + - EXIT +
//   y 17  | MAPGRID.IMG  + the 3D scene            |
//   y 183 + MAPBAR2.IMG                            +
//
// The meshes are the level's textures and palette, placed and lit by DOS's
// extra light (AutomapLight), made once per level; at RENDER DETAIL LOW / MED a
// textured face takes its texture's one DOS colour.

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/rectangle.h"
#include "ui/automap/automap_light.h"
#include "assets/model_mesh.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
class Model3D;
}  // namespace skynet::formats

namespace skynet::menu {
class MenuPainter;
}  // namespace skynet::menu

namespace skynet {

class Level;
class TextureStore;

namespace behaviour {
class EntityPoses;
}

namespace automap {

class AutomapIndex;
class AutomapScreen;
class AutomapSeen;

/// A placed, lit mesh and its parts' flat colours by texture handle.
struct PlacedAutomap {
    ModelMesh mesh;
    /// TextureHandle has no order of its own: a short list, searched linearly
    /// (a model has a handful of textures).
    std::vector<std::pair<retroeng::render::TextureHandle, int>> colours;

    /// The flat colour of `handle`, or nullopt.
    const int* colour_of(retroeng::render::TextureHandle handle) const {
        for (const auto& [texture, colour] : colours) {
            if (texture == handle) {
                return &colour;
            }
        }
        return nullptr;
    }
};

class AutomapView {
public:
    static constexpr std::string_view grid = "MAPGRID.IMG";
    static constexpr std::string_view top_bar = "MAPBAR1.IMG";
    static constexpr std::string_view bottom_bar = "MAPBAR2.IMG";
    static constexpr std::string_view lit_art = "MAPBTN.CFA";
    static constexpr std::string_view arrow_model = "ARROW.3D";
    /// The game's palette: the automap is drawn in game, not in the menus'
    /// MENU.COL.
    static constexpr std::string_view game_palette = "SKYNET.COL";
    static constexpr int grid_top = 17;
    static constexpr int bottom_top = 183;
    /// The arrow hangs this far under the kept eye (DOS +0x28, Y down).
    static constexpr float arrow_drop = 40.0f;
    /// DOS's automap far clip (0x6e224 = 0xC0000).
    static constexpr float far_clip = 0xC0000;
    static constexpr float near_clip = 1.0f;

    /// The 3D window: MAPGRID.IMG's place, between the bars (DOS pixels).
    static constexpr retroeng::render::Rect window{0, grid_top, 320,
                                                   bottom_top - grid_top};

    AutomapView(retroeng::render::Renderer& renderer,
                const formats::GameData& data);

    /// The 2D art, on the menus' 320 x 200 frame.
    static void draw_art(menu::MenuPainter& p, const AutomapScreen& screen);

    /// The 3D scene into `area` (canvas units: window()), the movers where
    /// `poses` has them (null: where the map put them).
    void draw_scene(Level& level, const behaviour::EntityPoses* poses,
                    const AutomapScreen& screen, const AutomapIndex& index,
                    const AutomapSeen& seen,
                    const retroeng::render::RectF& area);

    /// A model placed by `place`, each vertex lit to a shade row, with its
    /// textures' flat colours (TEXTURE.NNN record byte +1) by texture handle;
    /// nullopt when it has nothing to draw.
    std::optional<PlacedAutomap> build(Level& level,
                                       const formats::Model3D& model,
                                       const retroeng::Mat4& place);

private:
    /// A seen record where it stands now (a door open, a lift up); nothing once
    /// destroyed.
    void draw_record(Level& level, const behaviour::EntityPoses* poses,
                     int offset, AutomapStyle style);

    /// ARROW.3D under the kept eye, its nose the soldier's way.
    void draw_arrow(Level& level, const AutomapScreen& screen);

    /// Queues a placed mesh out of the haze; flat parts take their texture's
    /// DOS colour.
    void draw_placed(Level& level, const PlacedAutomap& placed,
                     const retroeng::Mat4& world, AutomapStyle style);

    /// A record's mesh placed in the world and lit by AutomapLight; built once
    /// per level (nullopt: no model).
    const PlacedAutomap* placed_of(Level& level, int offset);

    retroeng::render::Renderer& renderer_;
    const formats::GameData& data_;
    std::map<int, std::optional<PlacedAutomap>> placed_;
    std::optional<std::pair<retroeng::Mat4, PlacedAutomap>> arrow_;
    const Level* level_ = nullptr;
};

}  // namespace automap
}  // namespace skynet
