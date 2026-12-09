#pragma once

// Port of SkyNet.Game/Menu/TacticalPreview.cs: the TACTICAL tab's spinning unit
// (FUN_0012cbc0, mode DAT_0004f833 = 1): the dossier's <name>.3D from
// MDMDOBJS.BSA turning on the spot over TACTBAK.IMG, drawn as the Godot port's
// tactical_view.gd did (BRIEF.COL, the camera a little above, the whole model
// in view).
//
// The meshes are built on first use and again when a renderer scope released
// them.

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/rectangle.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "assets/model_mesh.h"
#include "assets/texture_store.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
}

namespace skynet::menu {

class TacticalPreview {
public:
    /// DOS turns _DAT_0004f864 by 0xC0 of 2048 units a second (~ 34 deg/s).
    static constexpr float turn_rate =
        2.0f * 3.14159265358979323846f * 0xC0 / 2048.0f;

    TacticalPreview(retroeng::render::Renderer& renderer,
                    const formats::GameData& data);

    /// A dossier's model ("tachkftr" -> TACHKFTR.3D); nullopt when missing.
    static std::optional<formats::Model3D> load(const formats::GameData& data,
                                                const std::string& name);

    /// The colours the model is drawn in: the tab's BRIEF.COL (FUN_0012ddad
    /// keeps it on the VGA, FUN_0012c800 loads its shade table SHADE.001),
    /// not the game palette (issue #33).
    static std::optional<formats::Palette> model_palette(
        const formats::GameData& data);

    /// Queues dossier `name` into `area` (canvas units), turned
    /// `seconds` * turn_rate.
    void draw(const std::string& name, const retroeng::render::RectF& area,
              double seconds);

private:
    struct Entry {
        std::optional<ModelMesh> mesh;
        retroeng::Vec3 centre;
        float radius = 0.0f;
    };

    /// The palette and the textures, made again when a scope released them.
    bool ready();

    /// The model's mesh, its box centre and bounding radius; built once per
    /// name.
    std::optional<Entry> mesh_of(const std::string& name);

    static std::string lower(std::string text);

    retroeng::render::Renderer& renderer_;
    const formats::GameData& data_;
    /// Keyed case-insensitively.
    std::map<std::string, Entry> meshes_;
    std::unique_ptr<TextureStore> textures_;
    retroeng::render::TextureHandle palette_;
};

}  // namespace skynet::menu
