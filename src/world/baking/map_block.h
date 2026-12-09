#pragma once

// Port of SkyNet.Game/Baking/MapBlock.cs: the baked, game-ready form of one DOS
// map (docs/formats/map-block.md): everything derived from MAP.NNN, WLD.NNN, the
// models, the texture banks and the shipped enemy table that takes time to
// build. Behaviour stays with the MAP records; textures are referenced by bank
// and record, never stored. The ground lives in a shared layer (MapGround, one
// per WLD): the block keeps its crop and the layer's path, and read() cuts the
// Terrain out of it, so the same ground is stored once for every map on that
// WLD.
//
// to_bytes()/read() are the block's own file in the system mod; the baker
// fills source_hash/inputs with what it read, and BlockStore compares them with
// the current data to tell a stale block.
//
// The enhanced look's lamps are the map's fires for now (EmissiveLamps::fires);
// the art lamps (EmissiveLamps::build) need the EmissionClassifier, which the
// Enhanced port has not reached yet.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/render/vertex.h"
#include "formats/bytes.h"
#include "world/baking/block_input.h"
#include "world/baking/map_ground.h"
#include "world/lights/emissive_lamps.h"
#include "world/terrain.h"
#include "assets/texture_store.h"

namespace skynet::baking {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::render::Vertex;
using skynet::TerrainCells;
using skynet::TerrainGeometry;
using skynet::TextureRef;

/// A model-surface bucket's key in a block: a texture record, or a flat palette
/// index.
struct BlockKey {
    std::optional<TextureRef> texture;
    int flat = 0;

    bool operator==(const BlockKey& other) const {
        if (flat != other.flat) {
            return false;
        }
        if (texture.has_value() != other.texture.has_value()) {
            return false;
        }
        return !texture || *texture == *other.texture;
    }
    bool operator!=(const BlockKey& other) const { return !(*this == other); }

    bool operator<(const BlockKey& other) const {
        if (texture.has_value() != other.texture.has_value()) {
            return !texture.has_value();
        }
        if (texture && *texture != *other.texture) {
            if (texture->bank != other.texture->bank) {
                return texture->bank < other.texture->bank;
            }
            if (texture->record != other.texture->record) {
                return texture->record < other.texture->record;
            }
            return static_cast<int>(texture->opaque) <
                   static_cast<int>(other.texture->opaque);
        }
        return flat < other.flat;
    }
};

/// A run of a bucket's indices that lies in one 1024-unit map cell (x, z), with
/// its box.
struct BlockPiece {
    int cell_x = 0;
    int cell_z = 0;
    int first = 0;
    int count = 0;
    Vec3 min;
    Vec3 max;
};

/// One surface key's placed vertices and triangles (indices into its own
/// vertices), and its pieces per map cell (empty for a dynamic mesh's stage).
struct BlockBucket {
    BlockKey key;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<BlockPiece> pieces;
};

/// A mesh that moves, changes stage or vanishes: its MAP file offset and one
/// mesh per stage (nullopt: the stage's model did not load).
struct BlockDynamic {
    int offset = 0;
    std::vector<std::optional<std::vector<BlockBucket>>> stages;
};

/// One billboard: its centre, size and MAP file offset.
struct BlockSprite {
    Vec3 centre;
    Vec2 size;
    int offset = 0;
};

/// The sprites of one sprite index and animation phase, in the level's draw
/// order.
struct BlockSpriteGroup {
    int index = 0;
    int phase = 0;
    std::vector<BlockSprite> sprites;
};

/// One placed mesh's collision triangles (world axes), owned by its MAP file
/// offset.
struct BlockCollider {
    int offset = 0;
    std::vector<Vec3> corners;
};

/// The baked form of one map.
class MapBlock {
public:
    static constexpr int format_version = 3;
    static constexpr const char* magic = "SNMB";
    static constexpr int header_size = 32;
    static constexpr int section_entry_size = 24;

    int number = 0;
    bool outdoor = false;

    /// The source hash: MapBaker's source hash of `inputs`.
    std::string source_hash;
    std::vector<BlockInput> inputs;

    int mesh_instances = 0;
    int enemy_count = 0;
    int sprite_count = 0;
    int pickup_count = 0;
    /// Distinct models drawn without the robots, and with them.
    int model_count = 0;
    int model_count_with_robots = 0;
    /// What did not load: the WLD and props' models in load order; the robots'
    /// models apart.
    std::vector<std::string> missing;
    std::vector<std::string> missing_robots;

    /// The heightmap cells the ground was built over, and the ground (nullopt
    /// indoors or without a WLD).
    TerrainCells terrain_cells;
    std::optional<TerrainGeometry> terrain;

    /// The shared ground layer `terrain` is cut from (nullopt indoors or
    /// without a WLD): written as its own entry (MapGround::path), the block
    /// keeps only the path.
    std::optional<MapGround> ground;

    /// The ground layer's entry path ("" without one).
    std::string ground_path() const {
        return ground ? ground->path() : std::string();
    }

    /// The textures each phase of the build made first, in order (the GPU
    /// handle order to repeat).
    std::vector<TextureRef> model_textures;
    std::vector<TextureRef> robot_textures;
    std::vector<TextureRef> sprite_textures;

    /// The static batch (props), the robots in their rest pose, the dynamic
    /// meshes, the sprites.
    std::vector<BlockBucket> world;
    std::vector<BlockBucket> robots;
    std::vector<BlockDynamic> dynamic;
    std::vector<BlockSpriteGroup> sprites;

    /// Every placed variant-1 mesh's triangles (record order), and the models
    /// collision missed.
    std::vector<BlockCollider> colliders;
    std::vector<std::string> collision_missing;

    /// The enhanced look's art lamps and fire lamps (EmissiveLamps). The fires
    /// are baked now; the art lamps wait for the EmissionClassifier.
    std::vector<lights::LampLight> lamps;

    /// The collision triangles of the colliders `skip` keeps, in record order.
    /// `skip` is empty: every collider.
    std::vector<retroeng::physics::Triangle> triangles(
        const std::function<bool(int)>& skip = {}) const {
        std::vector<retroeng::physics::Triangle> result;
        for (const BlockCollider& c : colliders) {
            if (skip && skip(c.offset)) {
                continue;
            }
            for (std::size_t i = 0; i + 2 < c.corners.size(); i += 3) {
                result.push_back(retroeng::physics::Triangle{
                    c.corners[i], c.corners[i + 1], c.corners[i + 2], c.offset});
            }
        }
        return result;
    }

    // ---- Writing and reading ----

    /// The block as its entry (header, ten sections). Throws std::runtime_error
    /// on a big-endian host.
    std::vector<std::uint8_t> to_bytes() const;

    /// The ground layer `bytes` names, or nullopt when the caller has none.
    using GroundSource = std::function<std::optional<std::vector<std::uint8_t>>(
        const std::string& path)>;

    /// The block in `bytes`, its ground cut from the layer `grounds` gives;
    /// std::runtime_error when it is not a block of this format version, is cut
    /// short, or its ground layer is missing or not the one named.
    static MapBlock read(formats::ByteSpan bytes,
                         const GroundSource& grounds = {});

    /// The source section of a block (hash, inputs and the ground layer's path,
    /// "" without one), read from the start of the entry (the rest is not
    /// read): what a store checks a block against without loading it.
    struct Source {
        std::string hash;
        std::vector<BlockInput> inputs;
        std::string ground_path;
    };
    static Source read_source(formats::ByteSpan bytes);
};

}  // namespace skynet::baking
