#pragma once

// entity.model, entity.unmodel and entity.add: the shown level's entities by
// key, for scripted runs and the console.

#include <optional>
#include <string>

namespace retroeng::commands {
class CommandRegistry;
}

namespace skynet::editor {

class EditorAssets;
class EditorSession;
class ModelSection;
class Selection;
class ShownLevel;

class EntityCommands {
public:
    EntityCommands(EditorSession& session, ShownLevel& shown,
                   Selection& selection, EditorAssets& assets,
                   ModelSection& models);

    /// entity.model, entity.unmodel and entity.add (RegisterDetailCommands).
    void register_commands(retroeng::commands::CommandRegistry& commands);

private:
    std::string entity_model(const std::string& word,
                             const std::optional<std::string>& glb);
    std::string add_selected(const std::string& word);

    EditorSession& session_;
    ShownLevel& shown_;
    Selection& selection_;
    EditorAssets& assets_;
    ModelSection& models_;
};

}  // namespace skynet::editor
