#pragma once

// Port of SkyNet.Game/Menu/MenuLayout.cs: the menu art and where its baked
// buttons are, in DOS pixels of each image. A button's rectangle is the
// bounding box of DOS's lit frame of it (MAIN1BTN.CFA, NETGAME2.CFA,
// OPTBTN.CFA, DETBTN.CFA, CONBTN.CFA, QUITBTN.CFA, RESTBTN.CFA, LOADBTN.IMG),
// placed where DOS puts that art over the panel (the .CFA's screen position
// less the panel .IMG's); the slots and the CONTROLS key boxes, which have no
// lit art, are the Godot port's measurements (menu.gd). Panels are centred on
// the screen and scaled as the Godot port scales them (MenuFrame::panel).
//
// Plain data and arithmetic: no renderer, so the tests check the measurements
// without one.

#include <array>
#include <optional>
#include <string_view>

#include "retroeng/render/rectangle.h"
#include "ui/menu/menu_frame.h"

namespace skynet::menu {

using retroeng::render::Rect;

/// Part of an image (its pixels) copied over another part: Source over
/// Target.
struct ImagePatch {
    Rect source;
    Rect target;
};

/// System.Drawing.Size, in DOS pixels.
struct LayoutSize {
    int width = 0;
    int height = 0;
};

/// System.Drawing.Point, in DOS pixels.
struct LayoutPoint {
    int x = 0;
    int y = 0;
};

/// The mission screen's tabs (FUN_0012c300).
enum class MissionTab { Begin, Briefing, Tactical, Statistics };

/// One CONTROLS key box: its CONTROLS.DAT slot and where it sits on
/// CONTROLS.IMG.
struct ControlBox {
    std::string_view slot;
    Rect box;
};

/// A CONTROLS slot and the C# app's action name it binds.
struct ControlAction {
    std::string_view slot;
    std::string_view action;
};

/// One mission-screen tab: its art, grey and lit.
struct BriefTab {
    MissionTab tab = MissionTab::Begin;
    Rect rect;
    std::string_view grey;
    std::string_view green;
};

struct MenuLayout {
    // Palettes (MDMDIMGS.BSA).
    /// DOS never loads MENU.COL: menus draw in SKYNET.COL, whose UI colours
    /// MENU.COL copies with magenta filler elsewhere (RESTBTN.CFA, SAVE.IMG
    /// hit the filler, issue #33).
    static constexpr std::string_view menu_palette = "SKYNET.COL";
    static constexpr std::string_view title_palette = "SKYNTRMP.COL";
    static constexpr std::string_view brief_palette = "BRIEF.COL";
    static constexpr std::string_view scene_palette = "BRIEF2.COL";

    // The Godot port's panel scales on its 1280 x 720 canvas (menu.gd
    // *_PANEL_SCALE, main.gd RESTART_BOX_SCALE).
    static constexpr float new_game_scale = 4.0f;
    static constexpr float slots_scale = 3.0f;
    static constexpr float options_scale = 3.0f;
    static constexpr float detail_scale = 3.0f;
    static constexpr float controls_scale = 4.0f;
    static constexpr float mouse_scale = 3.0f;
    static constexpr float box_scale = 4.0f;

    // The title screen and its bar.
    static constexpr std::string_view title_image = "SKYNTRMP.IMG";
    /// Future Shock's loading art: its own T-800 title still (MDMDIMGS.BSA)
    /// and palette.
    static constexpr std::string_view shock_loading_image = "DEMOSCR3.IMG";
    static constexpr std::string_view shock_loading_palette = "DEMOSCR3.COL";
    /// The demo menu's BEGIN and DOS buttons baked into DEMOSCR3.IMG's top
    /// corners, shadows included: a loading frame has no buttons.
    static constexpr std::array<Rect, 2> shock_loading_buttons{
        {Rect{0, 0, 56, 15}, Rect{274, 0, 46, 15}}};
    /// Each button covered by the plain background strip just below it
    /// (rows 15-29).
    static constexpr std::array<ImagePatch, 2> shock_loading_patches{{
        {Rect{0, 15, 56, 15}, shock_loading_buttons[0]},
        {Rect{274, 15, 46, 15}, shock_loading_buttons[1]},
    }};
    static constexpr std::string_view title_bar = "MAIN1.IMG";
    static constexpr std::string_view game_bar = "MAIN2.IMG";
    static constexpr int bar_height = 17;

