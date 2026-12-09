#include "editor/robot_tables.h"

#include <cstdint>
#include <cstdio>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "imgui.h"
#include "editor/model_subject.h"
#include "formats/ais_data.h"

namespace skynet::editor {

namespace {

using formats::EnemyType;

constexpr ImGuiTableFlags table_flags =
    ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
    ImGuiTableFlags_SizingStretchProp;

constexpr const char* record_names[] = {
    "model", "+0x04", "state", "segments", "death spec", "parameter block",
    "stand height",
};

std::string int_text(int value) { return std::to_string(value); }

std::string hex_text(std::uint32_t value) {
    char text[32];
    std::snprintf(text, sizeof text, "0x%X",
                  static_cast<unsigned int>(value));
    return text;
}

void optional(std::vector<RobotField>& fields, const char* name,
              const std::optional<int>& value) {
    if (value) {
        fields.push_back({RobotTables::ai, name, int_text(*value)});
    }
}

std::string join(const std::vector<std::string>& words) {
    std::string out;
    for (const std::string& word : words) {
        if (!out.empty()) {
            out += ", ";
        }
        out += word;
    }
    return out;
}

}  // namespace

std::vector<RobotField> RobotTables::fields(const EnemyType& type) {
    std::vector<RobotField> fields;
    fields.push_back({row, "type", int_text(type.index)});
    fields.push_back({row, "name", type.name});
    fields.push_back({row, "model", type.model_file});

    for (std::size_t i = 0; i < type.record.size(); ++i) {
        const char* name =
            i < std::size(record_names) ? record_names[i] : "?";
        fields.push_back({row, "dw" + std::to_string(i) + " (" + name + ")",
                          hex_text(type.record[i])});
    }

    const std::map<int, std::string>& names = ModelSubject::state_names();
    const auto state_name = names.find(type.state);
    fields.push_back({ai, "state",
                      state_name != names.end()
                          ? int_text(type.state) + " (" + state_name->second + ")"
                          : int_text(type.state)});
    fields.push_back({ai, "hit points", int_text(type.hit_points)});
    optional(fields, "speed", type.speed);
    optional(fields, "near", type.near);
    optional(fields, "turn", type.turn);
    optional(fields, "axis", type.axis);
    optional(fields, "angle min", type.angle_min);
    optional(fields, "angle max", type.angle_max);
    optional(fields, "range", type.range);
    optional(fields, "altitude", type.altitude);
    optional(fields, "vertical accel", type.vertical_accel);
    optional(fields, "avoid radius", type.avoid_radius);
    optional(fields, "forward speed", type.forward_speed);
    if (type.fire) {
        const formats::AisFire& fire = *type.fire;
        fields.push_back({ai, "fire muzzle",
                          int_text(fire.muzzle_x) + ", " +
                              int_text(fire.muzzle_y) + ", " +
                              int_text(fire.muzzle_z)});
        fields.push_back({ai, "fire ammo", int_text(fire.ammo)});
        fields.push_back({ai, "fire speed", int_text(fire.speed)});
        fields.push_back({ai, "fire rate", int_text(fire.rate)});
        fields.push_back({ai, "fire range", int_text(fire.range)});
        fields.push_back({ai, "aim gate", int_text(fire.aim_gate)});
    }

    fields.push_back(
        {ai, "script", type.script_va ? hex_text(*type.script_va) : "none"});
    optional(fields, "engine sound", type.engine_sound);

    std::vector<std::string> events;
    events.reserve(type.events.size());
    for (const formats::AisFrameEvent& event : type.events) {
        events.push_back(std::to_string(event.frame) + ": sound " +
                         std::to_string(event.sound));
    }
    fields.push_back({ai, "frame events",
                      events.empty() ? "none" : join(events)});

    std::vector<std::string> death;
    death.reserve(type.death.size());
    for (const formats::EnemyDeathPart& part : type.death) {
        death.push_back("type " + std::to_string(part.type) + " at " +
                        std::to_string(part.x) + "," + std::to_string(part.y) +
                        "," + std::to_string(part.z));
    }
    fields.push_back({ai, "death parts", death.empty() ? "none" : join(death)});

    for (std::size_t i = 0; i < type.segments.size(); ++i) {
        const formats::EnemySegment& segment = type.segments[i];
        fields.push_back({segments,
                          "segment " + std::to_string(i),
                          "type " + std::to_string(segment.child_type) +
                              " at " + std::to_string(segment.x) + "," +
                              std::to_string(segment.y) + "," +
                              std::to_string(segment.z) + "; pitch " +
                              std::to_string(segment.pitch) + ", yaw " +
                              std::to_string(segment.yaw) + ", roll " +
                              std::to_string(segment.roll)});
    }

    for (std::size_t i = 0; i < type.params.size(); ++i) {
        fields.push_back({block, "param " + std::to_string(i),
                          int_text(type.params[i])});
    }

    return fields;
}

void RobotTables::draw(const EnemyType& type) {
    const std::vector<RobotField> all = fields(type);
    std::size_t start = 0;
    while (start < all.size()) {
        const std::string section = all[start].section;
        std::size_t end = start;
        while (end < all.size() && all[end].section == section) {
            ++end;
        }
        const std::size_t first = start;
        start = end;

        const bool open = section == row || section == ai;
        if (!ImGui::CollapsingHeader(
                section.c_str(),
                open ? ImGuiTreeNodeFlags_DefaultOpen
                     : ImGuiTreeNodeFlags_None)) {
            continue;
        }

        const std::string table_id = "##" + section;
        if (!ImGui::BeginTable(table_id.c_str(), 2, table_flags)) {
            continue;
        }

        ImGui::TableSetupColumn("field", ImGuiTableColumnFlags_WidthStretch,
                                0.35f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch,
                                0.65f);
        for (std::size_t row_index = first; row_index < end; ++row_index) {
            const RobotField& field = all[row_index];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(field.name.c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(field.value.c_str());
        }

        ImGui::EndTable();
    }
}

}  // namespace skynet::editor
