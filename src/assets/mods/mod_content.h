#pragma once

// Port of SkyNet.Game/Mods/ModContent.cs: the assets of the enabled user mods
// (docs/modding.md): HD textures (textures/TEXTURE.NNN/RRR.png), replacement
// models (models/NAME.glb with models/NAME.json) and table overrides
// (tables/NAME.json, handed to GameTables::set_mods()), read through a
// VirtualFileSystem of those mods only, so a mod works as a folder or a ZIP and
// a later mod in the list wins. Nothing is mounted unless the game is started
// with mods (mount()): without one, every lookup is null and the game draws
// exactly as before. Textures are decoded on worker threads when a level asks
// for its set (prefetch()) and kept for that level; models are read once each.
//
// What is mounted is published as one immutable snapshot (a worker decoding
// textures or baking reads one consistent set; a mount or prefetch replaces the
// whole snapshot). The caches belong to the snapshot, so a lookup racing a mount
// never leaves an old mod's entry behind.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/mod_stack.h"
#include "formats/bytes.h"
#include "assets/mods/hd_texture.h"

namespace retroeng {
class VirtualFileSystem;
}

namespace skynet {
enum class Detail;
}

namespace skynet::mods {

struct ModelReplacement;
struct RobotReplacement;

/// One record of one texture bank, as a prefetch asks for it.
struct TextureKey {
    int bank = 0;
    int record = 0;
    bool opaque = false;
    /// The record's width (an animated record's widest frame), so a decode can
    /// shrink the image by DETAIL: a hint, not part of the key.
    int width = 0;

    bool operator==(const TextureKey& other) const {
        return bank == other.bank && record == other.record &&
               opaque == other.opaque;
    }
    bool operator<(const TextureKey& other) const {
        if (bank != other.bank) {
            return bank < other.bank;
        }
        if (record != other.record) {
            return record < other.record;
        }
        return opaque < other.opaque;
    }
};

class ModContent {
public:
    /// The mods mounted for textures and models, in load order (later wins).
    static std::vector<std::string> enabled();

    /// The mods the tables were last mounted from (enabled(), unless a mount
    /// left the tables as they were).
    static std::vector<std::string> tables_from();

    /// Whether any mounted mod has a textures/ folder.
    static bool has_textures();

    /// Whether any mounted mod has a models/ folder.
    static bool has_models();

    /// Whether the tables come from a mod (one of tables_from() has a
    /// tables/ folder).
    static bool has_tables();

    /// DETAIL's HD texture quality (hd_detail): what textures and model
    /// surfaces are decoded at. HIGH (full size) until the game says
    /// otherwise.
    static Detail detail();

    /// Decodes the HD textures at `detail`'s size from now on (a map's load,
    /// before its build): a change drops the decoded ones; a model surface
    /// makes its texture again on its next use.
    static void use_detail(Detail detail);

    /// The mounted mods' files (null: none mounted).
    static std::shared_ptr<retroeng::VirtualFileSystem> files();

    /// Mounts the user mods `names` of `mods_directory` (folders or ZIPs; later
    /// wins), replacing what was mounted. A name not found, or a mod that does
    /// not open (a corrupt ZIP, a folder it may not read), is logged and
    /// skipped. With `tables` false only the textures and models change: the
    /// tables stay those of the last mount that took them (the MODS screen's
    /// changes reach the tables at a game's start, the textures and models at
    /// the next map). `overlays` lay unsaved edits on their mods (the
    /// editor's); one whose mod is not mounted is logged and the mods mount
    /// without any.
    static void mount(const std::string& mods_directory,
                      const std::vector<std::string>& names,
                      bool tables = true,
                      const std::vector<retroeng::ModOverlay>& overlays = {});

    /// Mounts a ready VFS as the mods' files (tests and tools); null unmounts.
    /// With `tables` false the tables stay as they were (see the other
    /// overload). Called on the game thread while no job reads the mods (a
    /// level is not being built).
    static void mount(
        std::shared_ptr<retroeng::VirtualFileSystem> vfs,
        std::optional<std::vector<std::string>> names = std::nullopt,
        bool tables = true);

    /// Unmounts every mod, the tables' too.
    static void unmount();

    /// A record's HD texture's path in a mod.
    static std::string texture_path(int bank, int record);

    /// Decodes the HD textures of `wanted` on every core and keeps them (and
    /// only them, with any asked for since) for the level being built; the rest
    /// are dropped.
    static void prefetch(const std::vector<TextureKey>& wanted);

    /// A record's HD texture (decoded now when no prefetch() had it); null:
    /// none. Shrunk by DETAIL when `width`, the record's width (an animated
    /// record's widest frame), is given (0: full size).
    static std::shared_ptr<const HdTexture> texture(int bank, int record,
                                                    bool opaque,
                                                    int width = 0);

    /// The renderer has a record's HD texture and needs no copy
    /// (HdPixels::Released): the next trim_handed() drops it here too.
    static void handed(int bank, int record, bool opaque);

    /// A map's load is done: the HD textures handed to the GPU are let go (a
    /// later map that wants one decodes it again in its prefetch()).
    static void trim_handed();

    /// A record's relief maps' path in a mod: RRR_n.png, RRR_r.png.
    static std::string relief_path(int bank, int record,
                                   std::string_view suffix);

    /// The suffixes of the normal and roughness relief maps.
    static constexpr const char* normal_suffix = "_n";
    static constexpr const char* roughness_suffix = "_r";

    /// Straight RGBA made premultiplied in place, or opaque (alpha 255).
    static void premultiply(formats::MutableByteSpan rgba, bool opaque);

    /// The replacement for the DOS model `name` (without .3D):
    /// models/NAME.glb (or .gltf) and its sidecar; null when no mod has one or
    /// it does not read (logged once).
    static std::shared_ptr<const ModelReplacement> model(
        const std::string& name);

    /// The whole-robot replacement of a robot built on the DOS model `name`
    /// (without .3D): models/NAME.robot.glb; null when no mod has one or it
    /// does not read (logged once).
    static std::shared_ptr<const RobotReplacement> robot(
        const std::string& name);
};

}  // namespace skynet::mods