    /// MAIN1.IMG: NEW GAME / LOAD / SAVE / OPTIONS / QUIT; MAIN2.IMG has
    /// RETURN in the first place. MAIN1BTN.CFA / MAIN2BTN.CFA frames 0-4 light
    /// them, at (0, 0).
    static constexpr std::array<Rect, 5> bar_items{{
        Rect{0, 0, 92, bar_height},
        Rect{92, 0, 52, bar_height},
        Rect{144, 0, 53, bar_height},
        Rect{197, 0, 78, bar_height},
        Rect{275, 0, 45, bar_height},
    }};

    static constexpr std::string_view title_bar_lit = "MAIN1BTN.CFA";
    static constexpr std::string_view game_bar_lit = "MAIN2BTN.CFA";

    // NETGAME1.IMG, the NEW GAME dialog (198 x 132).
    static constexpr std::string_view new_game_image = "NETGAME1.IMG";
    static constexpr LayoutSize new_game_size{198, 132};
    static constexpr Rect new_game_multi{15, 10, 169, 19};
    static constexpr Rect new_game_one{15, 35, 169, 19};
    static constexpr Rect new_game_future_shock{15, 85, 169, 19};
    static constexpr Rect new_game_exit{154, 114, 44, 18};
    /// NETGAME2.CFA: MULTI-PLAYER, ONE PLAYER, TUTORIAL, FUTURE SHOCK, EXIT lit;
    /// DOS (76, 44) over the panel's (61, 34).
    static constexpr std::string_view new_game_lit = "NETGAME2.CFA";
    static constexpr LayoutPoint new_game_lit_at{15, 10};
    /// POPUPFS1.IMG (172 x 86, DOS at (74, 57)): "Future Shock data
    /// missing" and OK. The menu table at 0x36508 (v1.01) holds one button,
    /// DOS (140, 121)-(173, 136), lit by POPUPFS2.CFA's frame 0 at (139, 121).
    static constexpr std::string_view future_shock_missing = "POPUPFS1.IMG";
    static constexpr std::string_view future_shock_missing_lit = "POPUPFS2.CFA";
    static constexpr LayoutSize notice_size{172, 86};
    static constexpr Rect notice_ok{65, 64, 35, 17};
    static constexpr LayoutPoint notice_lit_at{65, 64};

    // NETJOIN1.IMG (198 x 80), MULTI-PLAYER: NEW GAME / JOIN GAME / EXIT
    // (SKYNET.EXE v1.01 0x11e6a5). Its header puts it at (50, 38); NETJOIN2.CFA
    // lights the three at DOS (65, 47).
    static constexpr std::string_view net_choice_image = "NETJOIN1.IMG";
    static constexpr LayoutSize net_choice_size{198, 80};
    static constexpr LayoutPoint net_choice_origin{50, 38};
    static constexpr Rect net_choice_new{15, 9, 169, 20};
    static constexpr Rect net_choice_join{15, 34, 169, 20};
    static constexpr Rect net_choice_exit{154, 61, 44, 19};
    static constexpr std::string_view net_choice_lit = "NETJOIN2.CFA";
    static constexpr LayoutPoint net_choice_lit_at{15, 9};
    static constexpr float net_choice_scale = 4.0f;

