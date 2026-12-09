#pragma once

// --camera-path: a fly-through for videos. A text file of keys, one a line,
// `seconds x y z yaw pitch` (the eye as --pos, the view as --yaw/--pitch,
// degrees; '#' starts a comment). The camera glides through them on a
// Catmull-Rom spline, held at the first key before it and the last after.
//
//   # t   x      y     z      yaw  pitch
//   0     1000   300   -2000  0    -5
//   4     1400   320   -2600  30   -10
//   8     1900   300   -2900  75   0

#include <string>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::app {

/// One point of the path: the eye and the view (degrees).
struct CameraPose {
    retroeng::Vec3 eye{};
    float yaw = 0.0f;
    float pitch = 0.0f;
};

class CameraPath {
public:
    struct Key {
        float seconds = 0.0f;
        CameraPose pose;
    };

    /// The keys in `text`, sorted by time. Throws std::invalid_argument on a
    /// line that does not parse or a text without keys.
    static CameraPath parse(const std::string& text);

    /// parse() of the file at `path`; std::runtime_error when it is missing.
    static CameraPath load(const std::string& path);

    /// The pose `seconds` into the path.
    CameraPose at(float seconds) const;

    const std::vector<Key>& keys() const { return keys_; }

private:
    std::vector<Key> keys_;
};

}  // namespace skynet::app
