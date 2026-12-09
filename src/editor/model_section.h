#pragma once

// The Details panel's model section (EntityModel over ModelReplace): the model
// the selected entities draw, replaced in the save mod or taken back.

#include <string>
#include <vector>

#include "editor/entity_model.h"
#include "formats/map_file.h"

namespace skynet::formats {
class MapFile;
}

namespace skynet::editor {

class EditorSession;
class EditorTables;
class EditorWindow;
class MissionOpener;
class ModelViewerHost;
class SaveSlot;
class TableGrid;
struct ViewChoices;

class ModelSection {
public:
    ModelSection(EditorSession& session, EditorWindow& window,
                 const ViewChoices& view, SaveSlot& save_slot,
                 MissionOpener& opener, EditorTables& tables,
                 ModelViewerHost& model_host);

    void draw(const formats::MapFile& map,
              const std::vector<formats::MapEntity>& entities,
              TableGrid* robots);
    EntityModel model_of(const formats::MapFile& map,
                         const formats::MapEntity& entity, TableGrid* robots);
    std::string replace(const EntityModel& model, const std::string& glb);
    std::string remove(const EntityModel& model);

private:
    TableGrid* sprite_grid(const EntityModel& model);
    /// A replacement written or taken back (an undo too): the mod mounted
    /// again, the level baked again next frame.
    void files_changed();

    EditorSession& session_;
    EditorWindow& window_;
    const ViewChoices& view_;
    SaveSlot& save_slot_;
    MissionOpener& opener_;
    EditorTables& tables_;
    ModelViewerHost& model_host_;
};

}  // namespace skynet::editor