    // NETMENU1.IMG (320 x 200), the network game screen (0x127bc2): its baked
    // boxes as the Godot port's menu.gd measured them; NETMENU2.CFA lights
    // START / EXIT at DOS (213, 144).
    static constexpr std::string_view net_menu_image = "NETMENU1.IMG";
    static constexpr LayoutSize net_menu_size{320, 200};
    static constexpr float net_menu_scale = 3.2f;
    static constexpr Rect net_name{33, 9, 96, 9};
    static constexpr Rect net_skill{63, 24, 14, 7};
    /// LOCKED (DOS's box beside SKILL LEVEL): Y for a game with a password.
    static constexpr Rect net_locked{114, 24, 13, 7};
    static constexpr Rect net_area{168, 9, 145, 9};
    static constexpr Rect net_max_players{209, 24, 13, 7};
    static constexpr Rect net_time{249, 24, 63, 7};
    static constexpr Rect net_goal{166, 38, 65, 9};
    static constexpr Rect net_kills{247, 38, 65, 9};
    static constexpr Rect net_score_kill{212, 51, 25, 8};
    static constexpr Rect net_score_death{277, 51, 25, 8};
    static constexpr Rect net_score_hit{212, 63, 25, 8};
    static constexpr Rect net_replenish{181, 144, 13, 8};
    /// The big box on the left (the Godot port's turning body; the join
    /// screen's server list).
    static constexpr Rect net_left_box{8, 35, 121, 124};
    /// The message box along the bottom (the fields DOS's screen did not
    /// have).
    static constexpr Rect net_bottom_box{8, 165, 305, 30};
    /// The item boxes: the left column JEEPS ... HEALTH, the right
    /// SLUGTHROWERS ... ROCKETS, 11 apart from y 74.
    static constexpr std::array<std::string_view, 6> net_items_left{{
        "jeeps", "hks", "bullets", "energy", "armor", "health",
    }};
    static constexpr std::array<std::string_view, 6> net_items_right{{
        "slugthrowers", "lasers", "plasmas", "launchers", "grenades",
        "rockets",
    }};
    static constexpr Rect net_item(int column, int row) {
        return Rect{column == 0 ? 181 : 282, 74 + 11 * row, 13, 8};
    }
    static constexpr Rect net_start{213, 144, 66, 17};
    static constexpr Rect net_exit{279, 144, 41, 17};
    static constexpr std::string_view net_menu_lit = "NETMENU2.CFA";
    static constexpr LayoutPoint net_menu_lit_at{213, 144};
    /// The fields' font (the menus' small one, as the LOAD slots).
    static constexpr std::string_view net_font = "FONT0004.FNT";

    // NETSCAN1.IMG (119 x 43), SCANNING NETWORK / APPS. FOUND (0x127ab7), here
    // at the foot of the left box; NETSCAN2.CFA's bar at (10, 23) of it.
    static constexpr std::string_view net_scan_image = "NETSCAN1.IMG";
    static constexpr LayoutSize net_scan_size{119, 43};
    static constexpr LayoutPoint net_scan_at{9, 115};
    static constexpr LayoutPoint net_scan_bar_at{10, 23};
    static constexpr Rect net_scan_found{79, 30, 16, 9};
    static constexpr std::string_view net_scan_bar = "NETSCAN2.CFA";

    // NAME.IMG (198 x 57), the new-game dialog: NAME and CALL SIGN (SKYNET.EXE
    // v1.01 0x135345).
    static constexpr std::string_view name_image = "NAME.IMG";
    static constexpr LayoutSize name_size{198, 57};
    /// Drawn centred on (160, 100) (0x13af00, flags 0x12): a row lower than
    /// centred() puts it.
    static constexpr LayoutPoint name_origin{61, 72};
    /// Where each field's text starts over the image (0x53929); the boxes
    /// round them are the art's.
    static constexpr std::array<LayoutPoint, 2> name_text_at{{{70, 21},
                                                              {70, 41}}};
    static constexpr Rect name_field{69, 19, 113, 10};
    static constexpr Rect call_sign_field{69, 39, 113, 10};
    static constexpr std::string_view name_font = "FONT0004.FNT";
    /// The edit's cursor (0x53939), after the text of the field being edited;
    /// it does not blink.
    static constexpr std::string_view name_cursor = "_";
    /// The text's MENU.COL index (0x12f7bb with ecx 0x104B5: font 4,
    /// colour 0xB5).
    static constexpr int name_text_index = 0xB5;
    /// Scaled as the NEW GAME dialog it opens from.
    static constexpr float name_scale = new_game_scale;

