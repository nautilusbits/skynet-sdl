#pragma once

// Port of SkyNet.Game/Mods/MapLayer.cs: a map layer, maps/MAP.NNN.layer.json (or
// maps/<name>.layer.json, a second edited copy of one map): a base MAP and the
// edits on it, applied to the parsed MapFile, so behaviour, baking, collision and
// robots read an ordinary map (docs/modding.md, "Map layers").

#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "formats/bytes.h"
#include "formats/map_file.h"

namespace retroeng {
class JsonItem;
class VirtualFileSystem;
}

namespace skynet::mods {

/// What a map layer's edit does to an entity.
enum class MapEditOp {
    /// Changes fields of an entity the base map (or an earlier add) has.
    Set,
    /// A new entity under a key at or above MapFile::first_added_key.
    Add,
    /// Removes an entity.
    Delete,
};

/// One edit of a map layer: the entity's key (its MAP file offset, or an added
/// key), the integer fields it sets (JSON names, MapLayer::field_names()) and a
/// name it gives.
struct MapEdit {
    MapEditOp op = MapEditOp::Set;
    int key = 0;
    std::map<std::string, int> fields;
    std::optional<std::string> name;

    static MapEdit remove(int key) { return MapEdit{MapEditOp::Delete, key, {}, std::nullopt}; }
};

/// A map layer file that does not read or does not fit its map.
class MapLayerException : public std::runtime_error {
public:
    explicit MapLayerException(const std::string& message)
        : std::runtime_error(message) {}
};

class MapLayer {
public:
    static constexpr const char* format_name = "skynet-layer";
    static constexpr int version = 1;

    /// The integer fields an edit may set, as the JSON names them.
    static const std::vector<std::string>& field_names();

    MapLayer(std::string base, std::vector<MapEdit> edits,
             std::vector<std::string> names = {});

    /// The base map, "MAP.NNN".
    const std::string& base() const { return base_; }
    /// The edits in the order they apply.
    const std::vector<MapEdit>& edits() const { return edits_; }
    /// Name slots added after the base map's own (an index of base count + i).
    const std::vector<std::string>& names() const { return names_; }

    /// True when the layer changes nothing: the map plays as its DOS file and
    /// its baked block stays.
    bool is_empty() const { return edits_.empty() && names_.empty(); }

    /// The layer file's path in a mod: maps/<layer>.layer.json.
    static std::string path_of(std::string_view layer);

    /// True when `layer` can name a layer file (a plain file name).
    static bool is_layer_name(std::string_view layer);

    /// Reads a layer file; MapLayerException when it is not a valid one.
    static MapLayer parse(formats::ByteSpan utf8);

    /// The layer as its file (indented JSON).
    std::vector<std::uint8_t> to_bytes() const;

    /// `map` (MAP.<number>) with this layer's edits; the same object when the
    /// layer is_empty(). MapLayerException when the base is another map, a key
    /// is missing or taken, or a field is out of range.
    formats::MapFile apply(int number, const formats::MapFile& map) const;

private:
    static MapEdit read_edit(const retroeng::JsonItem& item);
    static formats::MapEntity edited(const formats::MapEntity& entity,
                                     const MapEdit& edit,
                                     std::vector<std::string>& names,
                                     const std::string& at);
    /// An added mesh resolved as DOS loads any entity block: one that is not
    /// an actor and sets no hit points, state or link record of its own takes
    /// them from the map's per-name defaults (0x233C), so a placed crate or car
    /// has the hit points, drops and action of the map's own.
    static formats::MapEntity with_defaults(const formats::MapFile& map,
                                            formats::MapEntity entity,
                                            const MapEdit& edit);

    std::string base_;
    std::vector<MapEdit> edits_;
    std::vector<std::string> names_;
};

/// The map layers the mods hold, behind GameData::load_map
/// (GameData::set_layer_resolver, set when the mods mount): the highest mod that
/// has maps/<layer>.layer.json wins.
class MapLayers {
public:
    /// The layer `layer` in `vfs`; none when no mod has it. MapLayerException
    /// when its file does not read.
    static std::optional<MapLayer> find(const retroeng::VirtualFileSystem* vfs,
                                        std::string_view layer);

    /// The layer file's bytes when it holds edits (what a block baked with it
    /// records); none otherwise.
    static std::optional<std::vector<std::uint8_t>> edit_bytes(
        const retroeng::VirtualFileSystem* vfs, std::string_view layer);

    /// MAP.<number> played as `layer`: the mods' layer applied, or the map
    /// itself when there is none or it does not fit (logged under [Mods]).
    static formats::MapFile resolve(const retroeng::VirtualFileSystem* vfs,
                                    int number, std::string_view layer,
                                    const formats::MapFile& map);

    /// The map a layer name stands on: NNN for "MAP.NNN", else the base of the
    /// mods' maps/<name>.layer.json; -1 when it is neither. Without `vfs` the
    /// name must be "MAP.NNN".
    static int base_of(std::string_view layer,
                       const retroeng::VirtualFileSystem* vfs = nullptr);

    /// Installs the resolver for `vfs` (none when no mod has a layer).
    static void install(const retroeng::VirtualFileSystem* vfs);
};

}  // namespace skynet::mods
