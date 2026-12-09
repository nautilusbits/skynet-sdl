#pragma once

// The log lines' small texts and times, shared by the app's parts.

#include <chrono>
#include <string>

#include "formats/game_data.h"

namespace skynet::app {

/// `value` as C#'s "0" format: whole, half away from zero.
std::string whole(double value);

/// `value` with `decimals` places.
std::string fixed(double value, int decimals);

/// "MAP.210".
std::string map_name(int number);

/// A game's name as the C# log prints its GameKind.
const char* game_name(formats::GameKind game);

/// The time since `from`.
double seconds_since(std::chrono::steady_clock::time_point from);
double ms_since(std::chrono::steady_clock::time_point from);

}  // namespace skynet::app
