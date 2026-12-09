#pragma once

#include <cstdint>

namespace skynet::enemies {

/// A robot's serial, never reused while the game runs: a frame drawn on the
/// frame-build thread knows its robots by it, so a robot made after another
/// died (maybe at its address) is never taken for it. 0: none.
enum class RobotId : std::uint64_t {};

/// A new serial (atomic: robots are made on more than one thread).
RobotId next_robot_id();

}  // namespace skynet::enemies
