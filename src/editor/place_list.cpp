#include "editor/place_list.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <exception>
#include <string_view>

#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "editor/editor_session.h"
#include "editor/editor_world.h"
#include "editor/place_info.h"
#include "editor/selection.h"
#include "editor/shown_level.h"
#include "editor/view_click.h"
#include "editor/view_picker.h"
#include "formats/map_file.h"

namespace skynet::editor {

namespace {

/// A palette kind by its --place name (prop, robot, pickup, marker, light,
/// sprite), case-insensitive.
std::optional<PlaceKind> place_kind_of(std::string_view name) {
    std::string lower(name);
    std::transform(
        lower.begin(), lower.end(), lower.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "prop") {
        return PlaceKind::Prop;
    }
    if (lower == "robot") {
        return PlaceKind::Robot;
    }
    if (lower == "pickup") {
        return PlaceKind::Pickup;
    }
    if (lower == "marker") {
        return PlaceKind::Marker;
    }
    if (lower == "light") {
        return PlaceKind::Light;
    }
    if (lower == "sprite") {
        return PlaceKind::Sprite;
    }
    return std::nullopt;
}

std::string trim(std::string_view text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return "";
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1));
}

}  // namespace

const char* PlaceList::tab_name(PlaceKind kind) {
    switch (kind) {
        case PlaceKind::Prop:
            return "Props";
        case PlaceKind::Robot:
            return "Robots";
        case PlaceKind::Pickup:
            return "Pickups";
        case PlaceKind::Marker:
            return "Markers";
        case PlaceKind::Light:
            return "Lights";
        case PlaceKind::Sprite:
            return "Sprites";
    }
    return "Props";
}

PlaceList::PlaceList(EditorSession& session, ShownLevel& shown, Selection& selection,
                     ViewPicker& picker, ViewClick& click)
    : session_(session), shown_(shown), selection_(selection), picker_(picker), click_(click) {}

void PlaceList::set_kind(PlaceKind kind) {
    kind_ = kind;
    click_.armed.reset();
}

std::vector<const PlaceItem*> PlaceList::shown_items(const PlaceInfo& info) {
    std::vector<const PlaceItem*> items;
    for (const PlaceItem& item : palette()) {
        if (info.matches(item, filter_)) {
            items.push_back(&item);
        }
    }
    return items;
}

bool PlaceList::armed(const PlaceItem& item) const {
    return click_.armed && click_.armed->kind == item.kind && click_.armed->label == item.label;
}

void PlaceList::toggle(const PlaceItem& item) {
    if (armed(item)) {
        click_.armed.reset();
    } else {
        click_.armed = item;
    }
}

std::string PlaceList::armed_label() const {
    return click_.armed ? trim(click_.armed->label) : std::string();
}

std::string PlaceList::hint() const {
    if (click_.armed) {
        return "Click in the view to place " + armed_label() + " (Esc stops).";
    }
    return "Pick an item, then click in the view; or drag it into the view.";
}

PlaceArm PlaceList::arm(const std::string& spec) {
    const std::size_t colon = spec.find(':');
    const std::string kind_text =
        colon == std::string::npos ? spec : spec.substr(0, colon);
    const std::string text =
        colon == std::string::npos ? "" : spec.substr(colon + 1);
    const std::optional<PlaceKind> kind = place_kind_of(kind_text);
    if (!kind) {
        retroeng::Log::error(
            "Edit", "--place " + spec + ": no palette " + kind_text +
                        " (prop, robot, pickup, marker, light, sprite)");
        return PlaceArm::NoPalette;
    }

    set_kind(*kind);
    std::string lower(text);
    std::transform(
        lower.begin(), lower.end(), lower.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const PlaceItem& item : palette()) {
        std::string label(item.label);
        std::transform(
            label.begin(), label.end(), label.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (label.find(lower) != std::string::npos) {
            click_.armed = item;
            break;
        }
    }
    if (!click_.armed) {
        retroeng::Log::error("Edit", "--place " + spec + ": nothing in the " +
                                         kind_text + " palette matches");
        return PlaceArm::NoMatch;
    }
    retroeng::Log::info(
        "Edit", "Armed " + kind_text + ": " + trim(click_.armed->label));
    return PlaceArm::Armed;
}

std::optional<int> PlaceList::place_at(float x, float y, float width,
                                        float height) {
    if (!click_.armed) {
        return std::nullopt;
    }
    const PlaceItem item = *click_.armed;
    const std::optional<retroeng::Vec3> point =
        picker_.place_point(x, y, width, height);
    if (!point) {
        char line[128];
        std::snprintf(line, sizeof(line),
                      "Place at %.0f, %.0f: nothing under the pointer", x, y);
        retroeng::Log::info("Edit", line);
        return std::nullopt;
    }
    return put_down(item, *point);
}

std::optional<int> PlaceList::place_ahead(const PlaceItem& item, float width,
                                          float height) {
    const std::optional<retroeng::Vec3> point =
        picker_.place_point(width * 0.5f, height * 0.5f, width, height);
    if (!point) {
        retroeng::Log::info("Edit", "Place ahead: the camera looks at nothing");
        return std::nullopt;
    }
    return put_down(item, *point);
}

const std::vector<PlaceItem>& PlaceList::palette() {
    static const std::vector<PlaceItem> none;
    if (!session_.doc()) {
        return none;
    }
    const std::optional<std::string> layer = shown_.layer();
    if (!layer) {
        return none;
    }

    const std::size_t edits =
        static_cast<std::size_t>(session_.layer_version(*layer));
    if (palette_layer_ != *layer || palette_edits_ != edits ||
        palette_kind_ != kind_) {
        palette_layer_ = *layer;
        palette_edits_ = edits;
        palette_kind_ = kind_;
        palette_ = PlacePalette::items(kind_, session_.doc()->map(*layer),
                                       session_.arena_open());
    }
    return palette_;
}

std::optional<int> PlaceList::put_down(const PlaceItem& item,
                                        const retroeng::Vec3& at) {
    const std::optional<std::string> layer = shown_.layer();
    if (!layer || !session_.doc()) {
        return std::nullopt;
    }

    std::optional<int> key;
    try {
        key = PlacePalette::place(*session_.doc(), *layer, item, at);
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit", std::string("Place: ") + e.what());
        return std::nullopt;
    }
    if (!key) {
        return std::nullopt;
    }

    selection_.select(OutlinerItem{*shown_.instance(), *key});
    char line[256];
    std::snprintf(line, sizeof(line), "Placed %s as %s @%d at %.0f,%.0f,%.0f",
                  trim(item.label).c_str(), layer->c_str(), *key,
                  static_cast<double>(at.x), static_cast<double>(at.y),
                  static_cast<double>(at.z));
    retroeng::Log::info("Edit", line);
    return key;
}

}  // namespace skynet::editor
