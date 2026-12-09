#include "editor/script_runner.h"

#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <string_view>
#include <utility>

#include <SDL3/SDL.h>
#include <imgui.h>

#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/platform/input.h"
#include "retroeng/platform/window.h"
#include "editor/editor_assets.h"
#include "editor/editor_camera.h"
#include "editor/editor_options.h"
#include "editor/editor_script.h"
#include "editor/editor_window.h"
#include "editor/mcp_tools.h"
#include "editor/preview_player.h"
#include "editor/unsaved_prompt.h"

namespace skynet::editor {

namespace {

/// A float in the invariant culture (C#'s Num).
float num(std::string_view text) {
    const std::string copy(text);
    return std::strtof(copy.c_str(), nullptr);
}

std::string lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string trim(std::string text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::vector<std::string> split_words(const std::string& text) {
    std::vector<std::string> words;
    std::size_t at = text.find_first_not_of(" \t\r\n");
    while (at != std::string::npos) {
        const std::size_t end = text.find_first_of(" \t\r\n", at);
        words.push_back(text.substr(at, end - at));
        at = end == std::string::npos ? end
                                      : text.find_first_not_of(" \t\r\n", end);
    }
    return words;
}

std::vector<std::string> split_char(const std::string& text, char separator) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t at = text.find(separator, start);
        parts.push_back(text.substr(start, at - start));
        if (at == std::string::npos) {
            return parts;
        }
        start = at + 1;
    }
}

/// An ImGui key by the name System.Enum would parse (case ignored): "F5",
/// "Z", "7", "Tab", "LeftArrow", ...
std::optional<ImGuiKey> key_by_name(const std::string& text) {
    const std::string name = lower(text);
    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 'a' && c <= 'z') {
            return static_cast<ImGuiKey>(ImGuiKey_A + (c - 'a'));
        }
        if (c >= '0' && c <= '9') {
            return static_cast<ImGuiKey>(ImGuiKey_0 + (c - '0'));
        }
    }
    if (name.size() >= 2 && name[0] == 'f' &&
        name.find_first_not_of("0123456789", 1) == std::string::npos) {
        const int number = std::atoi(name.c_str() + 1);
        if (number >= 1 && number <= 24) {
            return static_cast<ImGuiKey>(ImGuiKey_F1 + (number - 1));
        }
    }
    if (name.size() == 7 && name.compare(0, 6, "keypad") == 0 &&
        name[6] >= '0' && name[6] <= '9') {
        return static_cast<ImGuiKey>(ImGuiKey_Keypad0 + (name[6] - '0'));
    }

    static const std::pair<const char*, ImGuiKey> named[] = {
        {"tab", ImGuiKey_Tab},
        {"leftarrow", ImGuiKey_LeftArrow},
        {"rightarrow", ImGuiKey_RightArrow},
        {"uparrow", ImGuiKey_UpArrow},
        {"downarrow", ImGuiKey_DownArrow},
        {"pageup", ImGuiKey_PageUp},
        {"pagedown", ImGuiKey_PageDown},
        {"home", ImGuiKey_Home},
        {"end", ImGuiKey_End},
        {"insert", ImGuiKey_Insert},
        {"delete", ImGuiKey_Delete},
        {"backspace", ImGuiKey_Backspace},
        {"space", ImGuiKey_Space},
        {"enter", ImGuiKey_Enter},
        {"escape", ImGuiKey_Escape},
        {"leftctrl", ImGuiKey_LeftCtrl},
        {"leftshift", ImGuiKey_LeftShift},
        {"leftalt", ImGuiKey_LeftAlt},
        {"leftsuper", ImGuiKey_LeftSuper},
        {"rightctrl", ImGuiKey_RightCtrl},
        {"rightshift", ImGuiKey_RightShift},
        {"rightalt", ImGuiKey_RightAlt},
        {"rightsuper", ImGuiKey_RightSuper},
        {"menu", ImGuiKey_Menu},
        {"apostrophe", ImGuiKey_Apostrophe},
        {"comma", ImGuiKey_Comma},
        {"minus", ImGuiKey_Minus},
        {"period", ImGuiKey_Period},
        {"slash", ImGuiKey_Slash},
        {"semicolon", ImGuiKey_Semicolon},
        {"equal", ImGuiKey_Equal},
        {"leftbracket", ImGuiKey_LeftBracket},
        {"backslash", ImGuiKey_Backslash},
        {"rightbracket", ImGuiKey_RightBracket},
        {"graveaccent", ImGuiKey_GraveAccent},
        {"capslock", ImGuiKey_CapsLock},
        {"scrolllock", ImGuiKey_ScrollLock},
        {"numlock", ImGuiKey_NumLock},
        {"printscreen", ImGuiKey_PrintScreen},
        {"pause", ImGuiKey_Pause},
        {"keypaddecimal", ImGuiKey_KeypadDecimal},
        {"keypaddivide", ImGuiKey_KeypadDivide},
        {"keypadmultiply", ImGuiKey_KeypadMultiply},
        {"keypadsubtract", ImGuiKey_KeypadSubtract},
        {"keypadadd", ImGuiKey_KeypadAdd},
        {"keypadenter", ImGuiKey_KeypadEnter},
        {"keypadequal", ImGuiKey_KeypadEqual},
        {"appback", ImGuiKey_AppBack},
        {"appforward", ImGuiKey_AppForward},
        {"oem102", ImGuiKey_Oem102},
    };
    for (const auto& entry : named) {
        if (name == entry.first) {
            return entry.second;
        }
    }
    return std::nullopt;
}

