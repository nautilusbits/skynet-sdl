#pragma once

// --script, scripted takes (docs/video.md, Port of
// SkyNet.Edit/EditorApp.Script.cs). Each frame runs its EditorScript steps
// before the frame is built. Verbs besides the editor's commands:
//
//   cam x,y,z yaw pitch      the camera (world units, degrees)
//   tool name {json}         an in-process tool (the MCP tools)
//   mouse x y | down | up    ImGui's pointer at a window pixel, the left button
//   key F5 | key ctrl+Z      an ImGui key pressed (and let go)
//   keydown shift | keyup X  a modifier (shift, ctrl, alt) held or let go
//   type text                text typed into the ImGui field with the focus
//   preview [camera] | stop  Play > Preview (from the camera), Esc
//   hold X | release X       a game key of the preview by its action name
//   look dx dy               the mouse moved (relative), as SDL reports it
//   press K | text abc       a key (SDL's name, or grave) pressed and let go,
//                            text typed: SDL events, through ImGui's tap
//   report                   the preview's state logged (yaw, god, console)
//   window T x y w h         ImGui window T (title or ###id) put there
//   quit

#include <deque>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::editor {

class EditorAssets;
class EditorCamera;
class EditorScript;
class EditorWindow;
class McpTools;
class PreviewPlayer;
class UnsavedPrompt;
struct EditorOptions;

class ScriptRunner {
public:
    ScriptRunner(const EditorOptions& options, EditorWindow& window,
                 EditorCamera& camera, PreviewPlayer& preview,
                 EditorAssets& assets, McpTools& tools, UnsavedPrompt& prompt);
    ~ScriptRunner();

    void frame();
    /// The windows a script's "window" step declares put in place.
    void place_windows();

private:
    /// The windows a script's "window" step declares, in the capture's ImGui.
    struct ScriptWindow {
        std::string name;
        retroeng::Vec2 at;
        retroeng::Vec2 size;
    };

    void run_step(const std::string& step);
    void move_camera(const std::string& arg);
    /// "name {json}": the tool's result logged (an error as a warning).
    void run_tool(const std::string& arg);
    /// look, press, text: SDL events into the window's queue, read by the
    /// next frame's pump as a real mouse's and keyboard's.
    void push_event(const std::string& verb, const std::string& arg);

    /// The modifiers a keydown step holds (ImGuiKey values).
    std::set<int> held_;

    const EditorOptions& options_;
    EditorWindow& window_;
    EditorCamera& camera_;
    PreviewPlayer& preview_;
    EditorAssets& assets_;
    McpTools& tools_;
    UnsavedPrompt& prompt_;
    /// The --script steps still to run.
    std::unique_ptr<EditorScript> script_;
    /// window steps, done in the next frame's panels (ImGui's windows exist
    /// then).
    std::vector<ScriptWindow> script_windows_;
    /// Text pushed as SDL events: SDL keeps the pointer, the text stays.
    std::deque<std::string> typed_;
};

}  // namespace skynet::editor
