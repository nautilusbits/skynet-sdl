#include "editor/preview_session.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "retroeng/core/log.h"
#include "editor/edit_document.h"
#include "editor/trigger_driver.h"
#include "gameplay/campaign/game_session.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"
#include "gameplay/player/player_controller.h"
#include "world/behaviour/level_behaviour.h"

namespace skynet::editor {

PreviewSession::PreviewSession(formats::GameData& data, EditDocument& doc,
                               const missions::Mission* mission,
                               const std::string& instance, int arrival,
                               CleanBlocks clean_blocks,
                               std::optional<retroeng::Vec3> feet, float yaw,
                               formats::GameData::ByteResolver terrains)
    : owned_data_(formats::GameData::open(data.dir(), data.sky_net_dir())),
      data_(owned_data_ ? owned_data_.get() : &data),
      controls_(campaign::CampaignControls::create()),
      clean_blocks_(std::move(clean_blocks)),
      doc_(&doc) {
    wld_resolver_ = formats::GameData::wld_resolver();
    map_resolver_ = formats::GameData::map_resolver();
    layer_resolver_ = formats::GameData::layer_resolver();

    const formats::GameData::ByteResolver previous_wld = wld_resolver_;
    formats::GameData::set_wld_resolver(
        [previous_wld, terrains = std::move(terrains)](
            int map) -> std::optional<std::vector<std::uint8_t>> {
            if (terrains) {
                if (std::optional<std::vector<std::uint8_t>> bytes =
                        terrains(map)) {
                    return bytes;
                }
            }
            return previous_wld ? previous_wld(map) : std::nullopt;
        });

    const formats::GameData::LayerResolver previous_layer = layer_resolver_;
    formats::GameData::set_layer_resolver(
        [this, previous_layer](int number, const std::string& layer,
                               const formats::MapFile& map) {
            const std::vector<std::string>& layers = doc_->layers();
            if (std::find(layers.begin(), layers.end(), layer) !=
                    layers.end() &&
                doc_->map_number(layer) == number) {
                return doc_->map(layer);
            }
            return previous_layer ? previous_layer(number, layer, map) : map;
        });

    try {
        session_ = std::make_unique<campaign::GameSession>(*data_);
        session_->auto_restart = true;
        session_->missions =
            [this](const missions::Mission&)
            -> std::shared_ptr<missions::MissionFile> {
            const std::shared_ptr<const missions::MissionFile>& file =
                doc_->mission();
            if (!file) {
                return nullptr;
            }
            return std::make_shared<missions::MissionFile>(*file);
        };
        session_->logger = [](const std::string& line) {
            retroeng::Log::info("Preview", line);
        };
        session_->blocks = [this](
                               int map) -> std::shared_ptr<
                                         const baking::MapBlock> {
            (void)map;
            if (clean_blocks_ && session_->instance() != nullptr) {
                return clean_blocks_(*session_->instance());
            }
            return nullptr;
        };

        const std::shared_ptr<const missions::MissionFile>& file =
            doc_->mission();
        const retroeng::WorldInstance* start =
            file ? file->world().instance(instance) : nullptr;
        if (start == nullptr) {
            throw std::invalid_argument("the document has no instance " +
                                        instance);
        }

        if (mission != nullptr) {
            session_->start_mission(*mission);
            const retroeng::WorldInstance* current = session_->instance();
            if (current == nullptr || current->id != instance) {
                (void)session_->enter_instance(instance, arrival);
            }
        } else {
            // An arena: its map entered on its own.
            session_->start_at(missions::MissionFile::layer_map(*start));
        }
    } catch (...) {
        restore();
        throw;
    }

    if (feet) {
        session_->player().spawn(*feet, yaw);
    }
}

PreviewSession::~PreviewSession() { restore(); }

void PreviewSession::tick(const retroeng::TickInput& input) {
    if (!use_next_ || controls_.use < 0) {
        controls_.tick(*session_, input);
        return;
    }

    // A fired doorway: the use key goes down as the player's would.
    use_next_ = false;
    retroeng::TickInput pressed = input;
    pressed.down |= retroeng::TickInput::bit(controls_.use);
    pressed.pressed |= retroeng::TickInput::bit(controls_.use);
    controls_.tick(*session_, pressed);
}

bool PreviewSession::fire(int key) {
    behaviour::LevelBehaviour* level = session_->behaviour();
    if (level == nullptr) {
        return false;
    }

    const LiveFire outcome = TriggerFire::set_off(*level, key);
    if (outcome == LiveFire::Refused) {
        return false;
    }
    if (outcome == LiveFire::Done) {
        return true;
    }

    // A doorway is taken with the feet on it and the use key.
    retroeng::Vec3 feet;
    if (!level->try_position_of(key, feet)) {
        return false;
    }
    player::PlayerController& player = session_->player();
    player.spawn(feet, player.yaw);
    use_next_ = true;
    return true;
}

void PreviewSession::restore() {
    if (disposed_) {
        return;
    }
    disposed_ = true;
    formats::GameData::set_layer_resolver(layer_resolver_);
    formats::GameData::set_wld_resolver(wld_resolver_);
    formats::GameData::set_map_resolver(map_resolver_);
}

}  // namespace skynet::editor
