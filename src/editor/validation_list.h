#pragma once

// The Validation panel's model, without ImGui: the validator's rows over the
// open document, checked again once its edits paused; a row picked selects and
// shows what it is about.
//
//   ValidationPanel (ImGui) --> ValidationList --> Validator over the document

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "editor/validation.h"

namespace skynet::formats {
class GameData;
}

namespace skynet::editor {

class EditorSession;
class MissionOpener;
class Selection;
class ShownLevel;
class Validator;

class ValidationList {
public:
    ValidationList(EditorSession& session, ShownLevel& shown, Selection& selection,
                   MissionOpener& opener);
    ~ValidationList();

    /// Checked again when the document changed and its edits paused.
    void refresh();
    /// A document is open (else nothing to check).
    bool open() const;
    /// "2 errors, 1 warnings; this edit changes 3 trigger chains".
    std::string summary() const;
    const std::vector<ValidationRow>& rows() const { return validation_; }
    /// "instance @entity  text".
    static std::string label(const ValidationRow& row);
    bool selected(const ValidationRow& row) const;
    /// A row clicked: selected, flown to or its level shown.
    void pick(const ValidationRow& row);

private:
    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    MissionOpener& opener_;
    std::unique_ptr<Validator> validator_;
    formats::GameData* validator_data_ = nullptr;
    std::vector<ValidationRow> validation_;
    /// The versions the rows were checked against.
    std::vector<const void*> validated_state_;
    std::int64_t validation_due_ = -1;
};

}  // namespace skynet::editor
