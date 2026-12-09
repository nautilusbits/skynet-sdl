#pragma once

// Port of SkyNet.Game/Mods/SpriteModels.cs: a sprite a mod draws as a glTF model
// in the enhanced look (tables/sprite_models.json, docs/modding.md#sprite-models):
// its row and the model read, static (static_model) or with clips (animated, the
// first looped). The model stands on the sprite's foot.
//
// The table `sprite_models` (a mod rule: no shipped file, the rows lie over an
// empty table) and its models are read from the mounted mods (GameTables::mods()
// for the rows, ModContent::files() for models/). Read again when either
// changes.
//
//   tables/sprite_models.json  {"sprite": "214/007", "model": "medkit.glb", ...}
//        └─► drawn(27399, Look::Enhanced) ─► SpriteModel ─► SpriteModelView draws it, no billboard
//            drawn(27399, Look::Original) ─► null ─► the DOS billboard

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/animated_model.h"
#include "retroeng/core/math.h"
#include "data/table_rows.h"
#include "core/look.h"
#include "assets/mods/animated_lods.h"
#include "assets/mods/replacement_surface.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet::mods {

struct ModelReplacement;

/// A sprite a mod draws as a glTF model in the enhanced look: its row and the
/// model read, static or with clips (the first looped). The model stands on the
/// sprite's foot.
struct SpriteModel {
    /// Bobs a second.
    static constexpr float bob_rate = 0.5f;

    int sprite = 0;
    data::SpriteModelRow row;
    /// The model without clips (drawn as a prop's replacement is); null:
    /// `animated`.
    std::shared_ptr<const ModelReplacement> static_model;
    /// The model with clips; null: `static_model`.
    std::shared_ptr<const retroeng::AnimatedModel> animated;
    /// The animated model with its levels of detail (NAME.lodN.glb beside it);
    /// nullopt: `static_model`, or no levels read.
    std::optional<AnimatedLods> lods;
    /// Per `animated` material.
    std::vector<ReplacementSurface> surfaces;
    /// The model's box at rest, in its own space.
    retroeng::Vec3 box_min;
    retroeng::Vec3 box_max;

    /// The model's space to the world: its bottom centre on `foot`, sized by
    /// the row's scale (0: to `height`, the sprite's), turned by yaw + spin * t,
    /// lifted by offset_y + bob * sin. `seed` (a MAP offset, a drop's id)
    /// staggers the turn and the bob of sprites side by side.
    retroeng::Mat4 world(retroeng::Vec3 foot, float height, float seconds,
                         int seed) const;

    /// The model's space to the world for a thrown item in flight (issue
    /// #73): its box's middle on `centre` (the billboard's), sized as
    /// world(), turned by the row's yaw, then rolled `angle` about the level
    /// axis across the flight, top first:
    ///
    ///   angle 0   [] -> flight      angle pi/2   == -> (the top now leads)
    retroeng::Mat4 tumbled(retroeng::Vec3 centre, float height,
                           retroeng::Vec3 velocity, float angle) const;
};

class SpriteModels {
public:
    /// Where a row's model lies in a mod: apart from models/NAME.glb, which
    /// replaces the DOS model NAME.3D (a sprite model DRONE.glb would replace
    /// DRONE.3D too).
    static constexpr const char* folder = "models/sprites/";

    /// The empty table a mod's rows lie over (the editor's base).
    static data::TableFile<std::vector<data::SpriteModelRow>> base();

    /// The rows of `mods` over base().
    static std::vector<data::SpriteModelRow> rows(
        retroeng::VirtualFileSystem* mods);

    /// "BANK/RECORD" ("214/007") as the sprite index (bank << 7 | record);
    /// false: not one.
    static bool try_key(std::string_view text, int& sprite);

    /// The key of `sprite`: 27399 → "214/007".
    static std::string key_of(int sprite);

    /// The model `look` draws for `sprite`; null: its billboard (always in the
    /// original look).
    static std::shared_ptr<const SpriteModel> drawn(int sprite, Look look);

private:
    /// The snaphots and the models read from them, read again when either
    /// changes. Shared: a reload on another thread must not free the map a
    /// caller still reads.
    static std::shared_ptr<const std::map<int, std::shared_ptr<const SpriteModel>>>
    current();

    /// The rows' models by sprite. A row that does not read (its key, its file)
    /// is logged and left out: that sprite stays a billboard.
    static std::map<int, std::shared_ptr<const SpriteModel>> load(
        retroeng::VirtualFileSystem* tables, retroeng::VirtualFileSystem* files);

    /// The row's model file: with clips an animated model, else a static one.
    static std::shared_ptr<const SpriteModel> read(
        retroeng::VirtualFileSystem& files, int sprite,
        const data::SpriteModelRow& row);

    /// The animated model's box at rest: each part's box through its joints.
    static std::pair<retroeng::Vec3, retroeng::Vec3> rest_box(
        const retroeng::AnimatedModel& model);
};

}  // namespace skynet::mods
