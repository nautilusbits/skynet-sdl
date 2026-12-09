#pragma once

// Port of SkyNet.Formats/GameData.cs and GameDataLocator.cs: locating the
// player's original data folder, telling SkyNET and Future Shock apart, and the
// file lookups the game makes (palettes, the map archive, models, terrains).

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "formats/bsa.h"
#include "formats/map_file.h"
#include "formats/model3d.h"
#include "formats/palette.h"
#include "formats/texture_bank.h"
#include "formats/wld_terrain.h"

namespace skynet::formats {

enum class GameKind {
    None,
    /// SkyNET: MDMDMAP2.BSA, archive key BsaVariant::SkyNetFull.
    SkyNet,
    /// Terminator: Future Shock: MDMDMAPS.BSA, key BsaVariant::FutureShockFull.
    FutureShock,
};

/// Locating the player's original data folder and the files in it (ported from
/// the Godot port's skynet_paths.gd, without its settings file and command
/// line, which belong to the app).
///
/// A folder is game data when it holds MDMDMAP2.BSA (SkyNET) or MDMDMAPS.BSA
/// (Future Shock). File names are matched whatever their letter case (data
/// copied to Linux often arrives lower-case); when two spellings exist, the
/// upper-case DOS one wins.
class GameDataLocator {
public:
    static constexpr const char* probe_sky_net = "MDMDMAP2.BSA";
    static constexpr const char* probe_future_shock = "MDMDMAPS.BSA";

    /// `dir`/`name` spelt as on disk; nullopt when absent. `dir` may be empty.
    static std::optional<std::string> find_file(
        const std::optional<std::string>& dir, std::string_view name);

    /// Which game a data folder holds; SkyNET wins when both probes exist.
    static GameKind game_of(const std::optional<std::string>& dir);

    static bool has_data(const std::optional<std::string>& dir);

    /// The archive key of a folder's data: Future Shock only when it has
    /// MDMDMAPS.BSA and no MDMDMAP2.BSA.
    static BsaVariant variant_for(const std::optional<std::string>& dir);

    static std::string map_archive_for(GameKind game);

    /// The data folder, in priority order: an explicit folder (a command-line
    /// switch), the remembered one, then for each base folder (the exe's or the
    /// project's) base/gamedata, parent/gamedata, base/GAMEDATA,
    /// parent/GAMEDATA. Nullopt when none holds data.
    static std::optional<std::string> locate(
        const std::optional<std::string>& explicit_dir,
        const std::optional<std::string>& remembered_dir,
        const std::vector<std::string>& base_dirs);

    /// A folder the player picked may be the data folder or the install root:
    /// tries it, gamedata, GAMEDATA, shock/GAMEDATA, shock/gamedata,
    /// SHOCK/GAMEDATA. Nullopt when none holds data.
    static std::optional<std::string> resolve_data_dir(std::string_view picked);

    /// The other game's data folder where the installer puts it: from SkyNET's
    /// root/gamedata, Future Shock at root/shock/GAMEDATA (and variants, or
    /// its archives straight in root/shock; also under the data folder
    /// itself); from Future Shock's, SkyNET one or two levels up. A
    /// remembered folder for that game wins. Nullopt when there is none.
    static std::optional<std::string> other_game_dir(
        const std::string& gamedata_dir,
        const std::optional<std::string>& remembered_other = std::nullopt);
};

/// An opened data folder: which game it is, its archive key and map archive,
/// and the lookups the game makes (palettes, front-end archives, the hi-res
/// set).
class GameData {
public:
    /// A mod's bytes for a map, or nullopt for the data folder's.
    using ByteResolver =
        std::function<std::optional<std::vector<std::uint8_t>>(int)>;
    /// A mod's map for a map number and the map it plays.
    using LayerResolver =
        std::function<MapFile(int, const std::string&, const MapFile&)>;

    /// Opens a data folder; null when it holds neither game.
    /// `skynet_dir` is for Future Shock: SkyNET's folder, when the app knows it.
    static std::unique_ptr<GameData> open(
        const std::string& dir,
        const std::optional<std::string>& skynet_dir = std::nullopt);

    const std::string& dir() const { return dir_; }
    GameKind game() const { return game_; }
    BsaVariant variant() const { return variant_; }
    const std::string& map_archive() const { return map_archive_; }

