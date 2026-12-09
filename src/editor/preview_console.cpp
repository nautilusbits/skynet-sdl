#include "editor/preview_console.h"

#include <cctype>
#include <string>
#include <unordered_map>
#include <vector>

#include "retroeng/core/world_definition.h"
#include "retroeng/platform/console_input.h"
#include "retroeng/platform/input.h"
#include "retroeng/platform/window.h"
#include "retroeng/render/console_view.h"
#include "assets/missions/mission_file.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/session_commands.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/enemies/robot_ai.h"
#include "gameplay/hud/hud_font.h"
#include "gameplay/hud/ui_metrics.h"

namespace skynet::editor {

namespace {

namespace commands = retroeng::commands;

/// The scrollback's lines (the log's and the commands').
constexpr std::size_t scrollback = 1000;

/// A mission change's answer: the preview plays the open document only.
constexpr const char* other_mission =
    "Not in preview - use Play-test (restart replays this mission)";

/// A log entry's line: "10:59:24.076 INFO [Preview] ..." (its clock first).
bool logged(const std::string& line) {
    constexpr std::size_t clock = 12;
    if (line.size() < clock || line[2] != ':' || line[5] != ':' ||
        line[8] != '.') {
        return false;
    }
    return std::isdigit(static_cast<unsigned char>(line[0])) != 0;
}

/// "MAP.210" for 210.
std::string map_name(int map) {
    std::string digits = std::to_string(map);
    digits.insert(0, digits.size() < 3 ? 3 - digits.size() : 0, '0');
    return "MAP." + digits;
}

}  // namespace

PreviewConsole::PreviewConsole(SessionOf session)
    : session_(std::move(session)),
      output_(scrollback),
      console_(registry_, history_, output_) {
    retroeng::Log::add_sink(&output_, retroeng::LogLevel::Info);
    campaign::SessionCommands::register_commands(registry_, session_);
    add_rules();
    add_routes();
}

PreviewConsole::~PreviewConsole() {
    retroeng::Log::remove_sink(&output_);
}

void PreviewConsole::attach(retroeng::render::Renderer& renderer,
                            const formats::GameData& data) {
    if (view_) {
        return;
    }

    font_ = hud::load_font(data, hud::font_file_name(hud::hud_text));
    if (!font_) {
        return;
    }
    view_ = std::make_unique<retroeng::render::ConsoleView>(renderer, *font_);
    view_->set_banner("Preview console - Esc closes");
}

bool PreviewConsole::frame(retroeng::platform::Input& input,
                           retroeng::platform::Window* window, float seconds) {
    return retroeng::platform::ConsoleInput::update(console_, input, window,
                                                    seconds);
}

void PreviewConsole::draw(int height) {
    if (!view_ || console_.slide() <= 0.0f) {
        return;
    }
    view_->draw(console_, hud::UiMetrics::console_pixel(
                              height, font_->line_height(), 0.0f));
}

void PreviewConsole::shut(retroeng::platform::Window* window) {
    console_.close();
    // Slid shut at once: the next preview starts without it.
    console_.update(1.0e6f);
    if (window != nullptr) {
        window->text_inputs().want(&console_, false);
    }
}

std::string PreviewConsole::last_output() const {
    // "] god" echoes the line typed; its answer is the first line after it
    // that is not a log entry (the log's lines come in between).
    constexpr std::size_t searched = 50;
    const std::vector<std::string> lines = output_.lines(searched);
    for (std::size_t i = lines.size(); i-- > 0;) {
        if (lines[i].rfind(commands::DevConsole::prompt, 0) != 0) {
            continue;
        }
        for (std::size_t j = i + 1; j < lines.size(); ++j) {
            if (!logged(lines[j])) {
                return lines[j];
            }
        }
        return {};
    }
    return {};
}

void PreviewConsole::add_rules() {
    registry_.add(
        "difficulty", "difficulty [low|med|high]",
        [this](const commands::CommandArgs& args) {
            campaign::GameSession& session = session_();
            const char* names[] = {"low", "med", "high"};
            if (!args.is_empty()) {
                session.set_difficulty(enemies::Difficulty::of(args.choice(
                    0, std::unordered_map<std::string,
                                          enemies::DifficultyLevel>{
                           {"low", enemies::DifficultyLevel::Low},
                           {"med", enemies::DifficultyLevel::Medium},
                           {"medium", enemies::DifficultyLevel::Medium},
                           {"high", enemies::DifficultyLevel::High}})));
            }
            const enemies::DifficultyLevel level =
                enemies::Difficulty::level_of(session.difficulty());
            return std::string("difficulty ") +
                   names[static_cast<int>(level)] + " (this preview)";
        },
        "the robots' fire rate and the damage both ways");

    registry_.add(
        "robotai", "robotai [classic|improved]",
        [this](const commands::CommandArgs& args) {
            campaign::GameSession& session = session_();
            if (!args.is_empty()) {
                session.set_robot_ai(args.choice(
                    0, std::unordered_map<std::string, enemies::RobotAi>{
                           {"classic", enemies::RobotAi::Classic},
                           {"improved", enemies::RobotAi::Improved}}));
            }
            return std::string("robotai ") +
                   std::string(enemies::robot_ai_word(session.robot_ai())) +
                   " (this preview)";
        },
        "ROBOT AI: classic (DOS's robots) or improved");
}

void PreviewConsole::add_routes() {
    registry_.add(
        "map", "map <NNN | MAP.NNN>",
        [this](const commands::CommandArgs& args) {
            campaign::GameSession& session = session_();
            if (args.is_empty()) {
                return map_name(session.map_number());
            }

            std::string word = args.word(0);
            if (word.size() > 4 && (word[0] == 'M' || word[0] == 'm')) {
                word = word.substr(4);
            }
            int number = 0;
            if (!commands::CommandArgs::try_int(word, number)) {
                throw commands::CommandUsageException();
            }

            // The open mission's instance of that map: its layer resolves to
            // the document's edits.
            missions::MissionFile* file = session.mission_file();
            const retroeng::WorldInstance* instance =
                file != nullptr ? file->instance_of(number) : nullptr;
            if (instance == nullptr) {
                return map_name(number) +
                       " is not in this mission: not in preview - use "
                       "Play-test";
            }
            if (!session.enter_instance(instance->id, -1)) {
                return map_name(number) + " does not load";
            }
            return map_name(number) + " (" + instance->id + ") as edited";
        },
        "a map of the open mission, as edited");

    registry_.add(
        "mission", "mission <n>",
        [](const commands::CommandArgs&) { return std::string(other_mission); },
        "other missions: Play-test");

    registry_.add(
        "nextlevel", "nextlevel",
        [](const commands::CommandArgs&) { return std::string(other_mission); },
        "other missions: Play-test", {"illbeback", "cbane"});
}

}  // namespace skynet::editor
