#pragma once

// Port of SkyNet.App/AppHost.EditorLink.cs: SkyNetEdit's play-test
// (--editor-link PORT, docs/plans/editor-vr-menus.md section 5): the editor
// writes the edited layers to its play-test mod again and asks for a reload;
// the map in play is rebuilt from them with the soldier where he stands.

#include <memory>
#include <optional>

namespace skynet::campaign {
class GameSession;
}
namespace skynet::devtools {
class EditorLinkClient;
}

namespace skynet::app {

class ModMounts;

class EditorPlaytest {
public:
    /// Whether a campaign map is in play to reload.
    enum class Play { none, map };

    /// No `port`: no link.
    explicit EditorPlaytest(std::optional<int> port);
    ~EditorPlaytest();

    bool linked() const noexcept { return link_ != nullptr; }
    /// Once a frame: the editor's reload requests: several since the last
    /// frame are one reload, and the answer names the map.
    void frame(campaign::GameSession& session, Play play, ModMounts& mods);

private:
    std::optional<int> port_;
    std::unique_ptr<devtools::EditorLinkClient> link_;
};

}  // namespace skynet::app
