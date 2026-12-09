// Port of the screen-stack half of SkyNet.Game/Menu/MenuSystem.cs. The
// system's open*() calls to the concrete screens live in
// menu_system_open.cpp, which includes them.

#include "ui/menu/menu_system.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

#include "ui/menu/menu_painter.h"

namespace skynet::menu {

namespace {

int first_enabled(const std::vector<MenuItem>& items) {
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        if (items[static_cast<std::size_t>(i)].enabled) {
            return i;
        }
    }
    return -1;
}

}  // namespace

bool MenuScreen::over_game() const { return menu().in_game(); }

void MenuScreen::back() { menu().pop(); }

void MenuScreen::move(const retroeng::Vec2& dir) {
    const MenuItem* from = highlighted();
    if (from == nullptr) {
        highlight = first_enabled(items_);
        return;
    }

    int best = -1;
    float best_score = std::numeric_limits<float>::max();
    int far = -1;
    float far_score = std::numeric_limits<float>::lowest();
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (i == highlight || !items_[static_cast<std::size_t>(i)].enabled) {
            continue;
        }

        const retroeng::Vec2 c =
            items_[static_cast<std::size_t>(i)].centre();
        const float dx = c.x - from->centre().x;
        const float dy = c.y - from->centre().y;
        const float along = dx * dir.x + dy * dir.y;
        const float across = std::fabs(dir.x != 0.0f ? dy : dx);
        if (along > 0.5f) {
            const float score = along + across * 2.0f;
            if (score < best_score) {
                best = i;
                best_score = score;
            }
        } else if (along < -0.5f) {
            const float score = -along - across * 2.0f;
            if (score > far_score) {
                far = i;
                far_score = score;
            }
        }
    }

    if (best >= 0) {
        highlight = best;
    } else if (far >= 0) {
        highlight = far;
    }
}

void MenuScreen::update(const MenuInput& input, const MenuFrame& frame) {
    if (input.pointer) {
        pointer_at_ = frame_in(frame).to_dos(*input.pointer);
    } else {
        pointer_at_.reset();
    }

    if (intercept(input)) {
        return;
    }

    if (input.pointer) {
        const retroeng::Vec2 dos = frame_in(frame).to_dos(*input.pointer);
        int hit = -1;
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            const MenuItem& item = items_[static_cast<std::size_t>(i)];
            if (item.enabled && item.contains(dos)) {
                hit = i;
                break;
            }
        }

        if (hit >= 0) {
            highlight = hit;
            if (input.click) {
                MenuItem& item = items_[static_cast<std::size_t>(hit)];
                if (item.click_at) {
                    const float fraction = std::clamp(
                        (dos.x - static_cast<float>(item.rect.x)) /
                            static_cast<float>(std::max(1, item.rect.width)),
                        0.0f, 1.0f);
                    item.click_at(fraction);
                    menu().clicked();
                } else {
                    menu().clicked();
                    if (item.activate) {
                        item.activate();
                    }
                }
                return;
            }
        }
    }

    if (input.back) {
        back();
        return;
    }

    if (input.accept) {
        if (MenuItem* item = highlighted(); item != nullptr && item->enabled) {
            menu().clicked();
            if (item->activate) {
                item->activate();
            }
            return;
        }
    }

    retroeng::Vec2 dir{0.0f, 0.0f};
    if (input.left) {
        dir = retroeng::Vec2{-1.0f, 0.0f};
    } else if (input.right) {
        dir = retroeng::Vec2{1.0f, 0.0f};
    } else if (input.up) {
        dir = retroeng::Vec2{0.0f, -1.0f};
    } else if (input.down) {
        dir = retroeng::Vec2{0.0f, 1.0f};
    }
    if (dir.x == 0.0f && dir.y == 0.0f) {
        return;
    }

    if (dir.y == 0.0f) {
        if (MenuItem* item = highlighted();
            item != nullptr && item->enabled && item->adjust) {
            item->adjust(static_cast<int>(dir.x));
            return;
        }
    }

    move(dir);
}

MenuSystem::MenuSystem(MenuActions& actions, settings::MenuSettings& settings,
                       MenuContext context,
                       std::optional<std::string> settings_path)
    : actions_(actions),
      settings_(settings),
      context_(std::move(context)),
      settings_path_(std::move(settings_path)),
      look_(settings.look) {}

void MenuSystem::close() {
    close_all();
    toast_.reset();
}

