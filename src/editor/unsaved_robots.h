#pragma once

// Port of SkyNet.Edit/UnsavedRobots.cs: the Tables grid's robot types in
// effect before File > Save writes them. While the robots grid holds unsaved
// rows, GameTables::set_robot_resolver gives them, so the shown level, Play >
// Preview and the checks build robots of a type just made unique or changed;
// once saved, or undone to the files, the resolver before is back.
//
//   robots grid edited -> rows as robots/*.json in memory -> RobotResolver
//   -> Ais, EnemyTypes, bake
//
// The TablesWindow has one edited callback (the C# event's one subscriber
// here); this chains it and restores both it and the resolver on disposal.

#include <functional>

#include "data/game_tables.h"

namespace skynet::editor {

class TableGrid;
class TablesWindow;

class UnsavedRobots {
public:
    explicit UnsavedRobots(TablesWindow& tables);
    ~UnsavedRobots();

    UnsavedRobots(const UnsavedRobots&) = delete;
    UnsavedRobots& operator=(const UnsavedRobots&) = delete;

    /// Raised after the robot types in effect changed (the app builds the
    /// shown level again).
    std::function<void()> changed;

private:
    void edited(TableGrid& grid);

    TablesWindow* tables_ = nullptr;
    data::GameTables::RobotResolver previous_;
    std::function<void(TableGrid&)> previous_edited_;
};

}  // namespace skynet::editor
