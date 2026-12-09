#pragma once

// The deathmatch's log and console wording.

#include <string>
#include <string_view>

#include "net/dm_protocol.h"
#include "retroeng/core/math.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::net::dm_text {

/// Formats a float as C#'s "{value:0}".
std::string num0(double value);

/// "1,2,3".
std::string place(const retroeng::Vec3& at);

/// "MAP.605".
std::string map_tag(int map);

/// "@00123" (C#'s "{value:x5}").
std::string hex5(int value);

std::string vehicle_name(missions::VehicleMode mode);

std::string class_name(DmClass cls);

/// Every `what` of `text` becomes `with`.
void replace_all(std::string& text, std::string_view what,
                 const std::string& with);

}  // namespace skynet::net::dm_text
