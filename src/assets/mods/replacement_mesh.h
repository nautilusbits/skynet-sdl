#pragma once

// Port of SkyNet.Game/Mods/ReplacementMesh.cs: builds a replacement model's GPU
// mesh (shared by the level's props, the robots, the deathmatch avatars and the
// cockpits), and ReplacedModels, the enhanced look's replacements of animated
// DOS models (a robot's segments, the deathmatch avatars and their vehicles,
// the cockpits). Each segment keeps its DOS place, turn and frame; only the
// mesh drawn for a frame changes: the glTF file standing in for that frame,
// placed by the main model's sidecar against the DOS model's frame-0 box, or
// null where no mod replaces it (the DOS frame is drawn). Meshes are built on
// first use, one per glTF file and DOS model. Hit spheres, collision and the AI
// never see these meshes.

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/material.h"
#include "retroeng/render/vertex.h"
#include "assets/model_mesh.h"
#include "assets/mods/replacement_surface.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::formats {
class Model3D;
}

namespace skynet {
class TextureStore;
}

namespace retroeng::render {
class Renderer;
}

namespace skynet::mods {

struct ModelReplacement;
class KeptSurfaces;

class ReplacementMesh {
public:
    /// The index textures made in one scope, by surface look().
    using Made = std::map<const ReplacementSurface*,
                          retroeng::render::TextureHandle>;

    /// The material a replacement surface draws with on its own (a skinned
    /// robot's part): the colour texture behind an opaque index texture
    /// standing for it, lit, drawn as the surface's alpha mode says.
    /// `kept`: the surfaces kept across maps; null: made in the current scope.
    static retroeng::render::Material material(
        retroeng::render::Renderer& renderer,
        retroeng::render::TextureHandle palette,
        const ReplacementSurface& surface, KeptSurfaces* kept = nullptr);

    /// A replacement's glTF model as a mesh in the DOS model's space (the
    /// sidecar's placement), a part per material: each an opaque index texture
    /// standing for its colour texture (Renderer::replace_texture), lit in the
    /// enhanced look, drawn as its alpha mode says. A material with maps
    /// carries each vertex's tangent in its colour: the file's, else made.
    /// `placement`: the glTF model's space to the DOS model's. `kept`: the
    /// surfaces kept across maps; null: made in the current scope. `made`:
    /// without `kept`, the index textures made in the current scope so far,
    /// by surface look(), shared and added to; null: one made per call.
    static std::optional<ModelMesh> build(
        retroeng::render::Renderer& renderer,
        retroeng::render::TextureHandle palette, const ModelReplacement& replacement,
        const retroeng::Mat4& placement, KeptSurfaces* kept = nullptr,
        Made* made = nullptr);
};

/// The enhanced look's replacements of animated DOS models: meshes built on
/// first use, one per glTF file and DOS model.
class ReplacedModels {
public:
    /// `kept`: the surfaces kept across maps; null: made in the map's scope.
    ReplacedModels(retroeng::render::Renderer& renderer,
                   retroeng::render::TextureHandle palette,
                   skynet::TextureStore& textures,
                   KeptSurfaces* kept = nullptr);

    /// The replacement mesh for `frame` of the DOS model `file`
    /// ("GUNTWR1.3D"), in the DOS model's space; null: none (draw the DOS
    /// frame).
    std::shared_ptr<const ModelMesh> mesh(const std::string& file,
                                          const skynet::formats::Model3D& dos,
                                          int frame);

    /// The materials of every mesh built so far, for Renderer::warm_up().
    std::vector<retroeng::render::Material> materials() const;

    /// Queues a replacement mesh placed by `world` (lit as the enhanced look
    /// lights it).
    void draw(const ModelMesh& mesh, const retroeng::Mat4& world);

private:
    struct PlacementKey {
        std::string file;
        const ModelReplacement* main = nullptr;

        bool operator<(const PlacementKey& other) const {
            if (file != other.file) {
                return file < other.file;
            }
            return main < other.main;
        }
    };

    struct MeshKey {
        std::string file;
        const ModelReplacement* model = nullptr;

        bool operator<(const MeshKey& other) const {
            if (file != other.file) {
                return file < other.file;
            }
            return model < other.model;
        }
    };

    retroeng::render::Renderer& renderer_;
    retroeng::render::TextureHandle palette_;
    skynet::TextureStore& textures_;
    KeptSurfaces* kept_ = nullptr;
    // Per DOS model and main replacement: a remount (the MODS screen) brings
    // new replacements.
    std::map<PlacementKey, std::optional<retroeng::Mat4>> placements_;
    std::map<MeshKey, std::shared_ptr<const ModelMesh>> meshes_;
    // The index textures made in the level's scope (without kept surfaces),
    // shared by every mesh of a surface.
    ReplacementMesh::Made made_;
};

}  // namespace skynet::mods