    /// SkyNET's own data folder: this one in SkyNET; in Future Shock the folder
    /// given, or the installer's layout (other_game_dir). Null when unknown.
    /// DOS SKYNET.EXE plays Future Shock from inside SkyNET: menus, briefing
    /// art, fonts and the hi-res set come from SkyNET's folder.
    const std::optional<std::string>& sky_net_dir() const {
        return skynet_dir_;
    }

    /// A file in the data folder spelt as on disk, or the plain join when it
    /// does not exist.
    std::string path_of(std::string_view name) const;
    bool exists(std::string_view name) const;

    std::unique_ptr<BsaArchive> open_archive(std::string_view name) const;
    std::unique_ptr<BsaArchive> open_map_archive() const;

    /// While a Hold lives, the archives this data opens stay open and the
    /// loose files and models it reads stay in memory: a bake reads the same
    /// banks, models and archives for every map, and each read costs a round
    /// trip on Android's shared storage (FUSE). Holds nest; any thread.
    class Hold {
    public:
        explicit Hold(const GameData& data);
        ~Hold();
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;

    private:
        const GameData& data_;
    };

    /// The archive `name` (as open_archive), shared while a Hold lives;
    /// null when absent or unreadable.
    std::shared_ptr<BsaArchive> shared_archive(std::string_view name) const;

    /// [path, key] of a front-end archive (MDMDIMGS.BSA, MDMDBRIF.BSA):
    /// SkyNET's own copy when this is Future Shock and SkyNET's folder is known
    /// and has it, else this game's.
    std::pair<std::string, BsaVariant> front_archive(
        std::string_view name) const;

    /// The 640 x 480 art, MDMDHRES.BSA. SKYNET.EXE tries its search
    /// directories in order, SkyNET's install first, so Future Shock (which
    /// ships none) reads SkyNET's copy too.
    std::pair<std::string, BsaVariant> hires_archive() const;

    /// A loose front-end file (FONT00NN.FNT): SkyNET's copy in Future Shock
    /// when known.
    std::string front_path(std::string_view name) const;

    /// Raw bytes of a loose file in the data folder; nullopt when absent.
    std::optional<std::vector<std::uint8_t>> read_loose(
        std::string_view name) const;

    /// The game palette bytes: SKYNET.COL then BRIEF.COL from MDMDIMGS.BSA,
    /// then loose SHOCK.COL, BRIEF.COL, SKYNET.COL. Nullopt when none exists.
    /// SKYNET.EXE always loads "skynet.col" from the image archive its search
    /// finds first, SkyNET's own, so Future Shock takes SkyNET's archive when
    /// its folder is known (SHOCK.COL differs from it only at 0x11-0x1B; 0x11
    /// is the night sky's fill).
    std::optional<std::vector<std::uint8_t>> palette_bytes() const;

    /// Any .COL by name: the image archive first, then loose. Nullopt when
    /// absent.
    std::optional<std::vector<std::uint8_t>> col_bytes(
        std::string_view name) const;

    /// The briefing / menu palette: BRIEF.COL in the archive, loose, else the
    /// game palette.
    std::optional<std::vector<std::uint8_t>> ui_palette_bytes() const;

    std::optional<Palette> load_palette() const;

    /// HAZE.000, its steps on the colours it was made for: Future Shock's table
    /// indexes SHOCK.COL, the game draws with load_palette() (repoint).
    std::optional<HazeTable> load_haze() const;

    /// TEXTURE.NNN, loose in the data folder.
    std::optional<TextureBank> load_texture_bank(int bank) const;

    /// WLD.NNN: a mod's (wld resolver), else loose in the data folder (DOS
    /// opens gamedata\wld.NNN). Nullopt when absent.
    std::optional<WldTerrain> load_wld(int map) const;

    /// WLD.NNN's bytes: a mod's, else the data folder's; nullopt when absent.
    std::optional<std::vector<std::uint8_t>> wld_bytes(int map) const;

    /// MAP.NNN from the map archive, else a map a mod adds, with its layer's
    /// edits. Nullopt when absent or unparsable.
    std::optional<MapFile> load_map(int map) const;

    /// MAP.NNN's bytes from `archive` (the map archive), else a mod's added
    /// map; nullopt when absent.
    static std::optional<std::vector<std::uint8_t>> map_bytes(
        BsaArchive& archive, int map);

    /// The layer MAP.<map> plays as: the one use_layer() set, else "MAP.NNN".
    std::string layer_name(int map) const;

