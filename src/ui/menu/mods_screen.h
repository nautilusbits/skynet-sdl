#pragma once

// Port of SkyNet.Game/Menu/ModsScreen.cs: MODS (OPTIONS -> MODS), the HI-RES
// TEXTURES notice, and GENERATE HI-RES TEXTURES?.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/mod_catalog.h"
#include "retroeng/render/bitmap_font.h"
#include "ui/menu/list_scroll.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/screens.h"

namespace skynet::menu {

/// MODS: the mods folder, the mods turned on first, the system mods last; the
/// selected mod's mod.json and what it carries; UP / DOWN in the load order;
/// GENERATE HI-RES TEXTURES with its progress line.
class ModsScreen final : public PanelScreen {
public:
    /// OPTIONS' button to here.
    static constexpr std::string_view caption = "MODS";

    static constexpr LayoutSize panel_size{280, 194};
    static constexpr int visible_rows = 7;
    static constexpr int row_top = 21;
    static constexpr int row_pitch = 12;
    static constexpr retroeng::render::Rect list_rect{
        6, row_top - 2, 206, visible_rows * row_pitch + 3};
    /// The scrollbar's grip: the thin bar at its right edge, wider to hit.
    static constexpr retroeng::render::Rect track_rect{
        list_rect.right() - 8, list_rect.y + 2, 8, list_rect.height - 4};
    static constexpr retroeng::render::Rect up_rect{216, row_top - 2, 58, 18};
    static constexpr retroeng::render::Rect down_rect{216, row_top + 20, 58, 18};
    static constexpr retroeng::render::Rect info_rect{6, 108, 268, 46};
    static constexpr retroeng::render::Rect generate_rect{6, 157, 206, 16};
    static constexpr retroeng::render::Rect note_rect{6, 178, 222, 12};
    static constexpr retroeng::render::Rect exit_rect{
        panel_size.width - MenuLayout::options_exit.width, 175,
        MenuLayout::options_exit.width, MenuLayout::options_exit.height};
    /// The ON / OFF box of a row, from the row's left.
    static constexpr int toggle_width = 24;

    static constexpr std::string_view override_note = "--MOD SETS THIS RUN'S MODS";
    static constexpr std::string_view in_game_note =
        "FROM THE NEXT MAP; TABLES NEXT GAME";
    static constexpr std::string_view generate_caption =
        "GENERATE HI-RES TEXTURES";

    ModsScreen();

    std::string name() const override { return "mods"; }
    void opened() override;
    void back() override;
    void tick(float seconds) override;
    bool intercept(const MenuInput& input) override;
    void draw(MenuPainter& painter) override;

    /// The rows in screen order (ModOrder::rows).
    const std::vector<retroeng::ModEntry>& rows() const { return rows_; }
    /// The first row shown.
    int top() const { return top_; }
    /// The row UP / DOWN act on.
    int selected() const { return selected_; }
    const retroeng::ModEntry* selected_mod() const;

    bool is_on(const retroeng::ModEntry& m) const;

    /// The background job making the hi-res textures, while it runs.
    MenuJob* job() const { return job_.get(); }

    /// Esc or EXIT: a running job is cancelled first (the screen stays).
    void back_to_menu() { back(); }

    /// What the note line says.
    std::optional<std::string> note() const;

    /// A row's kind: SYSTEM, ZIP, DIR or ZIP+DIR.
    static std::string kind(const retroeng::ModEntry& m);
    /// What a mod carries, as the info box's last line says it.
    static std::string carries_line(const retroeng::ModEntry& m);

    /// Words into lines no wider than `width`.
    static std::vector<std::string> wrap(retroeng::render::BitmapFont& font,
                                         std::string_view text, int width);

    static retroeng::render::Rect row_rect(int i) {
        return retroeng::render::Rect{8, row_top + i * row_pitch,
                                      list_rect.width - 4, row_pitch - 1};
    }

private:
    static int slot(const MenuItem* item);
    /// The row items again after the list changed length (a mod made).
    void rebuild_rows();
    void sync();
    void select(int row, bool scroll);
    /// The list scrolled by the pointer: the selection kept in view, a
    /// highlighted row on it.
    void scrolled();
    void toggle(int row);
    void move(bool up);
    /// The rows made again after a change, the selection following `mod`;
    /// saved and handed to the game.
    void reorder(const retroeng::ModEntry& mod);
    void ask_generate();
    void draw_info(MenuPainter& p);
    /// `text` cut (with "...") to `width` DOS pixels.
    static std::string fit(MenuPainter& p, std::string text, int width);

    std::vector<retroeng::ModEntry> found_;
    std::vector<retroeng::ModEntry> rows_;
    ListScroll scroll_{visible_rows, row_pitch};
    int top_ = 0;
    int selected_ = 0;
    bool changed_ = false;
    std::unique_ptr<MenuJob> job_;
    /// How the last job ended (its status), until another starts.
    std::optional<std::string> job_note_;
};

/// HI-RES TEXTURES, a one-time notice: it comes up on the title (or when
/// DISPLAY's LOOK turns to ENHANCED) while the look is ENHANCED, no texture
/// mod is in use and the notice was never dismissed.
class HiresNotice final : public PanelScreen {
public:
    static constexpr LayoutSize panel_size{236, 124};
    static constexpr retroeng::render::Rect text_rect{10, 22, 216, 76};
    static constexpr retroeng::render::Rect mods_rect{10, 102, 70, 18};
    static constexpr retroeng::render::Rect ok_rect{panel_size.width - 80, 102,
                                                    70, 18};

    static constexpr std::string_view title = "HI-RES TEXTURES";
    static constexpr std::string_view text =
        "THE ENHANCED LOOK CAN DRAW SHARPER TEXTURES, UPSCALED FROM YOUR OWN "
        "GAME DATA. MAKE THEM ONCE WITH GENERATE HI-RES TEXTURES UNDER OPTIONS "
        "- MODS (A 50 MB DOWNLOAD, A FEW MINUTES ON A VULKAN GPU) OR WITH "
        "TOOLS/UPSCALE AS DOCS/HIRES-TEXTURES.MD SAYS.";

    HiresNotice();

    std::string name() const override { return "hires"; }
    void opened() override;
    void back() override;
    void draw(MenuPainter& painter) override;

    /// The notice is due: the enhanced look, no texture mod in use, never
    /// dismissed.
    static bool due(const settings::MenuSettings& s, const MenuContext& c);

private:
    void dismiss();
};

/// GENERATE HI-RES TEXTURES? (from MODS): what it takes, then YES starts it
/// (the MODS screen runs it) and NO or Esc goes back.
class GenerateBox final : public PanelScreen {
public:
    static constexpr LayoutSize panel_size{236, 100};
    static constexpr retroeng::render::Rect text_rect{10, 22, 216, 52};
    static constexpr retroeng::render::Rect yes_rect{10, 78, 70, 18};
    static constexpr retroeng::render::Rect no_rect{panel_size.width - 80, 78,
                                                    70, 18};

    static constexpr std::string_view text =
        "UPSCALE EVERY TEXTURE 4X WITH REAL-ESRGAN? IT DOWNLOADS THE UPSCALER "
        "ONCE (ABOUT 50 MB), NEEDS A VULKAN GPU AND TAKES A FEW MINUTES. ESC "
        "CANCELS.";

    explicit GenerateBox(std::function<void()> yes);

    std::string name() const override { return "generatehires"; }
    void opened() override;
    void draw(MenuPainter& painter) override;

private:
    std::function<void()> yes_;
};

}  // namespace skynet::menu
