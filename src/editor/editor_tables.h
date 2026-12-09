#pragma once

// The Tables window over the data set's game tables (Port of
// SkyNet.Edit/EditorApp.Tables.cs), View > Tables, its table.* commands.
//
// The window's sources are TableHints' (weapons, ammo types, pools, impact
// pieces, items, difficulty, robots, sprite models, effects) with
// SoundSettingsSource appended. The robot and sprite model tables come from the
// AssetsHost; a host without them leaves those two tables out. UnsavedRobots
// puts the grid's robot types in effect until File > Save writes them.

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace retroeng {
struct Vec2;
}
namespace retroeng::commands {
class CommandRegistry;
}

namespace skynet::editor {

class AssetsHost;
class EditorEffects;
class EditorLayout;
class EditorSession;
class ModMounts;
class SaveSlot;
class TablesWindow;
class UnsavedRobots;

class EditorTables {
public:
    EditorTables(EditorSession& session, SaveSlot& save_slot, ModMounts& mods,
                 EditorLayout& layout, EditorEffects& effects,
                 retroeng::commands::CommandRegistry& commands);
    ~EditorTables();

    EditorTables(const EditorTables&) = delete;
    EditorTables& operator=(const EditorTables&) = delete;

    /// The Tables window over the data set's tables (C# TablesFor); its table.*
    /// commands registered. `assets` supplies the models (null: read from the
    /// data set).
    void make(AssetsHost* assets);
    /// The Tables window (C# TablesFrame); `at` and `size` as the C# Panels
    /// places them.
    void frame(const retroeng::Vec2& at, const retroeng::Vec2& size,
               AssetsHost* assets);

    /// The window, null until make().
    TablesWindow* window() const { return tables_.get(); }
    /// The tables the window edits, in its order.
    const std::vector<std::string>& names() const { return table_names_; }
    /// The window's View-menu tick.
    bool& visible() { return show_tables_; }

    /// The robots grid's unsaved types changed.
    std::function<void()> robots_changed;

private:
    EditorSession& session_;
    SaveSlot& save_slot_;
    ModMounts& mods_;
    EditorLayout& layout_;
    EditorEffects& effects_;
    retroeng::commands::CommandRegistry& commands_;
    /// The Tables window (made by make()).
    std::unique_ptr<TablesWindow> tables_;
    bool show_tables_ = false;
    /// The tables the window edits, in its order (C# _tableNames).
    std::vector<std::string> table_names_;
    /// The robots grid's unsaved types in effect (C# UnsavedRobots); declared
    /// after the window so it is disposed before it.
    std::unique_ptr<UnsavedRobots> unsaved_robots_;
};

}  // namespace skynet::editor
