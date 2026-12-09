#include "editor/robot_assets.h"

#include <cctype>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "editor/model_replace.h"
#include "editor/model_subject.h"
#include "editor/model_viewer.h"
#include "formats/ais_data.h"
#include "gameplay/enemies/robot_anims.h"
#include "gameplay/enemies/robot_rig.h"

namespace skynet::editor {

namespace {

using retroeng::editor::AssetEntry;
using retroeng::editor::AssetOrigin;

// The digits of `text` as an int; none when it is empty, has anything but
// digits, or does not fit (C# int.TryParse with NumberStyles.None).
std::optional<int> parse_digits(const std::string& text) {
    if (text.empty()) {
        return std::nullopt;
    }

    int value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        const int digit = c - '0';
        if (value > (1000000000 - digit) / 10) {
            return std::nullopt;
        }
        value = value * 10 + digit;
    }
    return value;
}

}  // namespace

RobotAssets::RobotAssets(std::shared_ptr<const formats::AisData> ais,
                         ModelViewer* viewer)
    : ais_(std::move(ais)), viewer_(viewer) {}

std::string RobotAssets::id(int type) {
    char text[16];
    std::snprintf(text, sizeof text, "%03d", type);
    return text;
}

std::optional<int> RobotAssets::type_of(const std::string& id) {
    return parse_digits(id);
}

std::string RobotAssets::model_of(const formats::EnemyType& type) {
    std::string name = ModelReplace::name_of(
        type.model_file.empty() ? type.name : type.model_file);
    for (char& c : name) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return name;
}

void RobotAssets::segments(const formats::AisData& ais,
                           const formats::EnemyType& type, int depth,
                           std::vector<RobotPart>& parts) {
    if (depth >= max_depth) {
        return;
    }

    const int count = static_cast<int>(ais.types().size());
    for (const formats::EnemySegment& segment : type.segments) {
        const int child = segment.child_type;
        if (child < 0 || child >= count) {
            continue;
        }
        const formats::EnemyType& child_type =
            ais.types()[static_cast<std::size_t>(child)];
        parts.push_back(RobotPart{RobotPartKind::Segment, child,
                                  model_of(child_type)});
        segments(ais, child_type, depth + 1, parts);
    }
}

std::vector<RobotPart> RobotAssets::parts(const formats::AisData& ais,
                                          int type) {
    std::vector<RobotPart> parts;
    const int count = static_cast<int>(ais.types().size());
    if (type < 0 || type >= count) {
        return parts;
    }

    const formats::EnemyType& robot = ais.types()[static_cast<std::size_t>(type)];
    segments(ais, robot, 0, parts);
    std::set<int> seen;
    for (const formats::EnemyDeathPart& wreck : robot.death) {
        const int child = wreck.type;
        if (child < 0 || child >= count || !seen.insert(child).second) {
            continue;
        }
        parts.push_back(RobotPart{RobotPartKind::Wreck, child,
                                  model_of(ais.types()[static_cast<std::size_t>(
                                      child)])});
    }
    return parts;
}

std::vector<RobotClipRow> RobotAssets::clip_map(
    const std::vector<enemies::RobotAnim>& anims,
    const std::vector<std::string>& clips) {
    std::vector<RobotClipRow> rows;
    rows.reserve(anims.size());
    for (const enemies::RobotAnim& anim : anims) {
        const int index = enemies::RobotClips::match(anim.name, clips);
        rows.push_back(
            RobotClipRow{anim.name,
                         index >= 0
                             ? std::optional<std::string>(
                                   clips[static_cast<std::size_t>(index)])
                             : std::nullopt});
    }
    return rows;
}

std::vector<std::string> RobotAssets::kinds() const {
    return {robots};
}

std::vector<AssetEntry> RobotAssets::enumerate(const std::string& kind) {
    std::vector<AssetEntry> entries;
    if (kind != robots || !ais_) {
        return entries;
    }

    // A type that is some robot's segment or wreck part is drawn as part of
    // it, not on its own.
    std::set<int> used;
    for (const formats::EnemyType& type : ais_->types()) {
        for (const formats::EnemySegment& segment : type.segments) {
            used.insert(segment.child_type);
        }
        for (const formats::EnemyDeathPart& wreck : type.death) {
            used.insert(wreck.type);
        }
    }

    const std::map<int, std::string>& states = ModelSubject::state_names();
    for (const formats::EnemyType& type : ais_->types()) {
        if (type.model_file.empty() || used.count(type.index) != 0) {
            continue;
        }

        const auto state = states.find(type.state);
        const std::string group =
            state != states.end() ? state->second
                                  : "state " + std::to_string(type.state);
        const std::string detail =
            type.segments.empty()
                ? "type " + std::to_string(type.index)
                : "type " + std::to_string(type.index) + ", " +
                      std::to_string(type.segments.size()) + " segment(s)";
        entries.emplace_back(robots, id(type.index), type.name, group,
                             AssetOrigin::Base, std::nullopt, detail);
    }
    return entries;
}

void RobotAssets::draw_preview(const AssetEntry& entry,
                               const retroeng::Vec2& size) {
    (void)size;
    const std::optional<int> type = type_of(entry.id);
    if (viewer_ == nullptr || !type || !ais_) {
        ImGui::TextDisabled("No preview.");
        return;
    }

    viewer_->robot_controls(*ais_, *type);
}

bool RobotAssets::draw_thumbnail(const AssetEntry& entry,
                                 const retroeng::Vec2& size) {
    (void)entry;
    (void)size;
    // The C# Dragging hook has no engine counterpart (the panel does not drag
    // assets yet), and the entry has no picture: the panel's placeholder.
    return false;
}

std::optional<std::string> RobotAssets::path_of(const AssetEntry& entry) {
    (void)entry;
    return std::nullopt;
}

std::optional<std::string> RobotAssets::override_blocker(
    const AssetEntry& entry) {
    (void)entry;
    return no_robot_path;
}

std::vector<std::string> RobotAssets::override_asset(
    const AssetEntry& entry, const std::string& mod_folder) {
    (void)entry;
    (void)mod_folder;
    throw std::runtime_error(no_robot_path);
}

}  // namespace skynet::editor
