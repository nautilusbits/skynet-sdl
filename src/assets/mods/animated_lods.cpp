// Port of SkyNet.Game/Mods/AnimatedLods.cs: an animated model's levels of detail
// merged onto its own skeleton (see animated_lods.h).

#include "assets/mods/animated_lods.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <utility>

#include "retroeng/core/log.h"

namespace skynet::mods {

namespace {

using retroeng::AnimatedModel;
using retroeng::AnimatedPart;
using retroeng::AnimatedSkin;

/// The main skin holding every joint of the level's `skin`, and each joint's
/// index in it; nullopt: none.
std::optional<std::pair<int, std::vector<std::uint16_t>>> skin_of(
    const AnimatedModel& main, const AnimatedSkin& skin,
    const std::vector<int>& nodes) {
    for (std::size_t s = 0; s < main.skins().size(); ++s) {
        const std::vector<int>& main_joints = main.skins()[s].joints;
        std::vector<std::uint16_t> joints(skin.joints.size(), 0);
        bool all = true;
        for (std::size_t j = 0; j < joints.size() && all; ++j) {
            const int index = skin.joints[j];
            const int node = index >= 0 && static_cast<std::size_t>(index) <
                                               nodes.size()
                                 ? nodes[static_cast<std::size_t>(index)]
                                 : -1;
            int at = -1;
            if (node >= 0) {
                for (std::size_t k = 0; k < main_joints.size() && at < 0; ++k) {
                    if (main_joints[k] == node) {
                        at = static_cast<int>(k);
                    }
                }
            }
            all = at >= 0;
            joints[j] = static_cast<std::uint16_t>(std::max(at, 0));
        }

        if (all) {
            return std::make_pair(static_cast<int>(s), std::move(joints));
        }
    }

    return std::nullopt;
}

/// The level's parts without morph targets onto the main model's nodes, skins
/// and materials (matched by name); nullopt: a node or joint the main model
/// does not have.
std::optional<std::vector<AnimatedPart>> remap(const AnimatedModel& main,
                                               const AnimatedModel& level) {
    std::vector<int> nodes(level.nodes().size(), -1);
    for (std::size_t n = 0; n < nodes.size(); ++n) {
        nodes[n] = main.find_node(level.nodes()[n].name);
    }

    std::vector<int> materials(level.materials().size(), -1);
    for (std::size_t i = 0; i < materials.size(); ++i) {
        int named = -1;
        for (std::size_t j = 0; j < main.materials().size() && named < 0; ++j) {
            if (!level.materials()[i].name.empty() &&
                level.materials()[i].name == main.materials()[j].name) {
                named = static_cast<int>(j);
            }
        }
        materials[i] = named >= 0
                           ? named
                           : (i < main.materials().size()
                                  ? static_cast<int>(i)
                                  : -1);
    }

    std::vector<AnimatedPart> parts;
    parts.reserve(level.parts().size());
    for (const AnimatedPart& part : level.parts()) {
        // A part with morph targets stays the main file's (decimation keeps no
        // shapes).
        if (part.shapes.size() > 1) {
            continue;
        }

        AnimatedPart mapped = part;
        if (part.material >= 0 &&
            static_cast<std::size_t>(part.material) < materials.size()) {
            mapped.material = std::max(
                materials[static_cast<std::size_t>(part.material)], 0);
        } else {
            mapped.material = 0;
        }

        if (part.skin < 0) {
            if (part.node < 0 ||
                static_cast<std::size_t>(part.node) >= nodes.size() ||
                nodes[static_cast<std::size_t>(part.node)] < 0) {
                return std::nullopt;
            }
            mapped.node = nodes[static_cast<std::size_t>(part.node)];
            parts.push_back(std::move(mapped));
            continue;
        }

        if (!part.joints || part.skin < 0 ||
            static_cast<std::size_t>(part.skin) >= level.skins().size()) {
            return std::nullopt;
        }
        const std::optional<std::pair<int, std::vector<std::uint16_t>>> skin =
            skin_of(main, level.skins()[static_cast<std::size_t>(part.skin)],
                    nodes);
        if (!skin) {
            return std::nullopt;
        }

        std::vector<std::uint16_t> joints(part.joints->size(), 0);
        for (std::size_t i = 0; i < joints.size(); ++i) {
            const std::uint16_t joint = (*part.joints)[i];
            joints[i] = joint < skin->second.size() ? skin->second[joint] : 0;
        }
        mapped.skin = skin->first;
        mapped.joints = std::move(joints);
        parts.push_back(std::move(mapped));
    }

    return parts;
}

}  // namespace

AnimatedLods AnimatedLods::single(
    std::shared_ptr<const retroeng::AnimatedModel> main,
    const LodSettings& settings) {
    AnimatedLods lods;
    std::vector<int> parts;
    for (std::size_t p = 0; p < main->parts().size(); ++p) {
        parts.push_back(static_cast<int>(p));
    }
    lods.parts_.push_back(std::move(parts));
    lods.model_ = std::move(main);
    lods.settings_ = settings;
    return lods;
}

AnimatedLods AnimatedLods::merge(
    std::shared_ptr<const retroeng::AnimatedModel> main,
    const std::vector<const retroeng::AnimatedModel*>& levels,
    const LodSettings& settings, const std::string& path) {
    if (levels.empty()) {
        return single(std::move(main), settings);
    }

    retroeng::AnimatedModelBuilder builder;
    for (const retroeng::AnimatedNode& node : main->nodes()) {
        builder.add_node(node.name, node.parent, node.rest);
    }
    for (const retroeng::GltfImage& image : main->images()) {
        builder.add_image(image);
    }
    for (const retroeng::GltfMaterial& material : main->materials()) {
        builder.add_material(material);
    }
    for (const retroeng::AnimatedSkin& skin : main->skins()) {
        builder.add_skin(skin);
    }
    for (const AnimatedPart& part : main->parts()) {
        builder.add_part(part);
    }
    for (const retroeng::AnimatedClip& clip : main->clips()) {
        builder.add_clip(clip);
    }

    // Main parts with morph targets: every level draws them.
    std::vector<int> morphs;
    for (std::size_t p = 0; p < main->parts().size(); ++p) {
        if (main->parts()[p].shapes.size() > 1) {
            morphs.push_back(static_cast<int>(p));
        }
    }

    std::vector<std::vector<int>> parts;
    std::vector<int> main_parts;
    for (std::size_t p = 0; p < main->parts().size(); ++p) {
        main_parts.push_back(static_cast<int>(p));
    }
    parts.push_back(std::move(main_parts));

    int next = static_cast<int>(main->parts().size());
    for (std::size_t l = 0; l < levels.size(); ++l) {
        std::optional<std::vector<AnimatedPart>> mapped =
            levels[l] != nullptr ? remap(*main, *levels[l]) : std::nullopt;
        if (!mapped) {
            retroeng::Log::warn(
                "Mods", path + ": level " + std::to_string(l + 1) +
                            " has other joints than the main file; levels from "
                            "here not drawn");
            break;
        }

        for (const AnimatedPart& part : *mapped) {
            builder.add_part(part);
        }
        std::vector<int> level_parts;
        level_parts.reserve(mapped->size() + morphs.size());
        for (std::size_t i = 0; i < mapped->size(); ++i) {
            level_parts.push_back(next + static_cast<int>(i));
        }
        level_parts.insert(level_parts.end(), morphs.begin(), morphs.end());
        next += static_cast<int>(mapped->size());
        parts.push_back(std::move(level_parts));
    }

    if (parts.size() == 1) {
        return single(std::move(main), settings);
    }

    try {
        std::shared_ptr<const retroeng::AnimatedModel> merged =
            std::make_shared<const retroeng::AnimatedModel>(builder.build());
        AnimatedLods lods;
        lods.model_ = std::move(merged);
        lods.merged_ = true;
        lods.parts_ = std::move(parts);
        lods.settings_ = settings;
        return lods;
    } catch (const std::exception& e) {
        retroeng::Log::warn("Mods", path + ": levels of detail do not fit (" +
                                        e.what() + "); not drawn");
        return single(std::move(main), settings);
    }
}

const std::vector<int>& AnimatedLods::parts(int level) const {
    const int clamped = std::clamp(level, 0,
                                   static_cast<int>(parts_.size()) - 1);
    return parts_[static_cast<std::size_t>(clamped)];
}

int AnimatedLods::pick(int current, const LodView& view,
                       const retroeng::Mat4& world,
                       const retroeng::render::Bounds& bounds) const {
    if (parts_.size() == 1) {
        return 0;
    }

    const retroeng::Vec3 size = bounds.max - bounds.min;
    const retroeng::Vec3 axis{world(0, 0), world(0, 1), world(0, 2)};
    const float scale = axis.length();
    const float side = std::max(size.x, std::max(size.y, size.z)) * scale;
    const float fraction = view.fraction(
        retroeng::transform((bounds.min + bounds.max) * 0.5f, world), side);
    return std::min(settings_.pick(current, fraction),
                    static_cast<int>(parts_.size()) - 1);
}

}  // namespace skynet::mods
