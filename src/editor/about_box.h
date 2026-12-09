#pragma once

// Port of SkyNet.Edit/AboutBox.cs: Help > About, whether it is open, and its
// text (the versions, the runtime, the GPU) as "Copy version info" puts it on
// the clipboard for a bug report.

#include <string>

namespace skynet::editor {

class AboutBox {
public:
    static constexpr const char* title = "SkyNET Mission Editor";
    static constexpr const char* description =
        "Edits SkyNET and Future Shock missions as the game loads them, "
        "ORIGINAL or ENHANCED.";
    static constexpr const char* notice =
        "Unofficial fan port. Needs the original game data. Not affiliated "
        "with Bethesda Softworks.";

    bool is_open() const { return open_; }
    void show() { open_ = true; }
    void close() { open_ = false; }

    /// The ImGui window's p_open: the X closes it too.
    void keep(bool open) { open_ = open; }

    /// One line per fact: editor, engine, runtime, OS, graphics.
    static std::string version_info(const std::string& gpu,
                                    const std::string& backend);

private:
    bool open_ = false;
};

}  // namespace skynet::editor
