#pragma once

// Port of SkyNet.Edit/PlayKey.cs: Space = play/pause, the media convention, in
// every viewer: only the focused one (its window, or the Assets panel while its
// asset is the one shown), never while a text field takes the keys.
//
//   sound, music, sprite, model viewers -> PlayKey::poll(this, ...)
//   effect editor window               -> PlayKey::poll(this)
//
// The Assets panel's focus is the editor's to set each frame after the panel is
// drawn (C# EditorApp.Assets.cs AssetsFocused): PlayKey::set_assets_focused.

namespace skynet::editor {

/// A viewer that plays something: a sound, a song, a sprite's frames, a
/// model's animation, an effect.
class Playback {
public:
    virtual ~Playback() = default;

    virtual bool playing() const = 0;

    /// Play when paused (or stopped), pause (or stop) when playing.
    virtual void toggle_play() = 0;
};

/// What Space acts on this frame: pressed, the viewer focused (or its asset the
/// active one), a text field being edited.
struct PlayKeyInput {
    bool space = false;
    bool focused = false;
    bool typing = false;
};

/// Where a viewer is drawn: its own window, or the Asset Viewer (where the
/// Assets panel's focus counts).
enum class PlayFocus {
    Window,
    AssetViewer,
};

class PlayKey {
public:
    static constexpr const char* tip = "Space: play/pause";

    /// Whether the Assets panel had the focus last frame (its viewer's asset is
    /// then the active one).
    static bool assets_focused();
    static void set_assets_focused(bool value);

    /// Toggles `viewer` when Space is for it; true when it did.
    static bool handle(Playback& viewer, const PlayKeyInput& key);

    /// Space for the current window (an asset viewer: the Assets panel's focus
    /// counts too).
    static PlayKeyInput read(PlayFocus focus = PlayFocus::Window);

    /// Space handled for the current window's `viewer`.
    static void poll(Playback& viewer, PlayFocus focus = PlayFocus::Window);

    /// The key's hint on the last item (the play button).
    static void tooltip();
};

}  // namespace skynet::editor
