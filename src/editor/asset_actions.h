#pragma once

// What the viewers' hosts ask of the assets: a command run, the list read
// again.

#include <string>

namespace skynet::editor {

class AssetActions {
public:
    virtual ~AssetActions() = default;

    /// Runs an editor command line (';' splits the commands), its output
    /// logged.
    virtual void run_command(const std::string& line) = 0;

    /// The mods changed: the browser's entries are read again.
    virtual void refresh() = 0;

    /// Opens model `name` in the assets viewer.
    virtual void open_model(const std::string& name) = 0;
};

}  // namespace skynet::editor