    /// Plays MAP.<map> as `layer` (a mission instance's layer) from now on, for
    /// every reader of load_map(); nullopt: its own "MAP.NNN".
    void use_layer(int map, const std::optional<std::string>& layer);

    /// `map` (MAP.<number> as parsed) with its layer's edits.
    MapFile apply_layer(int number, MapFile map) const;

    /// A model's bytes by file name ("NAME.3D"): MDMDOBJS.BSA (props) first,
    /// then MDMDENMS.BSA (enemies and actors). Nullopt when absent.
    std::optional<std::vector<std::uint8_t>> model_bytes(
        std::string_view file_name) const;

    /// A model by file name; see model_bytes(). Nullopt when absent or
    /// unparsable.
    std::optional<Model3D> load_model(std::string_view file_name) const;

    /// The heightmap an outdoor map stands on: its own WLD.NNN, or when the
    /// data has none (Future Shock's MAP.040 and MAP.080) the best fit among
    /// every WLD in the folder. The second element is the WLD actually used;
    /// nullopt when neither exists.
    std::optional<std::pair<WldTerrain, std::string>> load_wld_for(
        int map) const;

    /// Every WLD.NNN in the data folder, by suffix, parsed.
    std::vector<std::pair<std::string, WldTerrain>> wld_candidates() const;

    /// The mods' terrains: given a map number, a mod's WLD for it, or nullopt
    /// for the data folder's. Set by the mods; empty: every map stands on its
    /// DOS WLD. Replaced whole, read from any thread.
    static void set_wld_resolver(ByteResolver resolver);
    /// The maps the mods add: given a map number the map archive lacks, a
    /// mod's MAP.NNN, or nullopt. A mod never replaces a DOS map (its layer
    /// edits it). Replaced whole, read from any thread.
    static void set_map_resolver(ByteResolver resolver);
    /// The map layers: given a map number, the layer it plays as and the map as
    /// parsed, the map the game plays. Empty: every map is its DOS file.
    /// Replaced whole: bake workers read it from any thread.
    static void set_layer_resolver(LayerResolver resolver);

    /// The resolver in effect now (a copy); empty when none. Saves one before
    /// wrapping it (the editor's preview).
    static ByteResolver wld_resolver();
    static ByteResolver map_resolver();
    static LayerResolver layer_resolver();

private:
    GameData(std::string dir, GameKind game,
             std::optional<std::string> skynet_dir);

    std::optional<std::vector<std::uint8_t>> read_from_images(
        std::string_view name) const;

    using Bytes = std::optional<std::vector<std::uint8_t>>;
    // The archive at `path`, kept while held (Hold); throws as
    // BsaArchive::open.
    std::shared_ptr<BsaArchive> archive_at(const std::string& path,
                                           BsaVariant key) const;
    // What a Hold keeps under `path` / `key`; null when nothing is.
    std::shared_ptr<BsaArchive> kept_archive(const std::string& path) const;
    std::shared_ptr<const Bytes> kept_bytes(const std::string& key) const;
    // `read()`'s bytes, kept under `key` while held.
    Bytes held(const std::string& key,
               const std::function<Bytes()>& read) const;

    // GameDataLocator::find_file over a listing of `dir` read once: a bake
    // looks thousands of names up, and listing ~400 entries each time costs
    // seconds on Android's shared storage (FUSE). The data folders do not
    // change while they are open.
    std::optional<std::string> find(const std::optional<std::string>& dir,
                                    std::string_view name) const;

    std::string dir_;
    GameKind game_ = GameKind::None;
    BsaVariant variant_ = BsaVariant::SkyNetFull;
    std::string map_archive_;
    std::optional<std::string> skynet_dir_;
    mutable std::mutex layers_mutex_;
    std::map<int, std::string> layers_;

    // A folder's files by upper-case name (find()); empty: not listable.
    using Listing = std::map<std::string, std::string>;
    mutable std::mutex listings_mutex_;
    mutable std::map<std::string, std::shared_ptr<const Listing>> listings_;

    // What a Hold keeps: archives by path, bytes by key.
    mutable std::mutex held_mutex_;
    mutable int holds_ = 0;
    mutable std::map<std::string, std::shared_ptr<BsaArchive>> held_archives_;
    mutable std::map<std::string, std::shared_ptr<const Bytes>> held_bytes_;
};

}  // namespace skynet::formats
