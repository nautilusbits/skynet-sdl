#pragma once

// Port of SkyNet.Edit/PlacePalette.cs: the Place panel's palettes (editor plan
// step E7) and the add / duplicate commands they give.

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/map_file.h"

namespace skynet::editor {

class EditDocument;

/// The Place panel's palettes.
enum class PlaceKind { Prop, Robot, Pickup, Marker, Light, Sprite };

/// A DOS position an item is placed at.
struct DosPosition {
    int x = 0;
    int y = 0;
    int z = 0;
};

/// One thing the Place panel puts down: the fields of the entity it adds (no
/// position) and, for a prop, nothing else: its hit points, state and link come
/// from the map's per-name defaults when the layer is applied, as DOS resolves
/// them. `name`: a model the map's name slots lack, added to them with the
/// entity.
struct PlaceItem {
    PlaceKind kind = PlaceKind::Prop;
    std::string label;
    std::map<std::string, int> fields;
    std::optional<std::string> name;

    /// The DOS Y above the floor its spawn sits (markers and sprites are lifted
    /// 0x10 by the game).
    int lift() const;
};

/// The palettes of a map (props by the map's model names, robots by the enemy
/// type table, pickups by the item table, markers with the arrival sets,
/// lights) and the add / duplicate commands they give. A sprite, marker or
/// light copies the state, act and parameters of the map's first one of its
/// kind (its "defaults"); a robot marker is a bare start marker of its enemy
/// type, as the DOS maps hold them.
class PlacePalette {
public:
    /// The asset kind names an Assets panel entry carries.
    static constexpr const char* models_kind = "Models";
    static constexpr const char* robots_kind = "Robots";
    static constexpr const char* sprites_kind = "Sprites";

    /// The marker sprite's index (bank 299, record 0).
    static constexpr int marker = formats::MapFile::marker_bank << 7;
    /// How far a duplicate is put beside its original (DOS units, along X).
    static constexpr int duplicate_offset = 64;

    /// The palette of `kind` for `map`; `deathmatch` (an arena): the markers
    /// are the deathmatch ones.
    static std::vector<PlaceItem> items(PlaceKind kind,
                                        const formats::MapFile& map,
                                        bool deathmatch = false);

    /// The item an Assets panel entry (`kind`, `id`) puts down on `map`: a
    /// model ("FLENCER") as a prop, its name added when the map has none of it;
    /// a robot type ("037") as its start marker; a sprite record ("200/005") as
    /// a pickup or a sprite. Null: nothing to place.
    static std::optional<PlaceItem> from_asset(const std::string& kind,
                                               const std::string& id,
                                               const formats::MapFile& map);

    /// Model `name` as a prop: under the map's name slot when it has one, else
    /// the name added.
    static PlaceItem model(const formats::MapFile& map, const std::string& name);

    /// Sprite `index` as a pickup when the item table has it, else as a plain
    /// sprite.
    static PlaceItem sprite(const formats::MapFile& map, int index);

    /// The DOS position an item put on the world point `feet` (a floor) takes.
    static DosPosition dos_position(const PlaceItem& item,
                                    const retroeng::Vec3& feet);

    /// Adds `item` on the floor point `feet` (one undo step): its key.
    static int place(EditDocument& doc, const std::string& layer,
                     const PlaceItem& item, const retroeng::Vec3& feet);

    /// Entity `key` added again `duplicate_offset` beside it (one step): the
    /// new key.
    static int duplicate(EditDocument& doc, const std::string& layer, int key);

    /// The fields that add an entity equal to `e` (values from the map's
    /// per-name defaults are left out: the copy takes them as the original
    /// does).
    static std::map<std::string, int> fields_of(const formats::MapEntity& e);

    /// The fields of `map`'s first entity of `variant` matching `match`,
    /// laid over `fields` (the "defaults" a placed item copies).
    static std::map<std::string, int> template_fields(
        const formats::MapFile& map, int variant,
        const std::function<bool(const formats::MapEntity&)>& match,
        const std::map<std::string, int>& fields);

    /// A mission marker's name ("Player start facing", "Arrival set 12");
    /// empty when the type has none.
    static std::string marker_name(int type);

private:
    /// "200/005": sprite index 200 << 7 | 5.
    static std::optional<int> sprite_index(const std::string& id);
    static std::vector<PlaceItem> props(const formats::MapFile& map);
    static std::vector<PlaceItem> robots();
    static std::vector<PlaceItem> pickups(const formats::MapFile& map);
    /// The sprites the map shows that are no pickup or marker.
    static std::vector<PlaceItem> sprites(const formats::MapFile& map);
    static std::vector<PlaceItem> markers(const formats::MapFile& map);
    /// An arena's markers: the spawn sets (0 and 10, 12 ... 28, each facing the
    /// nearest marker of the next type), the item spots (100) and the jeep / HK
    /// parking (101 / 102), then the rest.
    static std::vector<PlaceItem> deathmatch_markers(
        const formats::MapFile& map);
    static std::vector<PlaceItem> lights(const formats::MapFile& map);
};

}  // namespace skynet::editor
