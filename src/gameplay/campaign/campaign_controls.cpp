#include "gameplay/campaign/campaign_controls.h"

#include <utility>

#include "retroeng/platform/gamepad_map.h"
#include "gameplay/weapons/inventory.h"

namespace skynet::campaign {

namespace {

using retroeng::platform::PadButton;

/// "Weapon 1".."Weapon 7" bound to the digits.
std::string digit(int number) { return std::to_string(number); }

}  // namespace

CampaignControls::CampaignControls() {
    forward = actions.add("Forward", {"W", "Up"});
    back = actions.add("Back", {"S", "Down"});
    left = actions.add("Strafe left", {"A"});
    right = actions.add("Strafe right", {"D"});
    run = actions.add("Run", {"Left Shift", "Right Shift"});
    jump = actions.add("Jump", {"Space"});
    crouch = actions.add("Crouch", {"C"});
    turn_left = actions.add("Turn left", {"Left"});
    turn_right = actions.add("Turn right", {"Right"});
    look_up = actions.add("Look up", {"PageUp"});
    look_down = actions.add("Look down", {"PageDown"});
    slide = actions.add("Slide", {"Left Alt"});
    use = actions.add("Use", {"E"});
    fire = actions.add("Fire", {"Left mouse", "Left Ctrl"});
    throw_item = actions.add("Throw", {"Right mouse"});
    // Keys 1-7 only: DOS gives 8-0 no weapon group (#44).
    for (int key = 1; key <= static_cast<int>(weapon_keys.size()); ++key) {
        weapon_keys[static_cast<std::size_t>(key - 1)] =
            actions.add("Weapon " + digit(key), {digit(key)});
    }
    previous_weapon = actions.add("Previous weapon", {";", "Wheel up"});
    next_weapon = actions.add("Next weapon", {"'", "Wheel down"});
    for (int item = 1; item <= 5; ++item) {
        thrown_keys[static_cast<std::size_t>(item - 1)] =
            actions.add("Thrown item " + digit(item), {"F" + digit(item)});
    }
    // No default key: the console's noclip, or a key given by bind.
    noclip = actions.add("Noclip");
    quick_save = actions.add("Quick save", {"F6"});
    quick_load = actions.add("Quick load", {"F7"});
    confirm = actions.add("Confirm", {"Return"});
    pause = actions.add("Menu", {"Escape"});
    // Last, so the actions before it keep the ids old demos recorded.
    automap = actions.add("Automap", {"Tab"});
    // The automap's own keys (DOS reads the arrows and +/- scancodes in it,
    // 0x13dd70).
    automap_moves.turn_left = actions.add("Automap turn left", {"Left"});
    automap_moves.turn_right = actions.add("Automap turn right", {"Right"});
    automap_moves.tilt_up = actions.add("Automap tilt up", {"Up"});
    automap_moves.tilt_down = actions.add("Automap tilt down", {"Down"});
    automap_moves.zoom_in = actions.add("Automap zoom in", {"Keypad +", "="});
    automap_moves.zoom_out = actions.add("Automap zoom out", {"Keypad -", "-"});
    // No default key (F1-F5 pick directly): the touch screen's one button for
    // the thrown item (#32).
    next_thrown = actions.add("Next thrown item");

    actions.walk = retroeng::platform::WalkActions{forward, back, left, right,
                                                   run};
    actions.pause = pause;
    actions.tap = fire;
    // The gamepad's defaults (Xbox labels; the sticks walk and look, Start is
    // Menu): an FPS scheme. A also skips the end screen; DOS has no map, so
    // Back quick-saves; the d-pad picks thrown items 1-4 (F1-F4).
    actions.pad(fire, {PadButton::RightTrigger});
    actions.pad(throw_item, {PadButton::LeftTrigger});
    actions.pad(jump, {PadButton::South});
    actions.pad(confirm, {PadButton::South});
    actions.pad(crouch, {PadButton::East});
    actions.pad(use, {PadButton::West});
    actions.pad(next_weapon, {PadButton::North, PadButton::RightShoulder});
    actions.pad(previous_weapon, {PadButton::LeftShoulder});
    actions.pad(run, {PadButton::LeftStick});
    actions.pad(quick_save, {PadButton::Back});
    actions.pad(thrown_keys[0], {PadButton::DpadUp});
    actions.pad(thrown_keys[1], {PadButton::DpadRight});
    actions.pad(thrown_keys[2], {PadButton::DpadDown});
    actions.pad(thrown_keys[3], {PadButton::DpadLeft});
    actions.pad(automap, {PadButton::RightStick});
    actions.pad(automap_moves.turn_left, {PadButton::DpadLeft});
    actions.pad(automap_moves.turn_right, {PadButton::DpadRight});
    actions.pad(automap_moves.tilt_up, {PadButton::DpadUp});
    actions.pad(automap_moves.tilt_down, {PadButton::DpadDown});
    actions.pad(automap_moves.zoom_in, {PadButton::RightShoulder});
    actions.pad(automap_moves.zoom_out, {PadButton::LeftShoulder});

    // The on-screen buttons (touch screens): columns from the right edge, rows
    // from the bottom. DOS has no map screen (the HUD's radar is the map), so
    // there is no map button.
    // FIRE aims: a finger held on it turns the view as it drags (owner
    // request).
    retroeng::platform::TouchSlot fire_slot;
    fire_slot.action = fire;
    fire_slot.label = "FIRE";
    fire_slot.aim = retroeng::platform::TouchAim::Look;
    actions.add_touch(std::move(fire_slot));
    actions.add_touch(jump, "JUMP", 1, 0);
    actions.add_touch(use, "USE", 0, 1);
    actions.add_touch(throw_item, "ALT", 1, 1);
    actions.add_touch(next_weapon, "WPN+", 0, 2);
    actions.add_touch(previous_weapon, "WPN-", 1, 2);
    actions.add_touch(next_thrown, "ITEM", 2, 1);

    player.forward = forward;
    player.back = back;
    player.left = left;
    player.right = right;
    player.run = run;
    player.jump = jump;
    player.crouch = crouch;
    player.turn_left = turn_left;
    player.turn_right = turn_right;
    player.look_up = look_up;
    player.look_down = look_down;
    player.slide = slide;
}

CampaignControls CampaignControls::create() { return CampaignControls(); }

std::vector<std::string> CampaignControls::names() const {
    std::vector<std::string> out;
    out.reserve(static_cast<std::size_t>(actions.count()));
    for (int id = 0; id < actions.count(); ++id) {
        out.push_back(actions.name(id));
    }
    return out;
}

weapons::WeaponInput CampaignControls::weapon_input(
    const retroeng::TickInput& tick) const {
    int select = -1;
    for (std::size_t i = 0; i < weapon_keys.size(); ++i) {
        if (tick.was_pressed(weapon_keys[i])) {
            select = static_cast<int>(i);
            break;
        }
    }

    int thrown = -1;
    for (std::size_t i = 0; i < thrown_keys.size(); ++i) {
        if (tick.was_pressed(thrown_keys[i])) {
            thrown = static_cast<int>(i);
            break;
        }
    }

    const int cycle = (tick.was_pressed(next_weapon) ? 1 : 0) -
                      (tick.was_pressed(previous_weapon) ? 1 : 0);
    weapons::WeaponInput input;
    input.fire = tick.is_down(fire) || tick.was_pressed(fire);
    input.throw_item = tick.is_down(throw_item) || tick.was_pressed(throw_item);
    input.run = tick.is_down(run);
    input.group = select;
    input.select_thrown =
        thrown >= 0
            ? weapons::Inventory::throw_keys[static_cast<std::size_t>(thrown)]
            : -1;
    input.cycle = cycle;
    input.cycle_thrown = tick.was_pressed(next_thrown);
    return input;
}

bool CampaignControls::triggers_held(const retroeng::TickInput& tick) const {
    return tick.is_down(fire) || tick.is_down(throw_item);
}

retroeng::TickInput CampaignControls::without_triggers(
    const retroeng::TickInput& tick) const {
    const std::uint64_t triggers = retroeng::TickInput::bit(fire) |
                                   retroeng::TickInput::bit(throw_item);
    retroeng::TickInput out = tick;
    out.down &= ~triggers;
    out.pressed &= ~triggers;
    return out;
}

retroeng::TickInput CampaignControls::with_fire_demo(
    const retroeng::TickInput& tick, int played) const {
    constexpr int fire_from = 20;
    constexpr int fire_to = 80;
    constexpr int throw_at = 30;
    constexpr int pipe_bomb = 14;

    retroeng::TickInput out = tick;
    if (played >= fire_from && played < fire_to) {
        out.down |= retroeng::TickInput::bit(fire);
    }
    if (played == throw_at) {
        out.pressed |= retroeng::TickInput::bit(throw_item);
        for (std::size_t i = 0; i < thrown_keys.size(); ++i) {
            if (weapons::Inventory::throw_keys[i] == pipe_bomb) {
                out.pressed |= retroeng::TickInput::bit(thrown_keys[i]);
            }
        }
    }
    return out;
}

void CampaignControls::tick(GameSession& session,
                            const retroeng::TickInput& tick,
                            const weapons::WeaponInput& weapons_input) const {
    if (session.phase() != SessionPhase::Playing &&
        (tick.was_pressed(confirm) || tick.was_pressed(use))) {
        session.skip_end_screen();
    }

    if (tick.was_pressed(noclip)) {
        player::PlayerController& body = session.player();
        body.noclip = !body.noclip;
        body.velocity = retroeng::Vec3::zero();
        if (session.logger) {
            session.logger(body.noclip ? "Noclip on" : "Noclip off");
        }
    }

    session.tick(tick, player, weapons_input, tick.was_pressed(use));
}

void CampaignControls::tick(GameSession& session,
                            const retroeng::TickInput& tick) const {
    this->tick(session, tick, weapon_input(tick));
}

automap::AutomapKeys CampaignControls::automap_held(
    const std::function<bool(int)>& is_down) const {
    automap::AutomapKeys keys = automap::AutomapKeys::None;
    const std::pair<int, automap::AutomapKeys> moves[] = {
        {automap_moves.turn_left, automap::AutomapKeys::TurnLeft},
        {automap_moves.turn_right, automap::AutomapKeys::TurnRight},
        {automap_moves.tilt_up, automap::AutomapKeys::TiltUp},
        {automap_moves.tilt_down, automap::AutomapKeys::TiltDown},
        {automap_moves.zoom_in, automap::AutomapKeys::ZoomIn},
        {automap_moves.zoom_out, automap::AutomapKeys::ZoomOut},
    };
    for (const auto& [action, key] : moves) {
        if (action >= 0 && is_down(action)) {
            keys |= key;
        }
    }
    return keys;
}

}  // namespace skynet::campaign
