// Port of SkyNet.Game/Campaign/GameSession.cs. See the header for what the
// session is and where it deviates from the C# one. The way between maps is in
// game_session_maps.cpp, the saves in game_session_save.cpp.

#include "gameplay/campaign/game_session.h"

#include <cstring>
#include <stdexcept>
#include <utility>

#include "retroeng/core/prof.h"
#include "core/game_zones.h"
#include "gameplay/weapons/weapon_data.h"
#include "world/behaviour/act_rules.h"

namespace skynet::campaign {

namespace {

using devtools::GameZones;
using retroeng::Prof;

}  // namespace

GameSession::GameSession(formats::GameData& data, audio::SoundBank* sounds)
    : data_(&data),
      report_(logger),
      sounds_(sounds),
      texts_(data),
      world_([this] { return robots_.get(); }),
      player_(world_.player_world()),
      soldier_(player_),
      weapons_(weapons::WeaponTable::load(data), world_.world(), &targets_,
               sounds),
      locations_(data::LocationNames::load()),
      stats_(data.game()),
      table_(missions::MissionTable::playable(data.game())),
      library_(data, missions),
      kit_(soldier_, weapons_.inventory()),
      typing_(data),
      robots_(data, sounds, world_, weapons_, random_, before_change),
      level_targets_(data, targets_),
      pickups_(world_, soldier_, weapons_.inventory(), texts_, sounds, report_),
      hazards_(player_, soldier_, world_, sounds_, random_, cosmetic_),
      scanner_(player_, soldier_, weapons_.inventory(), sounds),
      bridge_({player_, weapons_, maps_, robots_, level_targets_, pickups_,
               sounds_, texts_, report_, typing_, pilot_, end_, deathmatch_hooks,
               deathmatch_, clock_, random_, cosmetic_},
              [this] { fail(false); }),
      maps_(data, progress_, bridge_, random_) {
    wire();
}

void GameSession::wire() {
    if (audio::SoundBank* bank = sounds_.bank()) {
        // The sound bank's muffling (ENHANCED robot sounds); read-only.
        bank->occluded = [this](const retroeng::Vec3& from,
                                const retroeng::Vec3& to) {
            return world_.walled(from, to);
        };
    }

    soldier_.pained = [this] { sounds_.grunt(cosmetic_); };
    // DOS flashes on no hit while the rocket eye flies ([0x30a50] bit
    // 0x400000).
    soldier_.survived = [this] {
        if (!weapons_.rocket_eye()) {
            hit_flash_.start();
        }
    };
    weapons_.player = &soldier_;
    weapons_.damage_to_enemies = difficulty().damage_to_enemy;
    weapons_.damage_to_player = difficulty().damage_to_player;
    weapons_.pieces.random = cosmetic_;

    weapons_.fired = [this](int, bool) { stats_.shot(); };
    weapons_.reported = [this](const weapons::ShotReport& report) {
        count_hit(report);
    };
    robots_.killed = [this] { stats_.kill(); };

    weapons_.moon = &moon_;
    moon_.said = [this](const std::string& text, std::uint8_t colour) {
        if (listener() != nullptr) {
            listener()->status(text, colour);
        }
    };
}

GameSession::~GameSession() {
    // The bank outlives the session: its muffling must not read this world.
    if (audio::SoundBank* bank = sounds_.bank()) {
        bank->occluded = nullptr;
    }
    sounds_.stop_loops();
    robots_.release();
}

void GameSession::set_difficulty(const enemies::Difficulty& difficulty) {
    // A deathmatch has no DIFFICULTY: every shot deals the table's points.
    weapons_.damage_to_enemies =
        deathmatch_ ? 1.0f : difficulty.damage_to_enemy;
    weapons_.damage_to_player =
        deathmatch_ ? 1.0f : difficulty.damage_to_player;
    robots_.set_difficulty(difficulty);
}

void GameSession::set_robot_ai(enemies::RobotAi ai) {
    robots_.set_ai(ai);
    // IMPROVED turned on while a map is in (the setting applied after the
    // level was entered): its walkers' meshes now.
    if (const formats::MapFile* map = map_file()) {
        robots_.bake_nav(*map, map_number());
    }
}

// ---------------------------------------------------------------- missions

void GameSession::set_mission_file(std::shared_ptr<missions::MissionFile> file) {
    route_.set_file(std::move(file));
    briefing_ = library_.briefing(mission_file() != nullptr
                                      ? mission_file()->briefing()
                                      : std::optional<std::string>{});
    progress_ = briefing_ ? behaviour::MissionProgress::from(*briefing_)
                          : behaviour::MissionProgress(0);
}

void GameSession::leave_mission() {
    mission_.reset();
    set_mission_file(nullptr);
    kit_.leave();
    stats_.leave();
    end_.play();
    reset_clock();
    drop_maps();
    route_.leave();
}

void GameSession::drop_maps() {
    robots_.drop();
    maps_.clear();
}

void GameSession::start_mission(const missions::Mission& mission,
                                std::optional<int> map, bool restart) {
    deathmatch_ = false;
    set_difficulty(difficulty());
    mission_ = mission;
    const bool won = phase() == SessionPhase::Complete;
    end_.play();
    reset_clock();
    set_mission_file(library_.file(mission));
    drop_maps();
    route_.set_previous({});

    const int row = table_.index_of(mission);
    if (row == 0 && !restart) {
        stats_.new_game();  // the campaign's first mission (FUN_00134b00)
    }

    briefing_stats_ =
        restart ? StatSheet{std::nullopt, stats_.career_at_start()}
                : stats_.sheet();
    stats_.begin(row, restart);
    const MissionKit::After after = restart ? MissionKit::After::restart
                                    : won   ? MissionKit::After::win
                                            : MissionKit::After::start;
    kit_.begin(after, data_->game(), row, ride_);

    retroeng::WorldInstance start;
    int marker_set = -1;
    if (map) {
        start = route_.instance_for(*map);
    } else {
        const retroeng::WorldDefinition& world = mission_file()->world();
        const retroeng::WorldInstance* instance =
            world.instance(world.start().instance);
        if (instance == nullptr) {
            throw std::logic_error("the mission's start instance is missing");
        }
        start = *instance;
        marker_set = world.start().arrival;
    }

    report_.log("mission " + std::to_string(mission.number) + ": " +
                MissionRoute::describe(start) + ", " +
                std::to_string(progress_.total()) + " objectives" +
                (restart ? " (restart)" : ""));
    if (listener() != nullptr) {
        listener()->mission_started(mission, briefing_.get(), restart);
    }
    enter(start, marker_set, std::nullopt);
}

void GameSession::fail(bool died) {
    if (!end_.fail(clock_)) {
        return;
    }

    if (died && sounds() != nullptr) {
        sounds()->play_2d(MissionEnd::death_sound);
    }

    // DOS prints no status line here: FAILED.IMG says it (banner_image()).
    report_.log(died ? "the soldier is dead: MISSION FAILED"
                     : "MISSION FAILED");
    if (mission_ && listener() != nullptr) {
        listener()->mission_failed(*mission_, died);
    }
}

void GameSession::start_at(int map) {
    deathmatch_ = false;
    if (const std::optional<missions::Mission> mission = table_.for_map(map)) {
        start_mission(*mission, mission->start_map == map
                                    ? std::optional<int>()
                                    : std::optional<int>(map));
        return;
    }

    // Not in the data: the game goes on.
    if (!data_->load_map(map)) {
        report_.log(MissionRoute::map_text(map) + " is not in the data");
        return;
    }

    leave_mission();
    if (!soldier_.alive()) {
        soldier_.reset();
    }
    enter_map(map, -1);
}

bool GameSession::start_deathmatch(int map) {
    deathmatch_ = true;
    set_difficulty(difficulty());
    leave_mission();
    soldier_.reset();
    return enter_map(map, -1);
}

void GameSession::end_deathmatch() {
    deathmatch_ = false;
    set_difficulty(difficulty());
}

void GameSession::restart_mission() {
    if (mission_) {
        start_mission(*mission_, std::nullopt, true);
    } else if (map_number() != 0) {
        // A loose map (no mission): entered afresh with full health.
        end_.play();
        soldier_.reset();
        drop_maps();
        enter(instance() != nullptr ? *instance()
                                    : route_.instance_for(map_number()),
              -1, std::nullopt);
    }
}

// ---------------------------------------------------------------- the tick

bool GameSession::steering() const {
    return end_.playing() && !riding() && (!deathmatch_ || soldier_.alive());
}

bool GameSession::detector_active() const {
    return !deathmatch_ && end_.playing() && !riding() && scanner_.in_hand();
}

void GameSession::reset_clock() {
    clock_ = 0.0f;
    typing_.reset();
    sounds_.reset_clock();
}

void GameSession::tick(const retroeng::TickInput& input,
                       const player::PlayerActions& actions,
                       const weapons::WeaponInput& weapons_input, bool use) {
    const auto zone = Prof::zone(GameZones::session);
    clock_ += dt;
    // The last frame drew the flash's row: the next one (a hit in this tick
    // starts it).
    hit_flash_.tick(dt);
    const bool playing = end_.playing();
    const bool keys = steering();
    const retroeng::Vec3 moved_from = player_.position;

    hazards_.water(maps_.current(), play(), clock_, dt);
    hazards_.radiation(map_file(), play(), clock_, dt);
    hazards_.heartbeat(play(), clock_);
    hazards_.free_from_robots();
    {
        const auto player_zone = Prof::zone(GameZones::player);
        player_.step(keys ? input : retroeng::TickInput{}, dt, actions);
        hazards_.robot_contact(clock_, dt, robots_.ai());
        hazards_.object_contact(map_file(), clock_, dt);
        sounds_.walk(player_, dt);
        if (moved) {
            moved(moved_from);
        }
        if (deathmatch_hooks.block) {
            player_.position =
                deathmatch_hooks.block(moved_from, player_.position);
        }
    }

    {
        const auto weapons_zone = Prof::zone(GameZones::weapons);
        weapons_.tick(keys ? weapons_input : weapons::WeaponInput{},
                      weapons::Shooter{player_.eye_position() +
                                           retroeng::Vec3{0.0f, player_.bob(),
                                                          0.0f},
                                       player_.yaw, player_.pitch,
                                       player_.velocity},
                      dt);
    }
    scanner_tick();

    moon_.tick(dt);

    if (enemies::Robots* robots = this->robots()) {
        const auto robots_zone = Prof::zone(GameZones::robots);
        robots->set_player_eye(player_.eye);
        robots->tick(dt, playing ? std::optional<retroeng::Vec3>(
                                       player_.position)
                                 : std::nullopt);
    }

    hazards_.fall();
    tick_level(playing, use);

    if (playing && !soldier_.alive() && !deathmatch_) {
        fail(true);
    }

    if (bridge_.exit_pending() && playing) {
        const auto exit_zone = Prof::zone(GameZones::exit);
        take_exit(*bridge_.take_exit());
    } else if (playing && riding()) {
        tick_torpedo();
    }

    time_the_end();
}

void GameSession::tick_level(bool playing, bool use) {
    MapState* state = maps_.current();
    if (state == nullptr) {
        return;
    }

    use = use && playing;
    if (use && deathmatch_ && deathmatch_hooks.use && deathmatch_hooks.use()) {
        use = false;
    }

    const int aimed_owner = use ? aimed() : -1;
    behaviour::PlayerProbe probe;
    probe.feet = player_.position;
    probe.eye = player_.eye_position();
    probe.floor_owner = player_.on_floor() ? player_.floor_owner() : -1;
    probe.use_pressed = use;
    probe.aimed_owner = aimed_owner;
    retroeng::Vec3 carry;
    {
        const auto zone = Prof::zone(GameZones::behaviour);
        carry = state->behaviour->tick(dt, probe);
    }
    if (carry != retroeng::Vec3::zero()) {
        player_.position += carry;
    }

    if (playing) {
        const auto zone = Prof::zone(GameZones::pickups);
        // The server owns a deathmatch's items: DOS's rule holds there.
        pickups_.take(player_.eye_position(), *state,
                      deathmatch_ ? FullPickups::Take : full_pickups);
    }
}

void GameSession::tick_torpedo() {
    bool sound = false;
    const bool arrived = torpedo_->step(
        dt, player_.position, player_.eye_position(), player_.yaw, sound);
    if (sound && sounds() != nullptr) {
        sounds()->play_2d(missions::TorpedoRide::sound);
    }
    if (!arrived) {
        return;
    }

    const missions::MissionTorpedo* torpedo =
        mission_file() != nullptr && mission_file()->torpedo()
            ? &*mission_file()->torpedo()
            : nullptr;
    const retroeng::WorldInstance* to =
        torpedo != nullptr ? mission_file()->world().instance(torpedo->to)
                           : nullptr;
    if (to != nullptr) {
        report_.log("the torpedo ride ends: " + MissionRoute::describe(*to));
        enter(*to, torpedo->arrival, std::nullopt);
    } else {
        report_.log("the torpedo ride ends: " +
                    MissionRoute::map_text(missions::TorpedoRide::to_map));
        enter_map(missions::TorpedoRide::to_map, missions::TorpedoRide::to_set);
    }
}

void GameSession::tick_server() {
    clock_ += dt;
    MapState* state = maps_.current();
    if (state == nullptr) {
        return;
    }

    if (state->water) {
        state->water->tick(dt);
    }
    const retroeng::Vec3 nowhere{0.0f, -1e7f, 0.0f};
    behaviour::PlayerProbe probe;
    probe.feet = nowhere;
    probe.eye = nowhere;
    (void)state->behaviour->tick(dt, probe);
}

void GameSession::scanner_tick() {
    if (!detector_active()) {
        scanner_.put_away();
        return;
    }
    scanner_.sweep(dt);
}

int GameSession::aimed() {
    const retroeng::Vec3 direction =
        player::PlayerController::direction(player_.yaw, player_.pitch);
    retroeng::physics::Hit hit;
    return world().raycast(player_.eye_position(), direction,
                           behaviour::ActRules::use_ray, hit)
               ? hit.owner
               : -1;
}

void GameSession::count_hit(const weapons::ShotReport& report) {
    if (report.weapon >= 0 &&
        (std::strcmp(report.what, "hit") == 0 ||
         std::strcmp(report.what, "melee") == 0) &&
        report.target != nullptr && report.target != weapons_.player) {
        stats_.hit();
    }
}

// ---------------------------------------------------------------- the end

bool GameSession::complete_mission() {
    if (!end_.playing() || maps_.current() == nullptr) {
        return false;
    }

    end_.complete(clock_);
    return true;
}

void GameSession::skip_end_screen() {
    if (end_.skip(clock_)) {
        time_the_end();
    }
}

void GameSession::time_the_end() {
    const MissionEnd::Step step =
        end_.step(clock_, typing_.done(clock_) ? MissionEnd::Typing::done
                                               : MissionEnd::Typing::under_way);
    if (step == MissionEnd::Step::none) {
        return;
    }

    if (step == MissionEnd::Step::completed) {
        // DOS prints no status line here: WELLDONE.IMG says it.
        report_.log("MISSION COMPLETE");
        if (mission_ && listener() != nullptr) {
            listener()->mission_complete(*mission_);
        }
        return;
    }

    if (phase() == SessionPhase::Complete) {
        after_complete();
    } else if (phase() == SessionPhase::Failed && auto_restart) {
        restart_mission();
    } else if (phase() == SessionPhase::Failed) {
        report_.log("RESTART MISSION?");
        if (listener() != nullptr) {
            listener()->restart_offered(mission_ ? &*mission_ : nullptr);
        }
    }
}

void GameSession::after_complete() {
    std::optional<missions::Mission> after;
    if (mission_) {
        if (mission_file() != nullptr) {
            if (const std::optional<int> next = mission_file()->next()) {
                after = table_.by_number(*next);
            }
        } else {
            after = table_.after(*mission_);
        }
    }

    if (after) {
        start_mission(*after);
        return;
    }

    end_.end_campaign();
    report_.log("the campaign is over");
    if (listener() != nullptr) {
        listener()->campaign_complete();
    }
}

// ---------------------------------------------------------------- accessors

const std::map<int, SessionLoop>& GameSession::loops() const {
    static const std::map<int, SessionLoop> none;
    return maps_.current() != nullptr ? maps_.current()->loops : none;
}

const std::set<int>& GameSession::taken_pickups() const {
    static const std::set<int> none;
    return maps_.current() != nullptr ? maps_.current()->taken : none;
}

const std::vector<DroppedSprite>& GameSession::drops() const {
    static const std::vector<DroppedSprite> none;
    return maps_.current() != nullptr ? maps_.current()->drops : none;
}

const std::set<int>& GameSession::dead() const {
    static const std::set<int> none;
    return maps_.current() != nullptr ? maps_.current()->dead : none;
}

}  // namespace skynet::campaign