/// "F5", "ctrl+Z", "shift+F5": the modifiers held around the key's press.
void script_key(ImGuiIO& io, const std::string& arg) {
    const std::vector<std::string> parts = split_char(arg, '+');
    if (parts.empty()) {
        return;
    }
    std::vector<ImGuiKey> mods;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        const std::string mod = lower(parts[i]);
        mods.push_back(mod == "ctrl"    ? ImGuiMod_Ctrl
                       : mod == "shift" ? ImGuiMod_Shift
                                        : ImGuiMod_Alt);
    }
    const std::optional<ImGuiKey> key = key_by_name(parts.back());
    if (!key) {
        retroeng::Log::warn("Script", "No key " + parts.back());
        return;
    }

    for (const ImGuiKey mod : mods) {
        io.AddKeyEvent(mod, true);
    }
    io.AddKeyEvent(*key, true);
    io.AddKeyEvent(*key, false);
    for (const ImGuiKey mod : mods) {
        io.AddKeyEvent(mod, false);
    }
}

}  // namespace

ScriptRunner::ScriptRunner(const EditorOptions& options, EditorWindow& window,
                           EditorCamera& camera, PreviewPlayer& preview,
                           EditorAssets& assets, McpTools& tools,
                           UnsavedPrompt& prompt)
    : options_(options),
      window_(window),
      camera_(camera),
      preview_(preview),
      assets_(assets),
      tools_(tools),
      prompt_(prompt) {}

ScriptRunner::~ScriptRunner() = default;

void ScriptRunner::frame() {
    if (!options_.script) {
        return;
    }

    if (!script_) {
        script_ = std::make_unique<EditorScript>(
            EditorScript::parse(*options_.script));
        assets_.ready();
    }

    for (const std::string& step : script_->due()) {
        retroeng::Log::debug("Script", step);
        run_step(step);
    }

    if (script_->left() == 0) {
        for (const int key : held_) {
            ImGui::GetIO().AddKeyEvent(static_cast<ImGuiKey>(key), false);
        }
        held_.clear();
    }
}

void ScriptRunner::place_windows() {
    const ImGuiViewport* main = ImGui::GetMainViewport();
    for (const ScriptWindow& window : script_windows_) {
        ImGui::SetWindowPos(
            window.name.c_str(),
            ImVec2(main->Pos.x + window.at.x, main->Pos.y + window.at.y));
        ImGui::SetWindowSize(window.name.c_str(),
                             ImVec2(window.size.x, window.size.y));
    }
    script_windows_.clear();
}

