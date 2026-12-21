#include "editor/shown_level.h"

#include <exception>
#include <vector>

#include "retroeng/core/log.h"
#include "assets/missions/mission_file.h"
#include "data/game_tables.h"
#include "editor/editor_clock.h"
#include "editor/editor_prefs.h"
#include "editor/editor_arena.h"
#include "editor/editor_robots.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/editor_world.h"
#include "editor/entity_picking.h"
#include "editor/flat_level.h"
#include "editor/splash_screen.h"
#include "editor/view_choices.h"
#include "editor/window_reveal.h"
#include "render/enhanced/look_lighting.h"
#include "render/level.h"
#include "world/baking/block_store.h"

namespace skynet::editor {

ShownLevel::ShownLevel(EditorSession& session, EditorWindow& window,
                       const EditorPrefs& prefs, const ViewChoices& view,
                       WindowReveal& reveal)
    : session_(session),
      window_(window),
      prefs_(prefs),
      view_(view),
      reveal_(reveal) {}

ShownLevel::~ShownLevel() = default;

Surfaces ShownLevel::surfaces() const { return view_.surfaces; }

std::optional<std::string> ShownLevel::layer() const {
    return session_.layer_of(instance_);
}

bool ShownLevel::load(const retroeng::WorldInstance& info) {
    const int map = EditorWorld::map_of(info);
    try {
        // A layer edited since it was opened bakes here from the document,
        // without what the outliner hides.
        const formats::MapFile* edits = session_.view_edits(info);
        // Unsaved robot types (UnsavedRobots) bake every map, a stored block
        // has the saved ones.
        const bool stored =
            edits == nullptr && !data::GameTables::robot_resolver();
        std::shared_ptr<const baking::MapBlock> block;
        if (stored && session_.blocks()) {
            block =
                session_.blocks()->load(missions::MissionFile::block_map(info));
        }
        reveal_.step(SplashScreen::map);
        level_ = Level::load(*window_.renderer(), *session_.data(), map,
                             /*static_robots=*/false, block.get(), edits);
    } catch (const std::exception& e) {
        retroeng::Log::error("Edit", info.id + ": " +
                                         missions::MissionFile::map_name(map) +
                                         " does not load (" + e.what() + ")");
        return false;
    }

    if (!level_) {
        return false;
    }

    instance_ = info.id;
    picking_ = std::make_unique<EntityPicking>(level_->map(), level_->block());
    level_->detail = view_.settings.detail;
    level_->far_override = far_override();

    // The robots as the game stands them (View > Robots); the level left them
    // out of its mesh above.
    robots_ = view_.robots ? std::make_unique<EditorRobots>(
                                 *window_.renderer(), *session_.data(), *level_)
                           : nullptr;

    // The vehicles and players the deathmatch markers stand for.
    arena_ = std::make_unique<EditorArena>(*window_.renderer(),
                                           *session_.data(), *level_);

    // FLAT: the level's solids drawn untextured in place of its own.
    flat_.reset();
    if (view_.surfaces == Surfaces::Flat) {
        flat_ = std::make_unique<FlatLevel>(*window_.renderer(), *level_);
        level_->hide_solids = true;
    }

    apply_look();
    return true;
}

void ShownLevel::unload() {
    flat_.reset();
    robots_.reset();
    arena_.reset();
    release_resources();
    if (released) {
        released();
    }
    clear_tables();
    level_.reset();
    instance_.reset();
    picking_.reset();
    effects_.forget();
}

void ShownLevel::unload_for_preview() {
    flat_.reset();
    robots_.reset();
    arena_.reset();
    release_resources();
    if (released) {
        released();
    }
    level_.reset();
    picking_.reset();
    effects_.forget();
}

void ShownLevel::mark() {
    scope_ = window_.renderer()->mark();
}

void ShownLevel::release_resources() {
    window_.renderer()->release(scope_);
}

void ShownLevel::clear_tables() {
    retroeng::render::Renderer& renderer = *window_.renderer();
    renderer.set_shade_table(retroeng::render::TextureHandle{});
    renderer.set_fog(std::nullopt);
    renderer.set_plane_remap(std::nullopt);
    renderer.set_plane_grade(std::nullopt);
}

void ShownLevel::apply_look() {
    if (!level_ || !window_.renderer()) {
        return;
    }

    retroeng::render::Renderer& renderer = *window_.renderer();
    if (view_.settings.look == Look::Enhanced) {
        // As the game's: with the lit haze, baked bounce and probes.
        renderer.set_lighting(
            enhanced::LookLighting::for_level(*level_, view_.settings));
    } else {
        renderer.set_lighting(std::nullopt);
    }

    const bool lit = renderer.lighting().has_value();
    renderer.set_gamma(lit ? retroeng::render::Renderer::default_gamma
                           : view_.settings.gamma());
    renderer.set_anti_aliasing(lit ? view_.settings.anti_aliasing
                                   : retroeng::render::AntiAliasing::Off);
    enhanced::EnhancedEffects::apply(*level_, view_.settings.light_budget,
                                     view_.settings.particles, nullptr,
                                     view_.effects);
    level_->apply(view_.settings.look);

    std::vector<retroeng::render::Material> materials = level_->materials();
    if (lit) {
        for (const retroeng::render::Material& material : materials) {
            renderer.prepare(material);
        }
    }
    reveal_.step(SplashScreen::shaders);
    renderer.warm_up(materials);
    renderer.flush_uploads();
}

void ShownLevel::apply_sprites() {
    if (!level_) {
        return;
    }

    hidden_sprites_.clear();
    if (view_.sprites) {
        return;
    }
    for (const formats::MapEntity& e : level_->map().entities()) {
        const EntityKind kind = EditorWorld::kind_of(e);
        if (kind == EntityKind::Sprite || kind == EntityKind::Pickup) {
            hidden_sprites_.insert(e.file_offset);
        }
    }
}

void ShownLevel::draw(const retroeng::Vec3& eye, float pixel,
                      const std::optional<std::int64_t>& clock_ms) {
    LevelInputs in = level_->as_loaded();
    in.hidden_sprites = &hidden_sprites_;
    in.clock_ms = clock_ms;
    level_->draw(in, eye, pixel);
    if (flat_) {
        flat_->draw(*level_);
    }
    // The robots stand as the game leaves them on entering (View > Robots).
    if (robots_) {
        robots_->draw(now_ns() / 1'000'000);
    }

    // What stands on the markers shows and hides with them (View > Markers).
    if (arena_ && view_.markers) {
        arena_->draw(now_ns() / 1'000'000);
    }
}

void ShownLevel::follow_distance() {
    const std::optional<float> wanted = far_override();
    if (level_->far_override == wanted) {
        return;
    }
    level_->far_override = wanted;
    retroeng::render::Renderer& renderer = *window_.renderer();
    if (renderer.lighting().has_value()) {
        renderer.set_lighting(
            enhanced::LookLighting::for_level(*level_, view_.settings));
    }
    level_->apply(view_.settings.look);
}

std::set<int> ShownLevel::unpickable() const {
    const std::optional<std::string> shown = layer();
    if (!shown || !session_.doc()) {
        return {};
    }
    return session_.doc()->outliner().unpickable(*shown);
}

std::optional<float> ShownLevel::far_override() const {
    return prefs_.draw_distance > 0.0f
               ? std::optional<float>(prefs_.draw_distance)
               : std::nullopt;
}

}  // namespace skynet::editor
