#include "app/app_format.h"

#include <cmath>
#include <cstdio>

namespace skynet::app {

std::string whole(double value) {
    return std::to_string(static_cast<long long>(std::llround(value)));
}

std::string fixed(double value, int decimals) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.*f", decimals, value);
    return text;
}

std::string map_name(int number) {
    char name[16];
    std::snprintf(name, sizeof(name), "MAP.%03d", number);
    return name;
}

const char* game_name(formats::GameKind game) {
    switch (game) {
        case formats::GameKind::SkyNet:
            return "SkyNet";
        case formats::GameKind::FutureShock:
            return "FutureShock";
        case formats::GameKind::None:
        default:
            return "None";
    }
}

double seconds_since(std::chrono::steady_clock::time_point from) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - from)
        .count();
}

double ms_since(std::chrono::steady_clock::time_point from) {
    return std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now() - from)
        .count();
}

}  // namespace skynet::app
