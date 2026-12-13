#pragma once

// Port of SkyNet.Edit/GameAssets.cs: the game's assets for the editor's Assets
// panel: the texture and sprite records of the TEXTURE banks, the .3D models,
// the sound clips, the music and the tables, each marked base or mod by the
// mounted mods (ModContent::files()). "Override in mod" writes the files the
// game loads from a mod (docs/modding.md): a record as
// textures/TEXTURE.NNN/RRR.png, a table as tables/name.json. Models have no
// such path; a sound's is the sound viewer's (sounds/NAME.wav).
//
//   TEXTURE.NNN ─► Textures / Sprites ─► PNG (palette, index 0 a hole) ─►
//                  textures/TEXTURE.NNN/RRR.png
//   MDMDOBJS/ENMS.BSA ─► Models (turntable)   MDMDSFXS.BSA ─► Sounds
//   T*.HMI, TITLE.HMI ─► Music (player)
//   tables (embedded or a mod's) ─► Tables (JSON) ─► tables/name.json
//
// The viewers and the material edits are the editor's own; they are set as
// pointers (C# GameAssets' Viewer/SpriteView/SoundView/MusicView/Materials).

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/editor/asset_browser.h"
#include "retroeng/render/handles.h"
#include "formats/palette.h"
#include "formats/texture_stack.h"
#include "editor/thumb_cache.h"

namespace retroeng::render {
class Renderer;
}

namespace retroeng::editor {
class MeshPreview;
}

namespace skynet::formats {
class GameData;
class MapFile;
}

namespace skynet::editor {

class MaterialEdits;
class ModelViewer;
class MusicViewer;
class SoundViewer;
class SpriteViewer;

class GameAssets final : public retroeng::editor::AssetSource {
public:
    static constexpr const char* textures = "Textures";
    static constexpr const char* sprites = "Sprites";
    static constexpr const char* models = "Models";
    static constexpr const char* sounds = "Sounds";
    static constexpr const char* music = "Music";
    static constexpr const char* tables = "Tables";

    /// Why a model, a sound or the music cannot be copied into a mod (the
    /// button's tooltip); the C# messages verbatim.
    static constexpr const char* no_model_export =
        "A mod replaces a model with models/NAME.glb (docs/modding.md, "
        "Models): the viewer's Replace with 3D model... writes it.";
    static constexpr const char* no_sound_path =
        "A mod replaces a sound with sounds/NAME.wav: the sound viewer's "
        "Replace in mod... copies one in.";
    static constexpr const char* no_music_path =
        "The game reads no music from mods.";
    static constexpr const char* unknown_kind = "Unknown kind.";

    /// The record entry id of a bank and record: "301/012".
    static std::string record_id(int bank, int record);

    GameAssets(formats::GameData& data, retroeng::render::Renderer* renderer,
               std::string mods_dir);
    ~GameAssets() override;

    GameAssets(const GameAssets&) = delete;
    GameAssets& operator=(const GameAssets&) = delete;

    /// The texture viewer's "Material" combo acts through these; null: no
    /// combo.
    MaterialEdits* materials = nullptr;

    /// The model viewer a model's preview goes to; null: the flat-colour
    /// turntable.
    ModelViewer* viewer = nullptr;

    /// The sprite viewer a sprite's preview goes to; null: the plain image.
    SpriteViewer* sprite_view = nullptr;

    /// The sound viewer a sound's preview goes to; null: the plain waveform.
    SoundViewer* sound_view = nullptr;

    /// The music player a song's preview goes to; null: no preview.
    MusicViewer* music_view = nullptr;

    /// The most thumbnails made in one frame; the rest draw the panel's
    /// placeholder and are made in the next frames.
    static constexpr int thumbs_per_frame = 4;

    // ---- AssetSource ----
    std::vector<std::string> kinds() const override;
    std::vector<retroeng::editor::AssetEntry> enumerate(
        const std::string& kind) override;
    void draw_preview(const retroeng::editor::AssetEntry& entry,
                      const retroeng::Vec2& size) override;
    bool draw_thumbnail(const retroeng::editor::AssetEntry& entry,
                        const retroeng::Vec2& size) override;
    std::optional<std::string> path_of(
        const retroeng::editor::AssetEntry& entry) override;
    std::optional<std::string> override_blocker(
        const retroeng::editor::AssetEntry& entry) override;
    std::vector<std::string> override_asset(
        const retroeng::editor::AssetEntry& entry,
        const std::string& mod_folder) override;

    /// The .3D files of the model archives ("LASER1.3D"), for the tables'
    /// model combos.
    std::vector<std::string> model_files();

    /// The asset keys MAP.<n> uses: its props' models and their faces' texture
    /// records, its sprites. Robots and the ground are left out.
    std::optional<std::vector<std::string>> map_keys(
        const formats::MapFile& map);

    /// Lets the preview's and the thumbnails' GPU textures go (the panel
    /// closed, the editor quitting).
    void forget();

    /// Frees the thumbnails let go last frame; called before a frame draws any.
    void free_retired();

private:
    /// The preview texture's record size (C# _imageSize).
    struct ImageSize {
        int width = 0;
        int height = 0;
        int frames = 0;
        int ms_per_frame = 0;
    };

