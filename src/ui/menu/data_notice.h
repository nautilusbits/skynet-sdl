#pragma once

// Port of SkyNet.Game/Menu/DataNotice.cs: UNKNOWN GAME DATA (issue #20): over
// the title once a run when a game's data is a release the port does not
// know. It names the game and the files that differ; CONTINUE (or Esc) plays
// on, IGNORE plays on and stops warning of this data, QUIT quits. The log
// lists every file's size and hash.
//
// C# writes MenuSettings.IgnoredData itself; here IGNORE hands key() to the
// `ignore` callback, which keeps it in the settings (the menus then save).

#include <functional>
#include <string>
#include <vector>

#include "retroeng/render/rectangle.h"
#include "ui/menu/screens.h"
#include "storage/data_versions.h"

namespace skynet::menu {

class DataNotice final : public PanelScreen {
public:
    using Ignore = std::function<void(const std::string& key)>;

    static constexpr LayoutSize panel_size{260, 132};
    static constexpr retroeng::render::Rect text_rect{10, 22, 240, 84};
    static constexpr retroeng::render::Rect continue_rect{8, 110, 78, 18};
    static constexpr retroeng::render::Rect ignore_rect{91, 110, 78, 18};
    static constexpr retroeng::render::Rect quit_rect{
        panel_size.width - 86, 110, 78, 18};

    static constexpr const char* title = "UNKNOWN GAME DATA";

    DataNotice(std::vector<storage::DataCheck> unknown, Ignore ignore);

    std::string name() const override { return "data"; }
    void opened() override;
    void back() override;
    void draw(MenuPainter& painter) override;

    /// The unknown data's identity (the games and their files' hashes, 16
    /// hex digits): IGNORE keeps it, and other data warns again.
    static std::string key(const std::vector<storage::DataCheck>& unknown);

    /// The notice's text, e.g. "FUTURE SHOCK DATA IS A VERSION THIS GAME DOES
    /// NOT KNOW (MDMDMAPS.BSA DIFFERS). IT MAY ...".
    static std::string text(const std::vector<storage::DataCheck>& unknown);

private:
    void ignore();

    std::vector<storage::DataCheck> unknown_;
    Ignore ignore_;
};

}  // namespace skynet::menu
