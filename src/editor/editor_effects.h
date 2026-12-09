#pragma once

// View > Effect editor (Port of SkyNet.Edit/EditorApp.Effects.cs): the effects
// table's rows previewed and edited (EffectsWindow) on the Tables window's
// grid, so both show one set of edits and one Save. The preview runs on the
// window's own view target (EffectStage), queued into the frame before Present
// as the Model Viewer's is.

#include <memory>

namespace retroeng {
struct Vec2;
}
namespace retroeng::commands {
class CommandRegistry;
}

namespace skynet::editor {

class EditorSession;
class EditorWindow;
class EffectStage;
class EffectsWindow;
class ModMounts;
class TablesWindow;

class EditorEffects {
public:
    EditorEffects(EditorSession& session, EditorWindow& window, ModMounts& mods,
                  retroeng::commands::CommandRegistry& commands);
    ~EditorEffects();

    /// The Effect editor window over the Tables window's effects grid (C#
    /// EffectsFor); its effect.* commands registered.
    void make(TablesWindow& tables);
    /// The Effect editor window (C# EffectsFrame); `at`, `width` and `height`
    /// as the C# Panels places it.
    void frame(const retroeng::Vec2& at, float width, float height,
               TablesWindow* tables);
    /// The preview into the frame (C# EffectsRender): the window's own view
    /// target, before Present.
    void render();
    /// Lets go of the Effect editor's window and stage (a data set switch, the
    /// destructor; the next EffectsFrame makes them again).
    void release();

    /// The window's View-menu tick.
    bool& visible() { return show_effects_window_; }

private:
    EditorSession& session_;
    EditorWindow& window_;
    ModMounts& mods_;
    retroeng::commands::CommandRegistry& commands_;
    bool show_effects_window_ = false;
    /// The Effect editor window and its preview stage (made by make()).
    std::unique_ptr<EffectsWindow> effects_window_;
    std::unique_ptr<EffectStage> effect_stage_;
};

}  // namespace skynet::editor
