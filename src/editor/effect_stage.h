#pragma once

// Port of SkyNet.Edit/EffectStage.cs: the Effects window's preview, one effect
// run by the game's own effect code (enhanced::EffectPreview) with the
// window's row, at ViewerTarget::place() (far from the level) in the window's
// own view target over a dark backdrop. The camera orbits the effect as the
// Model Viewer's does.
//
//   EffectsWindow::step --> show(row) / advance(dt) --> EffectPreview::spawn/advance
//   EffectsWindow --> picture(size) --> EditorApp::present --> Render
//       --> EffectPreview::draw(row) --> ViewerTarget::draw(orbit camera)

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/handles.h"
#include "data/table_rows.h"
#include "editor/table_grid.h"
#include "editor/viewer_target.h"
#include "render/enhanced/effect_preview.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::editor {

class EffectStage {
public:
    explicit EffectStage(retroeng::render::Renderer& renderer);
    ~EffectStage();

    EffectStage(const EffectStage&) = delete;
    EffectStage& operator=(const EffectStage&) = delete;

    /// Whether the last row handed over reads (false: the preview keeps the
    /// one before).
    bool row_reads() const { return row_reads_; }

    /// What the 3D area says over the preview: how to drive it, or why it
    /// shows nothing.
    std::string hint() const;

    /// Shows effect `key` as `row`'s cells (`columns`) say; a row equal to the
    /// last one shown keeps the running effect.
    void show(std::string_view key, const std::vector<GridColumn>& columns,
              const Row& row);

    /// Fires the shown effect once more (a one-shot effect: an explosion).
    void trigger();

    /// Runs the shown effect `seconds` on (paused: 0); a one-shot effect that
    /// ended starts again.
    void advance(float seconds);

    /// The 3D area at the cursor, `size` points: the picture, turned and
    /// zoomed by the mouse.
    void picture(const retroeng::Vec2& size);

    /// Queues the effect into the frame (before Present, after the Viewport's
    /// view) and the window's view of it over the backdrop; no effect in the
    /// original look.
    void render();

    /// The game's row of a grid row's cells, read as the game reads the file;
    /// nullopt when it would not read.
    static std::optional<data::EffectRow> row_of(
        const std::vector<GridColumn>& columns, const Row& cells);

private:
    /// The 3D area's mouse (right after its item): drag turns, the wheel
    /// zooms, a double-click resets.
    void orbit();

    /// Spawns the shown effect at the viewers' place.
    void spawn();

    /// A lit square under the effect (the enhanced look only): its lights
    /// fall on it.
    void draw_floor(bool lit);

    retroeng::render::Renderer* renderer_;
    // The game's preview of one effect, and the window's 3D picture.
    enhanced::EffectPreview preview_;
    ViewerTarget view_;
    // The floor under the effect, made once.
    retroeng::render::MeshHandle floor_;
    // The shown effect's key and the last row that reads.
    std::optional<std::string> key_;
    std::optional<data::EffectRow> row_;
    // The camera about the effect's centre: turned, raised, and how far
    // (times the distance that fits it in the area).
    float yaw_;
    float pitch_;
    float zoom_ = 1.0f;
    bool row_reads_ = true;
};

}  // namespace skynet::editor