void MenuSystem::push(MenuScreen* screen) {
    screen->attach(this);
    stack_.emplace_back(screen);
    screen->opened();
    if (screen->highlight >= static_cast<int>(screen->items().size()) ||
        (screen->highlight >= 0 &&
         !screen->items()[static_cast<std::size_t>(screen->highlight)]
              .enabled)) {
        screen->highlight = first_enabled(screen->items());
    }
}

void MenuSystem::pop() {
    if (stack_.empty()) {
        return;
    }

    MenuScreen* const top = stack_.back().get();
    retired_.push_back(std::move(stack_.back()));
    stack_.pop_back();
    top->closed();
    if (!stack_.empty()) {
        stack_.back()->opened();
    } else if (in_game_) {
        actions_.resume();
    }

    if (!updating_) {
        retired_.clear();
    }
}

void MenuSystem::replace(MenuScreen* screen) {
    close_all();
    push(screen);
}

void MenuSystem::close_all() {
    std::vector<std::unique_ptr<MenuScreen>> gone = std::move(stack_);
    stack_.clear();
    for (std::size_t i = gone.size(); i > 0; --i) {
        gone[i - 1]->closed();
    }

    for (std::unique_ptr<MenuScreen>& screen : gone) {
        retired_.push_back(std::move(screen));
    }

    if (!updating_) {
        retired_.clear();
    }
}

void MenuSystem::update(const MenuInput& input, const MenuFrame& frame,
                        float seconds) {
    if (toast_) {
        toast_left_ -= seconds;
        if (toast_left_ <= 0.0f) {
            toast_.reset();
        }
    }

    if (MenuScreen* top = current()) {
        // Cleared even when a screen throws, so later pops free at once.
        struct Updating {
            bool& flag;
            ~Updating() { flag = false; }
        } scope{updating_};
        updating_ = true;
        top->tick(seconds);
        top->update(input, frame);
    }

    retired_.clear();
}

void MenuSystem::draw(MenuPainter& painter) {
    if (stack_.empty()) {
        return;
    }

    // A dialog draws over the full screen it came from; a dialog it opened
    // from another dialog (DETAIL from OPTIONS) hides that one, as the Godot
    // port shows one panel at a time.
    int from = -1;
    for (int i = static_cast<int>(stack_.size()) - 1; i >= 0; --i) {
        if (!is_dialog(*stack_[static_cast<std::size_t>(i)])) {
            from = i;
            break;
        }
    }
    from = std::max(0, std::min(from,
                                static_cast<int>(stack_.size()) - 1));
    const int top = static_cast<int>(stack_.size()) - 1;
    std::vector<int> shown{from};
    if (top - 1 > from &&
        stack_[static_cast<std::size_t>(top)]->shows_below()) {
        shown.push_back(top - 1);
    }
    if (top > from) {
        shown.push_back(top);
    }

    for (int i : shown) {
        MenuScreen& screen = *stack_[static_cast<std::size_t>(i)];
        painter.use(screen.frame_in(painter.screen()));
        screen.draw(painter);
    }

    painter.use(std::nullopt);

    if (toast_) {
        painter.toast(*toast_);
    }
}

void MenuSystem::show_toast(std::string text, float seconds) {
    toast_ = std::move(text);
    toast_left_ = seconds;
}

void MenuSystem::try_settings() { actions_.settings_changed(settings_); }

void MenuSystem::clicked() { actions_.sound("BUTTON1.RAW"); }

void MenuSystem::changed() {
    if (settings_path_) {
        last_save_ = settings::SettingsStore::save(settings_, *settings_path_);
    }

    actions_.settings_changed(settings_);
    // DISPLAY's LOOK turned to ENHANCED: the hi-res notice, when due.
    const bool turned_enhanced =
        settings_.look == Look::Enhanced &&
        look_ != Look::Enhanced;
    look_ = settings_.look;
    if (turned_enhanced) {
        offer_hires_notice();
    }
}

void MenuSystem::start_game(formats::GameKind game, int mission,
                            const campaign::Pilot& pilot) {
    close();
    actions_.start_game(game, mission, pilot);
}

void MenuSystem::resume() {
    close();
    actions_.resume();
}

void MenuSystem::begin_mission() {
    close();
    actions_.begin_mission();
}

void MenuSystem::restart_mission() {
    close();
    actions_.restart_mission();
}

void MenuSystem::quit_to_title() {
    close();
    actions_.quit_to_title();
}

}  // namespace skynet::menu