    // LOAD.IMG / SAVE.IMG (232 x 164): ten slot bars and EXIT.
    static constexpr std::string_view load_image = "LOAD.IMG";
    static constexpr std::string_view save_image = "SAVE.IMG";
    static constexpr LayoutSize slots_size{232, 164};
    static constexpr int slots = 10;
    static constexpr Rect slot(int index) {
        return Rect{12, 17 + 12 * index, 208, 12};
    }
    static constexpr Rect slots_exit{189, 147, 43, 17};
    /// LOADBTN.IMG, EXIT lit: DOS (234, 163) over the panel's (45, 16).
    static constexpr std::string_view slots_exit_lit = "LOADBTN.IMG";

    // OPTIONS.IMG (198 x 123).
    static constexpr std::string_view options_image = "OPTIONS.IMG";
    static constexpr LayoutSize options_size{198, 123};
    static constexpr Rect options_controls{0, 105, 93, 18};
    static constexpr Rect options_detail{93, 105, 62, 18};
    static constexpr Rect options_exit{155, 106, 43, 17};
    static constexpr Rect options_sound{59, 25, 112, 8};
    static constexpr Rect options_music{59, 42, 112, 8};
    static constexpr Rect options_stereo{9, 68, 54, 28};
    static constexpr std::array<Rect, 3> options_difficulty{{
        Rect{80, 74, 35, 18},
        Rect{115, 74, 35, 18},
        Rect{150, 74, 36, 18},
    }};
    /// OPTBTN.CFA, drawn at (0, 25) of the panel: 0 / 1 the SOUND / MUSIC
    /// bars' red fill, 2 REVERSE STEREO, 3-5 and 6-8 LOW / MED / HIGH (two lit
    /// sets), 9 CONTROLS, 10 DETAIL, 11 EXIT.
    static constexpr std::string_view options_lit = "OPTBTN.CFA";
    static constexpr LayoutPoint options_lit_at{0, 25};

    // DETAIL.IMG (198 x 102), RENDER DETAIL: LOW / MED / HIGH, RESOLUTION
    // 320 / 640, EXIT (measured off the art for this port).
    static constexpr std::string_view detail_image = "DETAIL.IMG";
    static constexpr LayoutSize detail_size{198, 102};
    static constexpr std::array<Rect, 3> detail_levels{{
        Rect{46, 27, 35, 18},
        Rect{81, 27, 35, 18},
        Rect{116, 27, 36, 18},
    }};
    /// DOS's RESOLUTION caption and its two buttons, covered by the port's
    /// GAMEPLAY.
    static constexpr Rect detail_resolution_area{4, 48, 190, 34};
    /// GAMEPLAY (GameplayScreen), across both RESOLUTION buttons.
    static constexpr Rect detail_gameplay{32, 61, 132, 19};
    static constexpr std::array<Rect, 2> detail_resolution{{
        Rect{32, 61, 65, 19},
        Rect{101, 61, 63, 19},
    }};
    static constexpr Rect detail_exit{155, 85, 43, 17};
    /// DETBTN.CFA, DOS (82, 65) over the panel's (50, 38): 0-2 and 3-5
    /// LOW / MED / HIGH, 6-7 and 8-9 320 x 200 / 640 x 480 (two lit sets
    /// each), 10 EXIT.
    static constexpr std::string_view detail_lit = "DETBTN.CFA";
    static constexpr LayoutPoint detail_lit_at{32, 27};

