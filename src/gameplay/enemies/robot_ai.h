#pragma once

// Port of SkyNet.Game/Enemies/RobotAi.cs: ROBOT AI. CLASSIC moves the robots
// exactly as DOS does. IMPROVED keeps DOS's AI states, scripts, attacks,
// weapons and damage and changes only how robots move and when they fire
// (enemy_improved.cpp, docs/game-logic/enemies-ai.md "Improved robot AI").
//
// The setting's words are the console's `robotai` and `--robot-ai`.

#include <cctype>
#include <string>
#include <string_view>

namespace skynet::enemies {

enum class RobotAi {
    /// DOS's robots.
    Classic,
    /// Smarter movement and fire (the settings' default).
    Improved,
};

/// The word of `ai` (lower case).
constexpr std::string_view robot_ai_word(RobotAi ai) {
    return ai == RobotAi::Improved ? "improved" : "classic";
}

/// The value of `word` (case does not matter); false when it names none.
inline bool parse_robot_ai(std::string_view word, RobotAi& into) {
    std::string lower;
    lower.reserve(word.size());
    for (const char c : word) {
        lower.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(c))));
    }
    if (lower == "classic") {
        into = RobotAi::Classic;
        return true;
    }
    if (lower == "improved") {
        into = RobotAi::Improved;
        return true;
    }
    return false;
}

}  // namespace skynet::enemies
