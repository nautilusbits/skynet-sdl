#pragma once

// Port of SkyNet.Game/Menu/Screens.cs: the title bar (MAIN1.IMG over the title
// picture, MAIN2.IMG in game), the dialog panel every .IMG dialog is built on,
// and the screens that need nothing of the port's own: NEW GAME, LOAD / SAVE,
// OPTIONS, DETAIL, CONTROLS, the YES / NO boxes and the NAME dialog. The
// screens the port adds (DISPLAY, MODS, ENHANCED, 3D VIEW, MOUSE, GAMEPAD,
// BUTTONS) and the network and mission screens are their own headers.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "retroeng/core/math.h"
#include "retroeng/render/rectangle.h"
#include "formats/game_data.h"
#include "gameplay/campaign/pilot.h"
#include "ui/menu/menu_layout.h"
#include "ui/menu/menu_system.h"

namespace skynet::menu {

/// The bar: MAIN1.IMG over the title picture, or in game MAIN2.IMG over the
/// darkened view (RETURN / LOAD / SAVE / OPTIONS / QUIT).
class MainMenuScreen final : public MenuScreen {
public:
    MainMenuScreen() = default;

    std::string name() const override;
    bool pauses() const override;
    void opened() override;
    void back() override;
    void draw(MenuPainter& painter) override;

    /// The build's version for the title's corner: "v0.37.0".
    static std::string version_label();
};

/// A dialog panel (an .IMG with baked buttons) centred on the window and
/// scaled with it (`scale` on the Godot port's 1280 x 720 canvas), over the
/// screen below it.
class PanelScreen : public MenuScreen {
public:
    const std::string& image_name() const { return image_name_; }
    LayoutSize size() const { return size_; }
    /// The panel's top-left in DOS pixels (centred by default).
    LayoutPoint origin;
    /// The Godot port's scale for the panel on its 1280 x 720 canvas.
    float scale() const { return scale_; }

    MenuFrame frame_in(MenuFrame window) const override;
    void draw(MenuPainter& painter) override;

protected:
    PanelScreen(std::string image, LayoutSize size, float scale);

    /// `r` in panel pixels -> DOS pixels.
    retroeng::render::Rect at(const retroeng::render::Rect& r) const;

    /// Frame `frame` of the panel's lit art placed at `at` of the panel.
    LitArt lit(std::string art, const LayoutPoint& at, int frame) const;

    virtual void draw_contents(MenuPainter& painter) { (void)painter; }

private:
    std::string image_name_;
    LayoutSize size_;
    float scale_;
};

/// NETGAME1.IMG: MULTI-PLAYER / ONE PLAYER / FUTURE SHOCK / EXIT.
class NewGameScreen final : public PanelScreen {
public:
    NewGameScreen();

    std::string name() const override { return "newgame"; }
    void opened() override;

private:
    void start(formats::GameKind game, bool available,
               std::string_view missing);
};

/// LOAD.IMG / SAVE.IMG: ten slots and EXIT. The slot names come from the
/// caller. The title's LOAD, with Future Shock's data found, adds SKYNET |
/// FUTURE SHOCK tabs on the stone left of EXIT: each game keeps ten slots of
/// its own, Future Shock's numbered after SkyNET's (its slot 3 is 13).
class SlotsScreen final : public PanelScreen {
public:
    explicit SlotsScreen(bool saving);

    std::string name() const override;
    void opened() override;

protected:
    void draw_contents(MenuPainter& painter) override;

private:
    bool tabbed() const;
    int first() const { return page_ * MenuLayout::slots; }
    void add_tabs();
    void refresh_slots();

    bool saving_;
    // The game's page shown (0 SkyNET, 1 Future Shock); -1 before the first
    // opening.
    int page_ = -1;
};

/// OPTIONS.IMG: SOUND and MUSIC bars, REVERSE STEREO, DIFFICULTY LOW / MED /
/// HIGH, CONTROLS / DETAIL / EXIT; under it the port's DISPLAY and MODS bars.
class OptionsScreen final : public PanelScreen {
public:
    /// The DISPLAY bar under OPTIONS.IMG, its left half.
    static constexpr retroeng::render::Rect display_bar{
        0, MenuLayout::options_size.height, MenuLayout::options_size.width / 2 - 1,
        18};
    /// The MODS bar beside it.
    static constexpr retroeng::render::Rect mods_bar{
        MenuLayout::options_size.width / 2 + 1, MenuLayout::options_size.height,
        MenuLayout::options_size.width - MenuLayout::options_size.width / 2 - 1,
        18};

    OptionsScreen();

    std::string name() const override { return "options"; }
    void opened() override;

protected:
    void draw_contents(MenuPainter& painter) override;

private:
    void set(const std::function<void()>& change);
    static void bar(MenuPainter& painter, const retroeng::render::Rect& track,
                    int value);
};

/// DETAIL.IMG, RENDER DETAIL: LOW / MED / HIGH, GAMEPLAY (over DOS's
/// RESOLUTION 320 x 200 / 640 x 480 pair; the HUD art set it chose is the
/// console's `hud` and the settings' hudArt now), EXIT.
class DetailScreen final : public PanelScreen {
public:
    DetailScreen();