void ScriptRunner::run_step(const std::string& step) {
    const std::size_t space = step.find(' ');
    const bool split = space != std::string::npos && space > 0;
    const std::string verb = split ? step.substr(0, space) : step;
    const std::string arg =
        split ? trim(step.substr(space + 1)) : std::string();
    ImGuiIO& io = ImGui::GetIO();

    if (verb == "cam") {
        move_camera(arg);
        return;
    }
    if (verb == "tool") {
        run_tool(arg);
        return;
    }
    if (verb == "mouse") {
        const std::vector<std::string> xy = split_words(arg);
        if (xy.size() >= 2) {
            // ImGui's pointer is on the desktop (its viewports): the main
            // window's pixel from its top-left.
            const ImVec2 origin = ImGui::GetMainViewport()->Pos;
            io.AddMousePosEvent(origin.x + num(xy[0]), origin.y + num(xy[1]));
        }
        return;
    }
    if (verb == "down" || verb == "up") {
        io.AddMouseButtonEvent(arg == "right" ? 1 : 0, verb == "down");
        return;
    }
    if (verb == "key") {
        script_key(io, arg);
        return;
    }
    if (verb == "keydown" || verb == "keyup") {
        // A modifier held over steps (shift for a box select's drag); the
        // script's end lets go of what it still holds.
        const std::string mod = lower(arg);
        if (mod != "ctrl" && mod != "shift" && mod != "alt") {
            retroeng::Log::warn("Script", "No modifier " + arg +
                                              " (ctrl, shift, alt)");
            return;
        }
        const int key = static_cast<int>(mod == "ctrl"    ? ImGuiMod_Ctrl
                                         : mod == "shift" ? ImGuiMod_Shift
                                                          : ImGuiMod_Alt);
        io.AddKeyEvent(static_cast<ImGuiKey>(key), verb == "keydown");
        if (verb == "keydown") {
            held_.insert(key);
        } else {
            held_.erase(key);
        }
        return;
    }
    if (verb == "type") {
        io.AddInputCharactersUTF8(arg.c_str());
        return;
    }
    if (verb == "preview") {
        preview_.start(arg == "camera");
        return;
    }
    if (verb == "stop") {
        preview_.stop();
        return;
    }
    if (verb == "hold" || verb == "release") {
        if (preview_.hold(arg, verb == "hold"
                                   ? retroeng::platform::Input::State::Down
                                   : retroeng::platform::Input::State::Up)) {
            return;
        }
        assets_.run_command(step);
        return;
    }
    if (verb == "look" || verb == "press" || verb == "text") {
        push_event(verb, arg);
        return;
    }
    if (verb == "report") {
        preview_.report();
        return;
    }
    if (verb == "window") {
        const std::vector<std::string> words = split_words(arg);
        if (words.size() >= 4) {
            const std::size_t numbers = words.size() - 4;
            ScriptWindow window;
            for (std::size_t i = 0; i < numbers; ++i) {
                if (i > 0) {
                    window.name += ' ';
                }
                window.name += words[i];
            }
            window.at =
                retroeng::Vec2{num(words[numbers]), num(words[numbers + 1])};
            window.size = retroeng::Vec2{num(words[numbers + 2]),
                                         num(words[numbers + 3])};
            script_windows_.push_back(std::move(window));
        }
        return;
    }
    if (verb == "quit") {
        prompt_.quit();
        return;
    }
    assets_.run_command(step);
}

// "x,y,z yaw pitch": the camera there, looking that way.
void ScriptRunner::move_camera(const std::string& arg) {
    const std::vector<std::string> parts = split_words(arg);
    if (parts.size() < 3) {
        return;
    }
    const std::vector<std::string> xyz = split_char(parts[0], ',');
    if (xyz.size() < 3) {
        return;
    }
    camera_.eye = retroeng::Vec3{num(xyz[0]), num(xyz[1]), num(xyz[2])};
    camera_.yaw = num(parts[1]) * 3.14159265358979323846f / 180.0f;
    camera_.pitch = num(parts[2]) * 3.14159265358979323846f / 180.0f;
}

void ScriptRunner::push_event(const std::string& verb,
                              const std::string& arg) {
    SDL_Window* const handle =
        window_.window() != nullptr ? window_.window()->handle() : nullptr;
    if (handle == nullptr) {
        return;
    }
    const SDL_WindowID id = SDL_GetWindowID(handle);

    // "look 300 0": relative motion at the window's middle (where a captured
    // mouse sits).
    if (verb == "look") {
        const std::vector<std::string> xy = split_words(arg);
        if (xy.size() < 2) {
            return;
        }
        int width = 0;
        int height = 0;
        SDL_GetWindowSize(handle, &width, &height);
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.windowID = id;
        event.motion.x = static_cast<float>(width) * 0.5f;
        event.motion.y = static_cast<float>(height) * 0.5f;
        event.motion.xrel = num(xy[0]);
        event.motion.yrel = num(xy[1]);
        SDL_PushEvent(&event);
        return;
    }

    // "text god": typed, as SDL's text input reports it.
    if (verb == "text") {
        typed_.push_back(arg);
        SDL_Event event{};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.windowID = id;
        event.text.text = typed_.back().c_str();
        SDL_PushEvent(&event);
        return;
    }

    // "press grave", "press Return": down and up in one frame.
    const SDL_Scancode code = lower(arg) == "grave"
                                  ? SDL_SCANCODE_GRAVE
                                  : SDL_GetScancodeFromName(arg.c_str());
    if (code == SDL_SCANCODE_UNKNOWN) {
        retroeng::Log::warn("Script", "No key " + arg);
        return;
    }
    for (const bool down : {true, false}) {
        SDL_Event event{};
        event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.windowID = id;
        event.key.scancode = code;
        event.key.key = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
        event.key.down = down;
        SDL_PushEvent(&event);
    }
}

// "name {json}": runs a typed MCP tool; its answer is dropped (as C#'s
// ScriptTool drops it).
void ScriptRunner::run_tool(const std::string& arg) {
    const std::size_t space = arg.find(' ');
    const bool split = space != std::string::npos && space > 0;
    const std::string name = split ? arg.substr(0, space) : arg;
    const std::string json = split ? arg.substr(space + 1) : std::string("{}");
    const McpTools::ScriptTool* const tool = tools_.script_tool(name);
    if (tool == nullptr) {
        retroeng::Log::warn("Script", "No tool " + name);
        return;
    }
    (*tool)(retroeng::JsonItem::parse(json, false));
}

}  // namespace skynet::editor
