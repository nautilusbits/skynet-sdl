#pragma once

// Port of SkyNet.Game/Menu/MenuPainter.cs: draws the menus on the renderer's
// canvas in DOS pixels of the 320 x 200 screen (MenuFrame): .IMG art from the
// front archive (MDMDIMGS.BSA, SkyNET's copy in Future Shock) through the
// palette each screen uses (MENU.COL, BRIEF.COL, BRIEF2.COL, SKYNTRMP.COL), the
// FONT00NN.FNT fonts, fills and highlights. Textures are made once each and
// released with the painter.

#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/handles.h"
#include "retroeng/render/rectangle.h"
#include "formats/palette.h"
#include "gameplay/hud/hud_font.h"
#include "core/case_insensitive_less.h"
#include "ui/menu/menu_frame.h"
#include "ui/menu/menu_item.h"
#include "ui/menu/menu_layout.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class BsaArchive;
class GameData;
}  // namespace skynet::formats

namespace skynet::menu {

class AvatarPreview;
class TacticalPreview;

class MenuPainter {
public:
    /// The soft highlight over a button DOS has no lit art for (the Godot
    /// port's hover).
    static constexpr retroeng::Vec4 highlight_colour{1.0f, 1.0f, 1.0f, 0.22f};
    /// A chosen option (difficulty, detail, stereo).
    static constexpr retroeng::Vec4 mark_colour{0.35f, 0.95f, 0.55f, 0.30f};
    static constexpr retroeng::Vec4 text_green{0.55f, 1.0f, 0.65f, 1.0f};
    static constexpr retroeng::Vec4 text_pale{0.83f, 0.93f, 0.84f, 1.0f};
    static constexpr retroeng::Vec4 black{0.0f, 0.0f, 0.0f, 1.0f};

    MenuPainter(retroeng::render::Renderer& renderer,
                const formats::GameData& data);
    MenuPainter(const MenuPainter&) = delete;
    MenuPainter& operator=(const MenuPainter&) = delete;
    ~MenuPainter();

    /// The whole window (in stereo an eye's): the DOS screen stretched over it.
    MenuFrame screen() const;

    /// The frame the screen being drawn uses; the window's by default.
    MenuFrame frame() const;

    /// Draws in `frame` until the next call; none: the window's.
    void use(std::optional<MenuFrame> frame) { frame_ = std::move(frame); }

    retroeng::render::Renderer& renderer() { return renderer_; }

    /// The host screen's turning avatar (made on first use).
    AvatarPreview& avatars();
    /// The TACTICAL tab's spinning unit (made on first use).
    TacticalPreview& tactical();

    /// A palette texture by .COL name; the UI palette when the archive lacks
    /// it.
    std::optional<retroeng::render::TextureHandle> palette(std::string_view col);

    /// The colour of `index` in a .COL (a font's DOS colour); nullopt when the
    /// archive lacks it.
    std::optional<retroeng::Vec4> palette_colour(std::string_view col, int index);

    /// An .IMG's size; nullopt when the archive lacks it.
    std::optional<LayoutSize> image_size(std::string_view name);

    /// Draws an .IMG 1:1 with its top-left at DOS (x, y); false when it is
    /// missing.
    bool image(std::string_view name, std::string_view palette, int x, int y,
               float alpha = 1.0f);

    /// Draws an .IMG stretched over a DOS rectangle.
    bool image(std::string_view name, std::string_view palette,
               const retroeng::render::Rect& target, float alpha = 1.0f);

    /// Part of an .IMG (`source`, in its pixels) drawn over a DOS rectangle:
    /// the screens DOS has no art for are cut from the art it has. False when
    /// it is missing.
    bool image_part(std::string_view name, std::string_view palette,
                    const retroeng::render::Rect& source,
                    const retroeng::render::Rect& target);

    /// Part of an .IMG repeated over a DOS rectangle (the last copies cut to
    /// fit).
    bool image_tiled(std::string_view name, std::string_view palette,
                     const retroeng::render::Rect& source,
                     const retroeng::render::Rect& target);

    /// Frame `frame` of a .CFA (the lit buttons: MAIN1BTN, NETGAME2, OPTBTN...)
    /// with its top-left at DOS `at`, index 0 clear; false when it is missing.
    bool cel(std::string_view name, int frame, const LayoutPoint& at,
             std::string_view palette = MenuLayout::menu_palette) {
        return cel(name, frame, at, std::numeric_limits<int>::max(), palette);
    }

    /// The left `width` DOS pixels of a .CFA frame (a bar filling up).
    bool cel(std::string_view name, int frame, const LayoutPoint& at, int width,
             std::string_view palette = MenuLayout::menu_palette);

