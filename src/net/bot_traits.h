#pragma once

// Port of SkyNet.Game/Net/BotTraits.cs: a deathmatch bot's character (Quake
// III's bot characteristics, ideas only): each 0..1, 0.5 the average. Skill
// (DmSettings::bot_skill 0-2) sets the base numbers (BotSkill::levels); the
// traits bend them per bot name.
//
//   accuracy      spread of each shot          caution       retreat earlier, value health more
//   reaction      delay before the first shot  vehicle_like  how much a free jeep/HK is worth
//   aim_skill     error settles fast, leads    item_focus    how much items are worth
//   aggression    chases longer, fights closer strafe        how hard it strafes in a fight
//   camp          waits at a reached goal      jump          hops while strafing

#include <string_view>

namespace skynet::net {

struct BotTraits {
    float accuracy = 0.5f;
    float reaction = 0.5f;
    float aim_skill = 0.5f;
    float aggression = 0.5f;
    float caution = 0.5f;
    float vehicle_like = 0.5f;
    float item_focus = 0.5f;
    float strafe = 0.5f;
    float camp = 0.5f;
    float jump = 0.5f;

    bool operator==(const BotTraits& o) const {
        return accuracy == o.accuracy && reaction == o.reaction &&
               aim_skill == o.aim_skill && aggression == o.aggression &&
               caution == o.caution && vehicle_like == o.vehicle_like &&
               item_focus == o.item_focus && strafe == o.strafe &&
               camp == o.camp && jump == o.jump;
    }
    bool operator!=(const BotTraits& o) const { return !(*this == o); }

    /// Every trait average: the bot plays its skill's base numbers.
    static BotTraits average() { return BotTraits{}; }

    /// The traits of the bot called `name` (a numbered duplicate, "T-800-13",
    /// is the T-800); average() for a name not in the table.
    static BotTraits for_name(std::string_view name);

    /// From `low` at trait 0 to `high` at trait 1.
    static float lerp(float low, float high, float trait);
};

}  // namespace skynet::net
