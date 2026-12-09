// Port of SkyNet.Game/Net/MotionDetector.cs.

#include "net/motion_detector.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <string>

namespace skynet::net {

namespace {

Vec4 rgb(int r, int g, int b) {
    return Vec4{static_cast<float>(r) / 255.0f,
                static_cast<float>(g) / 255.0f,
                static_cast<float>(b) / 255.0f, 1.0f};
}

std::string upper(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

}  // namespace

const Vec4 MotionDetector::colour = rgb(0x43, 0x8f, 0x43);
const Vec4 MotionDetector::lit = rgb(0x37, 0xe7, 0x37);

std::vector<DetectorMark> MotionDetector::marks(
    const std::vector<const DmAvatar*>& avatars, const Vec3& eye,
    const Mat4& view_projection, float width, float view_height,
    float screen_height) {
    std::vector<DetectorMark> marks;
    for (const DmAvatar* avatar : avatars) {
        if (!avatar->visible()) {
            continue;
        }

        const Vec3 at = avatar->position + Vec3{0.0f, lift, 0.0f};
        const Vec4 clip = view_projection * Vec4{at, 1.0f};
        if (clip.w <= 1e-3f) {
            continue;  // behind the eye
        }

        const float distance = retroeng::distance(eye, at);
        if (distance < near || distance > far) {
            continue;
        }

        const float sx = (clip.x / clip.w * 0.5f + 0.5f) * width;
        const float sy = (0.5f - clip.y / clip.w * 0.5f) * screen_height;
        if (sx < 0.0f || sy < 0.0f || sx > width || sy > view_height) {
            continue;  // DOS clips to the viewport
        }

        marks.push_back(DetectorMark{Vec2{sx, sy}, distance,
                                     upper(avatar->name), !avatar->is_alive});
    }

    return marks;
}

std::string MotionDetector::range(float distance) {
    return std::to_string(static_cast<int>(distance / units_per_metre)) + "M";
}

bool MotionDetector::flashes(const Vec2& at, const Vec2& crosshair,
                             float width, float height, double clock) {
    return (static_cast<long>(clock * 60.0) & 7) < 4 &&
           std::fabs(at.x - crosshair.x) <= flash_half_width * width &&
           std::fabs(at.y - crosshair.y) <= flash_half_height * height;
}

ScannerPlot MotionDetector::scan(const std::vector<const DmAvatar*>& avatars,
                                 const Vec3& eye, float yaw) {
    ScannerPlot plot;
    int target = -1;
    float best_side = std::numeric_limits<float>::max();
    float best_ahead = std::numeric_limits<float>::max();

    for (const DmAvatar* avatar : avatars) {
        if (!shows(*avatar)) {
            continue;
        }

        const Scanner::Plotted p = Scanner::plot(avatar->position, eye, yaw);
        const ScannerPoint at = p.at;
        const float side = p.side;
        const float forward = p.forward;

        // 0x12012c: in front (|x| <= ahead) and not above the screen; the
        // most central, then the nearest.
        const bool front =
            at.y >= Scanner::screen.top() && std::fabs(side) <= forward;
        if (front && (std::fabs(side) < best_side ||
                      (std::fabs(side) == best_side && forward < best_ahead))) {
            best_side = std::fabs(side);
            best_ahead = forward;
            target = Scanner::screen.contains(at.x, at.y)
                         ? static_cast<int>(plot.blips.size())
                         : -1;
            plot.target = upper(avatar->name);
        }

        if (Scanner::screen.contains(at.x, at.y)) {
            plot.blips.push_back(ScannerBlip{at, false});
        }
    }

    if (target >= 0) {
        plot.blips[static_cast<std::size_t>(target)].target = true;
    }

    return plot;
}

bool MotionDetector::holds(const DmAvatar& avatar) {
    return avatar.visible() && avatar.is_alive &&
           (avatar.flags & DmProtocol::flag_scanner) != 0;
}

bool MotionDetector::shows(const DmAvatar& avatar) {
    return avatar.visible() && avatar.is_alive &&
           (avatar.vehicle() != missions::VehicleMode::Foot ||
            (avatar.flags & mover) != 0 ||
            avatar.cls == DmClass::Terminator);
}

std::vector<const DmAvatar*> ScannerBeeps::tick(
    const std::vector<const DmAvatar*>& avatars, float seconds) {
    due_.clear();
    seen_.clear();
    for (const DmAvatar* avatar : avatars) {
        if (!MotionDetector::holds(*avatar)) {
            continue;
        }

        seen_.insert(avatar->id);
        auto found = sweeps_.find(avatar->id);
        if (found == sweeps_.end()) {
            found = sweeps_.emplace(avatar->id, ScannerSweep{}).first;
        }

        if (found->second.tick(seconds)) {
            due_.push_back(avatar);
        }
    }

    // Put away (or gone): the next one starts a sweep.
    for (auto it = sweeps_.begin(); it != sweeps_.end();) {
        if (seen_.count(it->first) == 0) {
            it = sweeps_.erase(it);
        } else {
            ++it;
        }
    }

    return due_;
}

}  // namespace skynet::net
