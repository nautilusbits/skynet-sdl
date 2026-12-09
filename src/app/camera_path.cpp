#include "app/camera_path.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace skynet::app {

namespace {

using retroeng::Vec3;

/// The values on a key's line.
constexpr int key_fields = 6;

/// Catmull-Rom through p1..p2 at `t` (0..1), p0 and p3 its neighbours.
float spline(float p0, float p1, float p2, float p3, float t) {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * (2.0f * p1 + (p2 - p0) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (3.0f * p1 - p0 - 3.0f * p2 + p3) * t3);
}

/// The key's values as one list: x y z yaw pitch.
std::array<float, 5> values(const CameraPose& p) {
    return {p.eye.x, p.eye.y, p.eye.z, p.yaw, p.pitch};
}

}  // namespace

CameraPath CameraPath::parse(const std::string& text) {
    CameraPath path;
    std::istringstream lines(text);
    std::string line;
    int number = 0;
    while (std::getline(lines, line)) {
        ++number;
        const std::size_t hash = line.find('#');
        if (hash != std::string::npos) {
            line.erase(hash);
        }
        std::istringstream fields(line);
        float v[key_fields];
        int read = 0;
        while (read < key_fields && fields >> v[read]) {
            ++read;
        }

        // A blank or comment line.
        if (read == 0 && fields.eof()) {
            continue;
        }
        std::string extra;
        if (read != key_fields || (fields >> extra)) {
            throw std::invalid_argument(
                "camera path line " + std::to_string(number) +
                ": wants seconds x y z yaw pitch");
        }
        path.keys_.push_back(Key{v[0], CameraPose{Vec3{v[1], v[2], v[3]},
                                                  v[4], v[5]}});
    }
    if (path.keys_.empty()) {
        throw std::invalid_argument("camera path has no keys");
    }
    std::stable_sort(path.keys_.begin(), path.keys_.end(),
                     [](const Key& a, const Key& b) {
                         return a.seconds < b.seconds;
                     });
    return path;
}

CameraPath CameraPath::load(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("camera path " + path + " does not open");
    }
    std::ostringstream text;
    text << file.rdbuf();
    return parse(text.str());
}

CameraPose CameraPath::at(float seconds) const {
    // Held at the ends.
    if (seconds <= keys_.front().seconds) {
        return keys_.front().pose;
    }
    if (seconds >= keys_.back().seconds) {
        return keys_.back().pose;
    }

    // The span holding `seconds`: keys i and i + 1, their neighbours clamped.
    std::size_t i = 0;
    while (keys_[i + 1].seconds <= seconds) {
        ++i;
    }
    const std::size_t last = keys_.size() - 1;
    const Key& k0 = keys_[i == 0 ? 0 : i - 1];
    const Key& k1 = keys_[i];
    const Key& k2 = keys_[i + 1];
    const Key& k3 = keys_[std::min(i + 2, last)];
    const float t = (seconds - k1.seconds) / (k2.seconds - k1.seconds);

    const std::array<float, 5> a = values(k0.pose);
    const std::array<float, 5> b = values(k1.pose);
    const std::array<float, 5> c = values(k2.pose);
    const std::array<float, 5> d = values(k3.pose);
    std::array<float, 5> out{};
    for (std::size_t n = 0; n < out.size(); ++n) {
        out[n] = spline(a[n], b[n], c[n], d[n], t);
    }
    return CameraPose{Vec3{out[0], out[1], out[2]}, out[3], out[4]};
}

}  // namespace skynet::app
