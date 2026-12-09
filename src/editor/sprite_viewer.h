#pragma once

// Port of SkyNet.Edit/SpriteViewer.cs: what a sprite is to the game (its pickup
// item, its world size, the open mission's entities showing it) and the Assets
// panel's sprite viewer (T3): the record blown up in the game palette (index 0
// a hole), its frames played or stepped, its key, size and uses, and its model
// mapping.

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/render/handles.h"
#include "data/table_rows.h"
#include "editor/outliner_filter.h"
#include "editor/play_key.h"
#include "formats/map_file.h"

namespace skynet::editor {

class ModelViewer;

/// A sprite's record as the texture bank holds it: one picture of `frames`
/// frame(s), stacked downwards, `ms_per_frame` each.
struct SpriteFrames {
    int width = 0;
    int height = 0;
    int frames = 0;
    int ms_per_frame = 0;
};

class SpriteUsage {
public:
    static constexpr int record_bits = 7;

    /// The sprite index the map and the item table use: bank << 7 | record.
    static int index_of(int bank, int record);

    /// World units per texel: items 1:1, other sprites 2 (as the level draws
    /// them).
    static float units_per_texel(int sprite);

    /// The pickup item `sprite` is ("50cal: weapon MACHINE GUN, 100 ammo (pool
    /// 0)"); none: no item.
    static std::optional<std::string> item(int sprite);

    /// The entities of `maps` (instance, its map) drawn as `sprite`, in
    /// instance then file order.
    static std::vector<OutlinerItem> uses(
        const std::vector<std::pair<std::string, const formats::MapFile*>>&
            maps,
        int sprite);
};

/// What the sprite viewer asks the editor: the open mission's uses, the mapped
/// model's row, the actions.
class SpriteHost {
public:
    virtual ~SpriteHost() = default;

    /// The open mission's entities drawn as `sprite`; none: no mission open.
    virtual std::optional<std::vector<OutlinerItem>> uses(int sprite) = 0;

    /// Selects the entity and flies to it.
    virtual void jump_to(const OutlinerItem& item) = 0;

    /// The sprite_models row of `key` as the Tables grid has it; none: no row.
    virtual std::optional<data::SpriteModelRow> mapped(
        const std::string& key) = 0;

    /// The mod "Replace with 3D model..." writes into; none: none chosen.
    virtual std::optional<std::string> save_mod() = 0;

    /// Asks for a .glb and maps `key` to it.
    virtual void replace_sprite(const std::string& key) = 0;

    /// Shows `key`'s row in the Tables window.
    virtual void edit_row(const std::string& key) = 0;
};

class SpriteViewer : public Playback {
public:
    static constexpr float uses_height = 96.0f;

    SpriteViewer(SpriteHost& host, ModelViewer* viewer);

    /// The frame shown (0-based).
    int frame() const { return frame_; }

    /// Whether an animated record's frames run.
    bool playing() const override { return playing_; }
    void toggle_play() override { playing_ = !playing_; }

    /// Draws the viewer of record `record` of bank `bank`: `image` holds its
    /// `frames` frames stacked downwards.
    void draw(int bank, int record, retroeng::render::TextureHandle image,
              const SpriteFrames& frames);

    /// The sprite_models key of a record: "214/007".
    static std::string sprite_key(int bank, int record);

private:
    void header(const std::string& key, int bank, int record, int sprite,
                const SpriteFrames& frames);
    void uses(int sprite);
    /// "Replace with 3D model...", the row the sprite maps to, and that model
    /// in the Model Viewer window.
    void mapping(const std::string& key, float height);
    /// Play/pause, step, and the frame (animated records only).
    void playback(int frames, int ms_per_frame);

    SpriteHost* host_;
    ModelViewer* viewer_;
    std::string key_;
    bool playing_ = true;
    int frame_ = 0;
    double frame_start_ = 0.0;
};

}  // namespace skynet::editor