    std::string name() const override { return "detail"; }
    void opened() override;

protected:
    void draw_contents(MenuPainter& painter) override;

private:
    void set(const std::function<void()>& change);
};

/// CONTROLS.IMG, CONTROL CONFIGURATION: the 17 boxes show their key; Accept
/// or a click waits for the next key or mouse button (Esc cancels), GAMEPAD
/// opens the gamepad screen, MOUSE the mouse screen, DEFAULT resets.
class ControlsScreen final : public PanelScreen {
public:
    ControlsScreen();

    /// The TOUCH LAYOUT bar over CONTROLS.IMG.
    static constexpr retroeng::render::Rect touch_bar{
        0, -19, MenuLayout::controls_size.width, 18};

    std::string name() const override { return "controls"; }
    void opened() override;
    bool intercept(const MenuInput& input) override;
    void back() override;
    MenuFrame frame_in(MenuFrame window) const override;

    /// The box waiting for a key, -1 when none.
    int capturing() const { return capturing_; }

    /// The action id of a box, -1 when the game has no such action.
    int action_of(std::string_view slot) const;

    /// A control's name short enough for a 48-pixel box ("Left mouse" ->
    /// "MOUSE L").
    static std::string short_name(std::string_view control);

protected:
    void draw_contents(MenuPainter& painter) override;

private:
    void reset_defaults();

    int capturing_ = -1;
    bool armed_ = false;
};

/// The 96 x 37 YES / NO boxes: QUIT.IMG, QUITMAIN.IMG and RESTART.IMG; the
/// port's own questions (STOP THE SERVER?) use QUIT.IMG with their caption
/// over the baked one.
class ConfirmBox final : public PanelScreen {
public:
    /// Where a caption of the port's own covers QUIT.IMG's (inside its bevel,
    /// above YES / NO).
    static constexpr retroeng::render::Rect caption_rect{2, 2, 92, 17};

    /// QUIT TO DOS? on the title: YES quits the program.
    static ConfirmBox* quit_game();
    /// QUIT TO MAIN MENU? in game.
    static ConfirmBox* quit_to_title();
    /// RESTART MISSION? after a death or a failed mission: YES replays it, NO
    /// goes to the title.
    static ConfirmBox* restart();
    /// STOP THE SERVER? (Back or Esc on SERVER STATUS): YES stops it for
    /// everybody, NO goes back to the status. `keep_running` steps the server
    /// while the box is up.
    static ConfirmBox* stop_server(std::function<void(float)> keep_running,
                                   std::function<void()> stop);

    std::string name() const override { return name_; }
    bool shows_below() const override { return caption_.has_value(); }
    void tick(float seconds) override;
    void opened() override;
    void back() override;
    void draw(MenuPainter& painter) override;

    /// The question when it is the port's own (nullopt: the image's baked
    /// one).
    const std::optional<std::string>& caption() const { return caption_; }

private:
    ConfirmBox(std::string name, std::string image,
               std::function<void()> yes, std::function<void()> no);

    std::string name_;
    std::function<void()> yes_;
    std::function<void()> no_;
    std::string lit_;
    std::optional<std::string> caption_;
    std::function<void(float)> tick_;
};

/// A DOS notice with one OK button (POPUPFS1.IMG: Future Shock data
/// missing), over the screen that opened it; OK or Back closes it.
class NoticeBox final : public PanelScreen {
public:
    /// NEW GAME -> FUTURE SHOCK without Future Shock's data.
    static NoticeBox* future_shock_missing();

    std::string name() const override { return name_; }
    bool shows_below() const override { return true; }
    void opened() override;

private:
    NoticeBox(std::string name, std::string image, std::string lit);

    std::string name_;
    std::string lit_;
};

/// NAME.IMG, the new-game dialog: NAME and CALL SIGN, asked after NEW GAME ->
/// ONE PLAYER or FUTURE SHOCK before the first briefing.
class PilotScreen final : public PanelScreen {
public:
    explicit PilotScreen(formats::GameKind game);

    std::string name() const override { return "pilot"; }
    bool takes_text() const override { return true; }
    void opened() override;
    bool intercept(const MenuInput& input) override;
    void draw(MenuPainter& painter) override;

    /// A field's text as shown: 0 the name, 1 the call sign.
    std::string text(int field) const;

    /// What the dialog would store now (capitalised, empty fields
    /// defaulted).
    campaign::Pilot pilot() const;

private:
    static int length(int field);
    /// Enter on the call sign: the pair is stored (and kept as the next game's
    /// default) and the game starts.
    void accept();

    formats::GameKind game_;
    std::string text_[2];
    bool accepting_ = false;
};

}  // namespace skynet::menu
