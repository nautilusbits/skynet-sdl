// Port of SkyNet.Game/Mods/ModelLod.cs: the levels of detail's settings, their
// sidecar and the picking with its hysteresis (see lod_settings.h).

#include "assets/mods/lod_settings.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/virtual_file_system.h"

namespace skynet::mods {

LodSettings LodSettings::defaults() {
    LodSettings settings;
    settings.screen = {0.25f, 0.08f};
    settings.hysteresis = 0.1f;
    return settings;
}

std::string LodSettings::file_name(const std::string& name, int level) {
    return name + ".lod" + std::to_string(level);
}

bool LodSettings::same_mod(const retroeng::VirtualFileSystem& files,
                           const std::string& main, const std::string& level) {
    const std::shared_ptr<retroeng::VfsMountInfo> a = files.resolve(main);
    const std::shared_ptr<retroeng::VfsMountInfo> b = files.resolve(level);
    if (!a || !b) {
        return a == b;
    }
    return a->name == b->name;
}

LodSettings LodSettings::parse(const retroeng::JsonItem& value) {
    if (value.kind() == retroeng::JsonKind::String) {
        const std::string word = value.as_string();
        if (word == "off") {
            return LodSettings{};
        }
        throw std::runtime_error("lod '" + word + "' (an object or \"off\")");
    }

    LodSettings settings = defaults();
    for (const retroeng::JsonMember& member : value.as_object().members()) {
        const std::string& key = member.first;
        const retroeng::JsonItem& item = *member.second;
        if (key == "screen") {
            std::vector<float> screen;
            for (const retroeng::JsonPtr& entry : item.as_array().items()) {
                screen.push_back(static_cast<float>(entry->as_double()));
            }
            settings.screen = std::move(screen);
        } else if (key == "hysteresis") {
            settings.hysteresis = static_cast<float>(item.as_double());
        } else if (key == "comment") {
            // A note for the mod's author.
        } else {
            throw std::runtime_error("lod: unknown key '" + key + "'");
        }
    }

    if (settings.screen.size() > static_cast<std::size_t>(max_levels)) {
        throw std::runtime_error("lod: at most " + std::to_string(max_levels) +
                                 " screen thresholds");
    }

    for (std::size_t i = 0; i < settings.screen.size(); ++i) {
        const float threshold = settings.screen[i];
        if (!(threshold > 0.0f && threshold <= 1.0f) ||
            (i > 0 && threshold >= settings.screen[i - 1])) {
            throw std::runtime_error(
                "lod: screen thresholds descending, each in (0, 1]");
        }
    }

    if (!(settings.hysteresis >= 0.0f &&
          settings.hysteresis < max_hysteresis)) {
        throw std::runtime_error("lod: hysteresis in [0, " +
                                 std::to_string(max_hysteresis) + ")");
    }

    return settings;
}

LodSettings LodSettings::parse(std::string_view json) {
    return parse(retroeng::JsonItem::parse(json, true));
}

LodSettings LodSettings::parse_file(std::string_view json) {
    const retroeng::JsonItem root = retroeng::JsonItem::parse(json, true);
    LodSettings settings = defaults();
    for (const retroeng::JsonMember& member : root.as_object().members()) {
        const std::string& key = member.first;
        if (key == "lod") {
            settings = parse(*member.second);
        } else if (key == "comment") {
            // A note for the mod's author.
        } else {
            throw std::runtime_error("unknown key '" + key + "'");
        }
    }

    return settings;
}

int LodSettings::pick(int current, float fraction) const {
    int level = 0;
    for (std::size_t k = 0; k < screen.size(); ++k) {
        const float band = current < 0
                               ? 1.0f
                               : (static_cast<int>(k) < current
                                      ? 1.0f + hysteresis
                                      : 1.0f - hysteresis);
        if (fraction >= screen[k] * band) {
            break;
        }

        level = static_cast<int>(k) + 1;
    }

    return level;
}

LodView LodView::of(const retroeng::Vec3& eye, float fov_y) {
    LodView view;
    view.eye = eye;
    view.focus = fov_y > 0.0f ? 0.5f / std::tan(fov_y / 2.0f) : 0.0f;
    return view;
}

float LodView::fraction(const retroeng::Vec3& centre, float size) const {
    if (focus <= 0.0f) {
        return std::numeric_limits<float>::infinity();
    }

    const float distance = std::max((eye - centre).length(), 1.0f);
    return size * focus / distance;
}

}  // namespace skynet::mods
