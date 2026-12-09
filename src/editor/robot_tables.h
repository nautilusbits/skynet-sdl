#pragma once

// Port of SkyNet.Edit/RobotAssets.cs's RobotTables: a robot's enemy-table row
// and AI parameters as read-only property tables (section, field, value), one
// row per field so a value cell can become an editor later.

#include <string>
#include <vector>

namespace skynet::formats {
struct EnemyType;
}

namespace skynet::editor {

/// One field of a robot's property table: its section, name and value as shown.
struct RobotField {
    std::string section;
    std::string name;
    std::string value;
};

/// A robot's enemy-table row and AI parameters as read-only property tables.
class RobotTables {
public:
    static constexpr const char* row = "Enemy table row";
    static constexpr const char* ai = "AI parameters";
    static constexpr const char* segments = "Segments";
    static constexpr const char* block = "Parameter block";

    /// Every field of `type`, by section.
    static std::vector<RobotField> fields(const formats::EnemyType& type);

    /// The tables, one collapsing section each (the row and the AI open).
    static void draw(const formats::EnemyType& type);
};

}  // namespace skynet::editor
