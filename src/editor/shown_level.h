#pragma once

// The level shown in the view: one instance's map drawn as the game draws it
// (robots static, nothing ticks), its pick targets, and the GPU resources that
// go with it.

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>

#include "retroeng/core/world_definition.h"
#include "retroeng/render/renderer.h"
#include "render/enhanced/enhanced_effects.h"
#include "editor/surfaces.h"

namespace skynet {
class Level;
}

namespace skynet::editor {

class EditorPrefs;
class EditorArena;
class EditorRobots;
class EditorSession;
class EditorWindow;
class EntityPicking;
class FlatLevel;
class WindowReveal;
struct ViewChoices;

class ShownLevel {
public:
    ShownLevel(EditorSession& session, EditorWindow& window,
               const EditorPrefs& prefs, const ViewChoices& view,
               WindowReveal& reveal);
    ~ShownLevel();

    ShownLevel(const ShownLevel&) = delete;
    ShownLevel& operator=(const ShownLevel&) = delete;

    /// The level's GPU resources were released, the level itself still there.
    std::function<void()> released;

    Level* level() const { return level_.get(); }
    EntityPicking* picking() const { return picking_.get(); }
    /// How the view draws the solids (View > Look's FLAT).
    Surfaces surfaces() const;
    /// The shown instance's id; null: none.
    const std::optional<std::string>& instance() const { return instance_; }
    /// The document's layer of the shown instance.
    std::optional<std::string> layer() const;
    // The enhanced look's lights, as the game gathers them.
    enhanced::EnhancedEffects& effects() { return effects_; }

    /// `info`'s level in place of none: baked from the edits, else its stored
    /// block; false (logged) when it does not load.
    bool load(const retroeng::WorldInstance& info);

    /// The level and what was made for it let go; mark() follows.
    void unload();
    /// The level alone let go (a preview takes the view); mark() follows.
    void unload_for_preview();
    /// Every GPU resource made from here on goes with the level.
    void mark();
    /// Those resources, and the level's palette tables in the renderer.
    void release_resources();
    void clear_tables();

    /// The look and ENHANCED OPTIONS on the shown level, as the game's
    /// ApplyLook (no rebuild): load, and a setting changed in Preferences.
    void apply_look();
    /// The View menu's sprites on the shown level.
    void apply_sprites();

    /// The level and its robots; `clock_ms`: the records' clock (null: their
    /// own), `pixel`: one pixel's angle.
    void draw(const retroeng::Vec3& eye, float pixel,
              const std::optional<std::int64_t>& clock_ms);
    /// The view distance of the preferences on the level.
    void follow_distance();

    /// What a click in the shown level goes through: its hidden and locked
    /// entities.
    std::set<int> unpickable() const;

private:
    std::optional<float> far_override() const;

    EditorSession& session_;
    EditorWindow& window_;
    const EditorPrefs& prefs_;
    const ViewChoices& view_;
    WindowReveal& reveal_;

    enhanced::EnhancedEffects effects_;
    retroeng::render::Renderer::Scope scope_;
    std::unique_ptr<Level> level_;
    std::optional<std::string> instance_;
    /// The sprites View > Sprites hides (the level's draw reads it).
    std::unordered_set<int> hidden_sprites_;
    std::unique_ptr<EntityPicking> picking_;
    /// The shown level's robots, as the game stands them (View > Robots);
    /// null: hidden.
    std::unique_ptr<EditorRobots> robots_;
    /// The jeeps, HKs and players on the shown level's deathmatch markers.
    std::unique_ptr<EditorArena> arena_;
    /// The FLAT look's solids; null in the textured looks.
    std::unique_ptr<FlatLevel> flat_;
};

}  // namespace skynet::editor
