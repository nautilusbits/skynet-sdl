#include "editor/link_lines.h"

#include <array>
#include <cstddef>
#include <string>

#include "retroeng/editor/picking.h"
#include "retroeng/editor/selection_outline.h"
#include "retroeng/render/material.h"
#include "editor/editor_session.h"
#include "editor/editor_window.h"
#include "editor/entity_picking.h"
#include "editor/place_palette.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/trigger_graph.h"
#include "editor/view_choices.h"
#include "formats/map_file.h"
#include "render/level.h"
#include "world/behaviour/behaviour_model.h"

namespace skynet::editor {

namespace {

/// Every link colour group, in the order the trigger chains show them.
constexpr LinkFamily link_families[] = {
    LinkFamily::Trigger, LinkFamily::Mover,   LinkFamily::Light,
    LinkFamily::Exit,    LinkFamily::Mission, LinkFamily::Destruction,
    LinkFamily::Sound,   LinkFamily::Other};

retroeng::Vec4 colour_of(LinkFamily family) {
    const std::array<float, 4> rgba = TriggerChains::colour(family);
    return retroeng::Vec4{rgba[0], rgba[1], rgba[2], rgba[3]};
}

}  // namespace

LinkLines::LinkLines(EditorSession& session, ShownLevel& shown,
                     Selection& selection, EditorWindow& window,
                     const ViewChoices& view)
    : session_(session),
      shown_(shown),
      selection_(selection),
      window_(window),
      view_(view) {}

void LinkLines::draw() {
    if (!view_.links || !shown_.level() || !shown_.instance() ||
        !window_.renderer()) {
        return;
    }

    const std::optional<std::string> layer = shown_.layer();
    const formats::MapFile* map = layer && session_.doc()
                                      ? &session_.doc()->map(*layer)
                                      : &shown_.level()->map();
    if (links_stale_ || links_of_ != selection_.primary()) {
        build();
    }
    if (map == nullptr) {
        return;
    }

    for (const LinkRange& range : link_ranges_) {
        retroeng::render::Material material = retroeng::render::Material::flat(
            range.colour, retroeng::editor::SelectionOutline::state);
        material.unfogged = true;
        window_.renderer()->draw_lines(link_lines_, range.start, range.count,
                                       material);
    }
}

void LinkLines::build() {
    link_vertices_.clear();
    link_ranges_.clear();
    links_of_ = selection_.primary();
    links_stale_ = false;
    if (!shown_.level() || !shown_.instance() || !session_.doc()) {
        return;
    }

    const std::optional<std::string> layer = shown_.layer();
    const formats::MapFile& map =
        layer ? session_.doc()->map(*layer) : shown_.level()->map();
    const std::vector<TriggerChains::Link> links = TriggerChains::links(map);
    for (const LinkFamily family : link_families) {
        link_points_.clear();
        for (const TriggerChains::Link& link : links) {
            if (link.family == family) {
                TriggerChains::arrow(link_points_, centre(link.from),
                                     centre(link.to));
            }
        }
        add_range(colour_of(family));
    }

    if (selection_.primary() && !selection_.primary()->is_instance() &&
        selection_.primary()->instance == *shown_.instance()) {
        link_points_.clear();
        int at = 0;
        const std::vector<int> chain =
            TriggerChains::chain(map, selection_.primary()->entity, at);
        for (std::size_t i = 0; i + 1 < chain.size(); ++i) {
            TriggerChains::arrow(
                link_points_,
                centre(chain[i]) + retroeng::Vec3::unit_y() * 4.0f,
                centre(chain[i + 1]) + retroeng::Vec3::unit_y() * 4.0f, 64.0f);
        }
        add_range(retroeng::Vec4{1.0f, 1.0f, 1.0f, 1.0f});
    }

    if (!link_vertices_.empty()) {
        window_.renderer()->update_mesh(link_lines_, link_vertices_.data(),
                                        link_vertices_.size());
    }
}

void LinkLines::add_range(const retroeng::Vec4& colour) {
    if (link_points_.empty()) {
        return;
    }

    const int start = static_cast<int>(link_vertices_.size());
    for (const retroeng::Vec3& p : link_points_) {
        retroeng::render::Vertex vertex;
        vertex.position = p;
        vertex.uv = retroeng::Vec2{0.0f, 0.0f};
        vertex.colour = 0xFFFFFFFFu;
        link_vertices_.push_back(vertex);
    }
    link_ranges_.push_back(
        LinkRange{start, static_cast<int>(link_points_.size()), colour});
}

retroeng::Vec3 LinkLines::centre(int key) {
    if (shown_.picking()) {
        const retroeng::editor::PickTarget* target =
            shown_.picking()->target(key);
        if (target != nullptr) {
            return (target->min + target->max) * 0.5f;
        }
    }
    if (shown_.level()) {
        const formats::MapEntity* entity =
            shown_.level()->map().try_get_entity_at(key);
        if (entity != nullptr) {
            return behaviour::BehaviourModel::position(*entity);
        }
    }
    return retroeng::Vec3{};
}

void LinkLines::make() {
    link_lines_ = window_.renderer()->create_dynamic_mesh(256);
}

}  // namespace skynet::editor