    // CONTROLS.IMG (269 x 166), CONTROL CONFIGURATION: the 17 boxes of
    // CONTROLS.DAT.
    static constexpr std::string_view controls_image = "CONTROLS.IMG";
    static constexpr LayoutSize controls_size{269, 166};
    static constexpr std::array<ControlBox, 17> control_boxes{{
        {"forward", Rect{77, 25, 48, 8}},
        {"back", Rect{77, 37, 48, 8}},
        {"turn_left", Rect{77, 49, 48, 8}},
        {"turn_right", Rect{77, 61, 48, 8}},
        {"left", Rect{77, 73, 48, 8}},
        {"right", Rect{77, 85, 48, 8}},
        {"fire", Rect{77, 102, 48, 8}},
        {"throw", Rect{77, 115, 48, 8}},
        {"activate", Rect{77, 128, 48, 8}},
        {"slide", Rect{201, 25, 48, 8}},
        {"sprint", Rect{201, 37, 48, 8}},
        {"up", Rect{201, 49, 48, 8}},
        {"down", Rect{201, 61, 48, 8}},
        {"look_up", Rect{201, 82, 48, 8}},
        {"look_down", Rect{201, 95, 48, 8}},
        {"center_view", Rect{201, 108, 48, 8}},
        {"automap", Rect{201, 128, 48, 8}},
    }};
    static constexpr Rect controls_joystick{0, 149, 85, 17};
    static constexpr Rect controls_mouse{85, 149, 63, 17};
    static constexpr Rect controls_default{148, 149, 77, 17};
    static constexpr Rect controls_exit{226, 149, 43, 17};
    /// CONBTN.CFA, DOS (30, 166) over the panel's (30, 17): JOYSTICK, MOUSE,
    /// DEFAULT, EXIT lit.
    static constexpr std::string_view controls_lit = "CONBTN.CFA";
    static constexpr LayoutPoint controls_lit_at{0, 149};

    // MOUSE.IMG (198 x 96), MOUSE SENSITIVITY (CONTROLS -> MOUSE, SKYNET.EXE
    // v1.01 loop 0x140c77): HORIZONTAL and VERTICAL bars of 11 red segments,
    // REVERSE VERTICAL, EXIT.
    static constexpr std::string_view mouse_image = "MOUSE.IMG";
    static constexpr LayoutSize mouse_size{198, 96};
    /// The bars' wells; their segments are 7 wide (the last 8), 10 apart, from
    /// x 74, rows 27 and 44, 6 high.
    static constexpr Rect mouse_horizontal{72, 26, 112, 8};
    static constexpr Rect mouse_vertical{72, 43, 112, 8};
    static constexpr int mouse_segment_x = 74;
    static constexpr int mouse_segment_pitch = 10;
    static constexpr int mouse_segment_width = 7;
    static constexpr std::array<int, 2> mouse_segment_y{{27, 44}};
    static constexpr int mouse_segment_height = 6;
    /// A gap of the well between two segments, stretched over a segment that
    /// is not lit.
    static constexpr Rect mouse_segment_gap{81, 27, 3, 6};
    static constexpr Rect mouse_reverse{10, 64, 94, 17};
    static constexpr Rect mouse_exit{155, 79, 43, 17};
    /// MOUSBTN.CFA: REVERSE VERTICAL, EXIT lit, at the REVERSE VERTICAL
    /// button's top-left.
    static constexpr std::string_view mouse_lit = "MOUSBTN.CFA";
    static constexpr LayoutPoint mouse_lit_at{10, 64};

