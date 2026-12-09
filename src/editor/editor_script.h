#pragma once

// Port of SkyNet.Edit/EditorScript.cs: --script, a timeline of editor steps for
// scripted takes (docs/video.md). The steps of a frame run together up to a
// `wait N`, which holds the rest N frames; a step is an editor command or one
// of ScriptRunner's script verbs (cam, tool, preview, hold, ...).

#include <deque>
#include <string>
#include <vector>

namespace skynet::editor {

class EditorScript {
public:
    /// The steps of `text`: a file's lines when it names a file (one step a
    /// line, so a step may hold ';'), else ';' between them; blank ones and
    /// '#' comments left out.
    static EditorScript parse(const std::string& text);

    /// Steps not run yet (waits included).
    int left() const {
        return static_cast<int>(steps_.size());
    }

    /// This frame's steps: none while a wait holds, else the steps up to the
    /// next wait (taken).
    std::vector<std::string> due();

private:
    explicit EditorScript(std::deque<std::string> steps)
        : steps_(std::move(steps)) {}

    std::deque<std::string> steps_;
    int wait_ = 0;
};

}  // namespace skynet::editor