    /// Draws an .IMG 1:1 at DOS (x, y) in a .COL, both read from the game's
    /// own data, not the front archive (Future Shock reads SkyNET's first):
    /// Future Shock's own art. False when either is missing. Each of
    /// `patches` then copies the art's source over its target: baked buttons
    /// covered with the art's own background.
    bool own_image(std::string_view name, std::string_view palette, int x,
                   int y, const std::vector<ImagePatch>& patches = {});

    /// A picture that changes from frame to frame (a movie's), its palette
    /// indices through `palette`, over a DOS rectangle; uploaded only when it
    /// changed (the palette: when it is another object).
    void picture(const std::vector<std::uint8_t>& pixels,
                 const LayoutSize& size,
                 const std::shared_ptr<const formats::Palette>& palette,
                 const retroeng::render::Rect& target);

    void fill(const retroeng::render::Rect& dos, const retroeng::Vec4& colour);

    /// The whole window (the strips beside the DOS screen too).
    void fill_window(const retroeng::Vec4& colour);

    /// The highlight over a baked button: DOS's lit frame of it, else a soft
    /// light exactly over its rectangle.
    void highlight(const MenuItem& item);
    void highlight(const retroeng::render::Rect& dos);

    /// A chosen option: DOS's lit frame when there is one, else mark_colour.
    void mark(const MenuItem& item, const std::optional<LitArt>& lit);
    void mark(const retroeng::render::Rect& dos);

    void outline(const retroeng::render::Rect& dos,
                 const retroeng::Vec4& colour);

    /// A FONT00NN.FNT (SkyNET's copy in Future Shock); nullopt when absent.
    std::optional<retroeng::render::BitmapFont>& font(std::string_view name);

    /// One line at DOS (x, y) (its top), aligned on x; returns the width in
    /// DOS pixels. `origin` utf8 for names from mods, settings or the
    /// network.
    int text(std::string_view font, std::string_view text, float x, float y,
             const retroeng::Vec4& colour,
             retroeng::render::TextAlign align =
                 retroeng::render::TextAlign::left,
             hud::TextOrigin origin = hud::TextOrigin::dos);

    /// A line centred in a DOS rectangle, cut to fit its width.
    void text_in(std::string_view font, std::string text,
                 const retroeng::render::Rect& box,
                 const retroeng::Vec4& colour,
                 hud::TextOrigin origin = hud::TextOrigin::dos);

    /// The menu's short notice, centred near the bottom of the screen; our
    /// own text or the network's, so UTF-8.
    void toast(std::string_view text);

    /// A text file of the briefing archive (MDMDBRIF.BSA), e.g. a TACTICAL
    /// dossier; nullopt when absent.
    std::optional<std::string>& brief_text(std::string_view name);

    /// Releases every texture the painter made.
    void dispose();

private:
    struct SizedTexture {
        retroeng::render::TextureHandle handle;
        int width = 0;
        int height = 0;
    };

    formats::BsaArchive* archive();
    std::optional<SizedTexture> load(std::string_view name);
    retroeng::render::TextureHandle own(retroeng::render::TextureHandle texture);
    void forget(retroeng::render::TextureHandle texture);

    // The changing picture (a movie's): its textures and what they hold.
    struct Picture {
        retroeng::render::TextureHandle pixels;
        retroeng::render::TextureHandle palette;
        std::vector<std::uint8_t> shown;
        std::shared_ptr<const formats::Palette> colours;
        LayoutSize size;
    };

    retroeng::render::Renderer& renderer_;
    const formats::GameData& data_;
    std::map<std::string, std::optional<retroeng::render::TextureHandle>,
             CaseInsensitiveLess>
        palettes_;
    std::map<std::string, std::optional<formats::Palette>, CaseInsensitiveLess>
        colours_;
    std::map<std::string, std::optional<SizedTexture>, CaseInsensitiveLess>
        images_;
    std::map<std::string, std::vector<SizedTexture>, CaseInsensitiveLess> cels_;
    std::optional<MenuFrame> frame_;
    std::map<std::string, std::optional<retroeng::render::BitmapFont>,
             CaseInsensitiveLess>
        fonts_;
    std::map<std::string, std::optional<std::string>, CaseInsensitiveLess>
        texts_;
    std::vector<retroeng::render::TextureHandle> owned_;
    std::unique_ptr<formats::BsaArchive> images0_;
    bool images_tried_ = false;
    std::unique_ptr<AvatarPreview> avatars_;
    std::unique_ptr<TacticalPreview> tactical_;
    std::optional<Picture> picture_;
};

}  // namespace skynet::menu