    /// The CONTROLS boxes -> the C# app's action names (SkyNet.App's
    /// ActionSet).
    static constexpr std::array<ControlAction, 17> default_control_actions{{
        {"forward", "Forward"},
        {"back", "Back"},
        {"turn_left", "Turn left"},
        {"turn_right", "Turn right"},
        {"left", "Strafe left"},
        {"right", "Strafe right"},
        {"fire", "Fire"},
        {"throw", "Throw"},
        {"activate", "Use"},
        {"slide", "Slide"},
        {"sprint", "Run"},
        {"up", "Jump"},
        {"down", "Crouch"},
        {"look_up", "Look up"},
        {"look_down", "Look down"},
        {"center_view", "Center view"},
        {"automap", "Automap"},
    }};

    /// The action a CONTROLS slot names, nullopt when the slot is unknown.
    static constexpr std::optional<std::string_view> default_control_action(
        std::string_view slot) {
        for (const ControlAction& a : default_control_actions) {
            if (a.slot == slot) {
                return a.action;
            }
        }
        return std::nullopt;
    }

    // QUIT.IMG ("QUIT TO DOS?"), QUITMAIN.IMG ("QUIT TO MAIN MENU?"),
    // RESTART.IMG ("RESTART MISSION?"): the same 96 x 37 box, YES and NO baked
    // in.
    static constexpr std::string_view quit_image = "QUIT.IMG";
    static constexpr std::string_view quit_main_image = "QUITMAIN.IMG";
    static constexpr std::string_view restart_image = "RESTART.IMG";
    static constexpr LayoutSize box_size{96, 37};
    static constexpr Rect box_yes{0, 20, 53, 17};
    static constexpr Rect box_no{53, 20, 43, 17};
    /// QUITBTN.CFA (QUIT, QUITMAIN) and RESTBTN.CFA (RESTART): YES, NO lit, at
    /// (0, 20) of the box.
    static constexpr std::string_view quit_lit = "QUITBTN.CFA";
    static constexpr std::string_view restart_lit = "RESTBTN.CFA";
    static constexpr LayoutPoint box_lit_at{0, 20};

    // The mission screen (FUN_0012c300): BUTTON04..11 tabs, the picture,
    // MENU000.IMG with the text.
    static constexpr std::string_view brief_panel = "MENU000.IMG";
    static constexpr std::string_view tactical_backdrop = "TACTBAK.IMG";
    /// TACTICAL / STATISTICS palette: FUN_0012ddad sets BRIEF2.COL only for
    /// the BRIEFING tab's scene; TACTBAK.IMG in it turns into cyan noise.
    static constexpr std::string_view tactical_palette = brief_palette;
    static constexpr Rect brief_picture{0, 14, 320, 136};
    static constexpr Rect brief_panel_rect{0, 150, 320, 50};
    static constexpr Rect brief_up{299, 150, 21, 25};
    static constexpr Rect brief_down{299, 175, 21, 25};
    static constexpr Rect brief_text{7, 154, 288, 42};

    static constexpr std::array<BriefTab, 4> brief_tabs{{
        {MissionTab::Begin, Rect{0, 0, 55, 14}, "BUTTON04.IMG", "BUTTON05.IMG"},
        {MissionTab::Briefing, Rect{55, 0, 80, 14}, "BUTTON06.IMG",
         "BUTTON07.IMG"},
        {MissionTab::Tactical, Rect{135, 0, 82, 14}, "BUTTON08.IMG",
         "BUTTON09.IMG"},
        {MissionTab::Statistics, Rect{217, 0, 103, 14}, "BUTTON10.IMG",
         "BUTTON11.IMG"},
    }};

    /// A panel of `size` centred on the 320 x 200 screen.
    static constexpr LayoutPoint centred(LayoutSize size) {
        return LayoutPoint{(MenuFrame::screen_width - size.width) / 2,
                           (MenuFrame::screen_height - size.height) / 2};
    }

    static constexpr Rect at(LayoutPoint origin, Rect r) {
        return Rect{origin.x + r.x, origin.y + r.y, r.width, r.height};
    }
};

}  // namespace skynet::menu
