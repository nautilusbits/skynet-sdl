#pragma once

// The Details panel (Port of SkyNet.Edit/EditorApp.Details.cs): the selected
// entities' rows, edited together; the robot type and model sections under
// them; one entity's trigger tools (TriggerSection) in its Trigger section.

#include <string>
#include <vector>

#include "editor/details_model.h"
#include "editor/entity_details.h"

namespace retroeng {
struct Vec2;
}

namespace skynet::editor {

class DetailWidgets;
class EditorAssets;
class EditorLayout;
class EditorSession;
class ModelSection;
class RobotTypeSection;
class Selection;
class ShownLevel;
class TriggerGraphPanel;
class TriggerSection;
struct DetailRow;
struct DetailSection;

class DetailsPanel {
public:
    DetailsPanel(EditorSession& session, ShownLevel& shown,
                 Selection& selection, EditorLayout& layout,
                 EditorAssets& assets, DetailWidgets& widgets,
                 RobotTypeSection& robots, ModelSection& models,
                 TriggerGraphPanel& graph, TriggerSection& triggers);

    /// The Details of the shown level's selected entities; false when none is
    /// (the read-only rows then).
    void draw(const retroeng::Vec2& at, const retroeng::Vec2& size);
    /// View > Triggers: the panel brought to the front, its Trigger section
    /// open and scrolled to on the next draw.
    void reveal_trigger() { reveal_trigger_ = true; }

private:
    bool content();
    void header(const DetailsSubject& subject);
    void rows(const std::string& layer, const std::vector<int>& keys,
              const DetailSection& section);
    void widget(const std::string& layer, const std::vector<int>& keys,
                const DetailRow& row);
    /// A row picked from its choices, or from its names when it has them.
    void choice(const std::string& layer, const std::vector<int>& keys,
                const DetailRow& row);
    /// A drag (or Ctrl+click typing): one entity follows it live (merged into
    /// one step), several get it when let go.
    void number(const std::string& layer, const std::vector<int>& keys,
                const DetailRow& row);
    /// Draws a row's value; position and angles as fields that set them (a drag
    /// of a field is one step).
    bool property_value(const std::string& property, std::string& value);

    EditorSession& session_;
    Selection& selection_;
    EditorLayout& layout_;
    DetailWidgets& widgets_;
    RobotTypeSection& robots_;
    ModelSection& models_;
    TriggerGraphPanel& graph_;
    TriggerSection& triggers_;
    DetailsModel model_;
    bool reveal_trigger_ = false;
};

}  // namespace skynet::editor
