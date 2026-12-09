#include "editor/unsaved_robots.h"

#include <stdexcept>
#include <string>
#include <utility>

#include "retroeng/core/log.h"
#include "editor/robot_table_source.h"
#include "editor/table_grid.h"
#include "editor/tables_window.h"

namespace skynet::editor {

UnsavedRobots::UnsavedRobots(TablesWindow& tables)
    : tables_(&tables),
      previous_(data::GameTables::robot_resolver()),
      previous_edited_(tables.edited) {
    tables.edited = [this](TableGrid& grid) {
        if (previous_edited_) {
            previous_edited_(grid);
        }
        edited(grid);
    };
}

UnsavedRobots::~UnsavedRobots() {
    if (tables_ != nullptr) {
        tables_->edited = std::move(previous_edited_);
    }
    data::GameTables::set_robot_resolver(std::move(previous_));
}

void UnsavedRobots::edited(TableGrid& grid) {
    const RobotTableSource* source =
        dynamic_cast<const RobotTableSource*>(&grid.source());
    if (source == nullptr) {
        return;
    }

    try {
        data::GameTables::set_robot_resolver(
            grid.dirty() ? source->resolver(grid.rows()) : previous_);
    } catch (const std::runtime_error& e) {
        retroeng::Log::warn("Edit", std::string("Robots: ") + e.what() +
                                        "; the saved types stay in effect");
        data::GameTables::set_robot_resolver(previous_);
    }

    if (changed) {
        changed();
    }
}

}  // namespace skynet::editor
