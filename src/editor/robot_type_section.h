#pragma once

// The Details panel's robot type section (RobotTypeEdits over the Tables grid's
// robots rows).

#include <string>
#include <vector>

#include "editor/table_grid.h"
#include "formats/map_file.h"

namespace skynet::editor {

class DetailWidgets;
class EditorSession;
class EditorTables;
class TableGrid;
struct GridColumn;

class RobotTypeSection {
public:
    RobotTypeSection(EditorSession& session, EditorTables& tables,
                     DetailWidgets& widgets);

    void draw(const std::string& layer,
              const std::vector<formats::MapEntity>& entities, TableGrid* grid);

private:
    void buttons(const std::string& layer,
                 const std::vector<formats::MapEntity>& entities,
                 TableGrid& grid, int type);
    /// One cell of the type's row, written through the grid (one undo step when
    /// let go).
    void cell(TableGrid& grid, int type, const GridColumn& column,
              const CellValue& cell);

    EditorSession& session_;
    EditorTables& tables_;
    DetailWidgets& widgets_;
};

}  // namespace skynet::editor
