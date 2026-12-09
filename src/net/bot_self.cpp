#include "net/bot_self.h"

#include <algorithm>
#include <cstdint>

namespace skynet::net {

namespace {

/// Something over the head this near: indoors, no ride.
constexpr float indoors_above = 600.0f;

}  // namespace

const std::array<BotSkill, 3> BotSkill::levels{{
    {9.0f, 0.9f, 1.2f},
    {4.5f, 0.45f, 0.7f},
    {1.8f, 0.15f, 0.35f},
}};

int BotDice::below(int max) {
    if (max <= 0) {
        return 0;
    }
    return static_cast<int>(rng_() % static_cast<std::uint32_t>(max));
}

double BotDice::unit() {
    return static_cast<double>(rng_()) / 4294967296.0;
}

float BotDice::range(float a, float b) {
    return a + static_cast<float>(unit()) * (b - a);
}

BotSelf::BotSelf(int id, int skill, retroeng::physics::CollisionWorld& world,
                 const weapons::WeaponTable& table, std::mt19937& rng,
                 const BotTraits& traits)
    : body(world),
      id(id),
      skill(std::clamp(skill, 0,
                       static_cast<int>(BotSkill::levels.size()) - 1)),
      world(world),
      table(table),
      traits(traits),
      dice(rng) {}

bool BotSelf::can_see(const Vec3& from, const Vec3& to) const {
    const Vec3 d = to - from;
    const float len = d.length();
    retroeng::physics::Hit hit;
    return len < 1.0f || !world.raycast(from, d, len - 1.0f, hit);
}

bool BotSelf::roofed(const Vec3& at) const {
    retroeng::physics::Hit hit;
    return world.raycast(at, Vec3::unit_y(), indoors_above, hit);
}

}  // namespace skynet::net
