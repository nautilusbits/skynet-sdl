#pragma once

// The shipped hand-placed lights and lamp rules of the enhanced look
// (assets/lights/<name>.json: "skynet", "futureshock"; C#'s lights/<game>.json
// resources read by EmissiveLamps and LampSpots), compiled into the binary by
// cmake/embed_lights.cmake.

#include <string_view>

namespace skynet::data {

/// The text of a shipped light file by name without its extension; empty when
/// it is not embedded.
std::string_view embedded_light_text(std::string_view name);

}  // namespace skynet::data