    /// The most thumbnails kept past those drawn this frame (GPU textures at
    /// their record's size, model triangles).
    static constexpr int thumbnail_cap = 256;

    /// A kept thumbnail: a texture or a mesh.
    struct Thumbnail {
        retroeng::render::TextureHandle image;
        int width = 0;
        int height = 0;
        int frames = 0;
        std::unique_ptr<retroeng::editor::MeshPreview> mesh;
    };

    /// The bank and record an entry id ("301/012") names.
    static std::pair<int, int> record_of(const std::string& id);

    std::vector<retroeng::editor::AssetEntry> records(
        const std::string& kind);

    /// The TEXTURE.NNN banks in the data folder, in number order.
    std::vector<int> banks();
    const std::vector<formats::TextureStackRecord>& bank_records(int bank);
    const formats::TextureStackRecord* record(const std::string& id);

    const formats::Palette& palette();

    /// A record as RGBA, frames stacked downwards: the palette's colours,
    /// index 0 a hole (alpha 0) holding the haze colour.
    std::vector<std::uint8_t> rgba(
        const formats::TextureStackRecord& record);

    /// The record's mod file: the mod's own when one has it, else the DOS
    /// record as a PNG.
    std::pair<std::string, std::vector<std::uint8_t>> texture_file(
        const retroeng::editor::AssetEntry& entry);

    std::vector<retroeng::editor::AssetEntry> model_entries();
    static std::pair<retroeng::editor::AssetOrigin, std::optional<std::string>>
    model_origin(const std::string& name);
    std::vector<retroeng::editor::AssetEntry> sound_entries();
    /// The loose songs: TITLE.HMI and the T*.HMI tracks.
    std::vector<retroeng::editor::AssetEntry> song_entries();
    static std::vector<retroeng::editor::AssetEntry> table_entries();
    static std::pair<std::string, std::vector<std::uint8_t>> table_file(
        const std::string& name);

    static std::pair<retroeng::editor::AssetOrigin, std::optional<std::string>>
    origin_of(const std::string& path);

    std::optional<std::string> mod_path(
        const retroeng::editor::AssetEntry& entry) const;
    /// A mod's file: in its folder when there, else its ZIP (the folder lies
    /// over the ZIP).
    std::optional<std::string> mod_file(const std::string& mod,
                                        const std::string& path) const;

    /// A record could be listed as a wall or as a sprite: both keys.
    static void add_record(std::unordered_set<std::string>& keys, int bank,
                           int record);

    /// What the preview of entry draws, made once when it is selected.
    void prepare(const retroeng::editor::AssetEntry& entry);
    void forget_preview();
    /// The entry's thumbnail, made and kept when it is not yet; null when
    /// this frame made thumbs_per_frame already.
    Thumbnail* thumb(const retroeng::editor::AssetEntry& entry);
    /// A thumbnail kept; past the cap the least recently drawn is retired.
    void keep(const std::string& key, Thumbnail thumbnail);
    Thumbnail make_thumbnail(const retroeng::editor::AssetEntry& entry);

    /// The record's ENHANCED material: the save mod's own entry (or inherit)
    /// and what is in effect; Edit > Undo takes a change back.
    static void material_combo(MaterialEdits& materials,
                               const retroeng::editor::AssetEntry& entry);
    static void waveform(const std::vector<float>& wave,
                         const retroeng::Vec2& size);

    std::unique_ptr<retroeng::editor::MeshPreview> mesh(const std::string& name);
    retroeng::Vec3 palette_colour(int index);
    /// A record's mean colour over its non-hole pixels.
    retroeng::Vec3 average(int bank, int record);
    /// rgba (width x height) with each pixel made k x k.
    static std::vector<std::uint8_t> blow_up(
        const std::vector<std::uint8_t>& rgba, int width, int height, int k);

    /// A clip's bytes as the archive holds them; null when empty.
    std::optional<std::vector<std::uint8_t>> sound_bytes(
        const std::string& name);
    /// A clip's peak level per column (unsigned 8-bit samples, 128 silence).
    std::vector<float> wave(const std::string& name);

    formats::GameData& data_;
    retroeng::render::Renderer* renderer_ = nullptr;
    std::string mods_dir_;

    std::map<int, std::vector<formats::TextureStackRecord>> bank_cache_;
    std::map<std::pair<int, int>, retroeng::Vec3> averages_;
    std::optional<formats::Palette> palette_;

    // The preview shown: its entry and what was made for it.
    std::string preview_key_;
    retroeng::render::TextureHandle image_;
    ImageSize image_size_;
    std::unique_ptr<retroeng::editor::MeshPreview> mesh_;
    std::vector<float> wave_;
    std::optional<std::string> text_;

    // The list's thumbnails by entry key; the ones let go, freed next frame
    // (this frame's draws may still name their textures).
    ThumbCache<Thumbnail> thumbs_{thumbnail_cap};
    // How many thumbnails ImGui frame thumb_frame_ made.
    int thumb_frame_ = -1;
    int thumbs_made_ = 0;
};

}  // namespace skynet::editor
