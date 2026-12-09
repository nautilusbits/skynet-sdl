#include "editor/editor_session.h"

#include <algorithm>
#include <exception>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "assets/mods/mod_content.h"
#include "assets/missions/mission_table.h"
#include "editor/outliner_states.h"
#include "storage/user_folder.h"
#include "world/baking/block_store.h"
#include "world/behaviour/behaviour_model.h"
#include "world/missions/mission_generator.h"

namespace skynet::editor {

EditorSession::EditorSession(formats::GameData& data,
                             std::unique_ptr<baking::BlockStore> blocks)
    : data_(&data), blocks_(std::move(blocks)), other_data_(other_data(data)) {}

EditorSession::~EditorSession() = default;

std::unique_ptr<baking::BlockStore> EditorSession::open_blocks(
    const std::string& mods_dir, formats::GameData& data) {
    auto store = std::make_unique<baking::BlockStore>(
        mods_dir, storage::cache_folder(), data);
    try {
        const std::vector<int> stale = store->stale();
        if (!stale.empty()) {
            retroeng::Log::info("Bake", std::to_string(stale.size()) +
                                            " map blocks to bake into " +
                                            store->folder());
            store->bake(stale, [](int done, int total) {
                retroeng::Log::info(
                    "Bake", std::to_string(done) + "/" + std::to_string(total));
            });
        }

        const std::vector<missions::Mission> missions = store->stale_missions();
        if (!missions.empty()) {
            store->bake_missions(missions);
        }
    } catch (const std::exception& e) {
        retroeng::Log::warn(
            "Bake", std::string("The map blocks cannot be written (") +
                        e.what() + "): maps are built from the raw files");
    }

    store->mount();
    return store;
}

// ---- the data set -----------------------------------------------------------

std::unique_ptr<formats::GameData> EditorSession::other_data(
    formats::GameData& data) {
    std::optional<std::string> dir;
    if (data.game() == formats::GameKind::FutureShock) {
        dir = data.sky_net_dir();
    } else {
        dir = formats::GameDataLocator::other_game_dir(data.dir());
    }
    if (!dir) {
        return nullptr;
    }
    std::unique_ptr<formats::GameData> other =
        formats::GameData::open(*dir, data.sky_net_dir());
    if (other && other->game() != data.game()) {
        return other;
    }
    return nullptr;
}

formats::GameData* EditorSession::data_of(formats::GameKind game) {
    if (data_ && data_->game() == game) {
        return data_;
    }
    return can_switch(game) ? other_data_.get() : nullptr;
}

bool EditorSession::can_switch(formats::GameKind game) const {
    return other_data_ != nullptr && other_data_->game() == game;
}

void EditorSession::switch_data(const std::string& mods_dir) {
    // The data set switched to, and the one switched from (reopened when the
    // app owns it, since its GameData stays the app's).
    const std::string old_dir = data_->dir();
    const std::optional<std::string> old_sky_net = data_->sky_net_dir();
    std::unique_ptr<formats::GameData> next = std::move(other_data_);
    std::unique_ptr<formats::GameData> previous = std::move(active_owned_);

    blocks_.reset();
    active_owned_ = std::move(next);
    data_ = active_owned_.get();
    if (!previous) {
        previous = formats::GameData::open(old_dir, old_sky_net);
    }
    other_data_ = std::move(previous);
    blocks_ = open_blocks(mods_dir, *data_);
    transfrm_.reset();
}

const formats::TransfrmPrs& EditorSession::transfrm() {
    if (!transfrm_) {
        transfrm_ = behaviour::BehaviourModel::load_transfrm(*data_);
    }
    return *transfrm_;
}

// ---- what is open -----------------------------------------------------------

OpenTarget EditorSession::current() const {
    if (arena_open_) {
        return OpenTarget{formats::GameKind::SkyNet, current_open_.number,
                          true};
    }
    return current_open_;
}

std::shared_ptr<missions::MissionFile> EditorSession::load_mission(int number) {
    const missions::MissionTable table =
        missions::MissionTable::playable(data_->game());
    const std::optional<missions::Mission> mission = table.by_number(number);
    if (!mission) {
        retroeng::Log::error(
            "Edit", "No mission " + std::to_string(number) + " in " +
                        missions::MissionFile::game_name(data_->game()) +
                        "'s mission table or the mods");
        return nullptr;
    }

    if (blocks_) {
        std::optional<missions::MissionFile> from_store =
            blocks_->load_mission(number);
        if (from_store) {
            return std::make_shared<missions::MissionFile>(
                std::move(*from_store));
        }
    }
    return std::make_shared<missions::MissionFile>(
        missions::MissionGenerator::build(*data_, *mission));
}

void EditorSession::open(std::shared_ptr<missions::MissionFile> file) {
    arena_open_ = false;
    current_open_ = OpenTarget{data_->game(), file->number(), false};
    doc_ = EditDocument::load(*data_, file, mods::ModContent::files().get());
    world_ = make_world(file);
    document_opened();
}

std::shared_ptr<missions::MissionFile> EditorSession::open_arena(int map) {
    const std::string id = missions::MissionFile::default_id(map);
    const std::string name = missions::MissionFile::map_name(map);
    std::vector<retroeng::WorldInstance> instances;
    retroeng::WorldInstance placed;
    placed.id = id;
    placed.block = name;
    placed.layer = name;
    instances.push_back(std::move(placed));
    auto file =
        std::make_shared<missions::MissionFile>(missions::MissionFile::create(
            formats::GameKind::SkyNet, 0, std::nullopt,
            missions::PlayerMode::Foot, std::nullopt, std::nullopt,
            retroeng::WorldStart{id, 0}, std::move(instances), {}, "", {},
            mods::ModContent::files().get()));

    current_open_ = OpenTarget{formats::GameKind::SkyNet, map, true};
    doc_ = EditDocument::load(*data_, file, mods::ModContent::files().get());
    // An arena's world is the editor's own: it has no mission file to save.
    doc_->set_mission_path(std::nullopt);
    world_ = make_world(file);
    document_opened();
    arena_open_ = true;
    return file;
}

void EditorSession::close() {
    world_.reset();
    doc_.reset();
}

std::unique_ptr<EditorWorld> EditorSession::make_world(
    std::shared_ptr<const missions::MissionFile> file) {
    return std::make_unique<EditorWorld>(
        std::move(file),
        [this](const retroeng::WorldInstance& i) { return edited_map(i); });
}

void EditorSession::document_opened() {
    // The old document's terrains and graph go: an indoor first level never
    // reaches the terrain view's reset (discarded terrain edits would be
    // saved), and the freed document's address may come back for the new one.
    opened();

    opened_versions_.clear();
    layer_versions_.clear();
    if (!doc_) {
        return;
    }

    for (const std::string& layer : doc_->layers()) {
        layer_versions_[layer] = 0;
        opened_versions_[layer] = 0;
    }

    doc_->mission_changed = [this] { mission_edited(); };
    doc_->outliner().changed = [this](const std::string& layer) {
        outliner_changed(layer);
    };
    doc_->layer_changed = [this](const std::string& layer) {
        ++layer_versions_[layer];
        if (world_) {
            world_->invalidate(layer);
        }
        layer_changed(layer);
    };
}

void EditorSession::mission_edited() {
    if (!doc_) {
        return;
    }
    world_ = make_world(doc_->mission());
    if (!arena_open_) {
        current_open_ =
            OpenTarget{data_->game(), doc_->mission()->number(), false};
    }
}

// ---- the document -----------------------------------------------------------

retroeng::editor::UndoStack& EditorSession::history() {
    return doc_ != nullptr ? doc_->history() : no_doc_history_;
}

std::optional<std::string> EditorSession::layer_of(
    const std::optional<std::string>& instance) const {
    if (!instance || !world_ || !doc_) {
        return std::nullopt;
    }
    const retroeng::WorldInstance* info = world_->world().instance(*instance);
    if (info == nullptr) {
        return std::nullopt;
    }
    const std::vector<std::string>& layers = doc_->layers();
    if (std::find(layers.begin(), layers.end(), info->layer) == layers.end()) {
        return std::nullopt;
    }
    return info->layer;
}

int EditorSession::layer_version(const std::string& layer) const {
    const auto found = layer_versions_.find(layer);
    return found == layer_versions_.end() ? 0 : found->second;
}

const formats::MapEntity* EditorSession::entity_at(const std::string& instance,
                                                   int key) {
    const formats::MapFile* map = world_ ? world_->map(instance) : nullptr;
    return map != nullptr ? map->try_get_entity_at(key) : nullptr;
}

std::optional<formats::MapFile> EditorSession::edited_map(
    const retroeng::WorldInstance& instance) {
    if (doc_ != nullptr) {
        const std::vector<std::string>& layers = doc_->layers();
        if (std::find(layers.begin(), layers.end(), instance.layer) !=
            layers.end()) {
            return doc_->map(instance.layer);
        }
    }
    return data_->load_map(EditorWorld::map_of(instance));
}

const formats::MapFile* EditorSession::shown_edits(
    const retroeng::WorldInstance& instance) {
    if (!doc_) {
        return nullptr;
    }
    const std::vector<std::string>& layers = doc_->layers();
    if (std::find(layers.begin(), layers.end(), instance.layer) ==
        layers.end()) {
        return nullptr;
    }
    const auto opened = opened_versions_.find(instance.layer);
    const int then = opened == opened_versions_.end() ? 0 : opened->second;
    return layer_version(instance.layer) != then ? &doc_->map(instance.layer)
                                                 : nullptr;
}

const formats::MapFile* EditorSession::view_edits(
    const retroeng::WorldInstance& instance) {
    if (doc_ != nullptr) {
        const std::vector<std::string>& layers = doc_->layers();
        if (std::find(layers.begin(), layers.end(), instance.layer) !=
            layers.end()) {
            const std::set<int>& hidden =
                doc_->outliner().of(instance.layer, EntityFlag::Hidden);
            if (!hidden.empty()) {
                const int version = layer_version(instance.layer);
                if (!view_edits_ || view_edits_layer_ != instance.layer ||
                    view_edits_version_ != version || view_hidden_ != hidden) {
                    view_edits_ =
                        OutlinerStates::without(*doc_, instance.layer, hidden);
                    view_edits_layer_ = instance.layer;
                    view_edits_version_ = version;
                    view_hidden_ = hidden;
                }
                return &*view_edits_;
            }
        }
    }
    return shown_edits(instance);
}

void EditorSession::edit_mission(
    const std::string& label,
    const std::function<missions::MissionFile(const missions::MissionFile&)>&
        edit) {
    if (!doc_ || !doc_->mission() || !doc_->mission_path()) {
        return;
    }

    try {
        const missions::MissionFile after = edit(*doc_->mission());
        const std::shared_ptr<retroeng::VirtualFileSystem> files =
            mods::ModContent::files();
        for (const retroeng::WorldInstance& instance :
             after.world().instances()) {
            doc_->ensure_layer(*data_, instance, files.get());
        }
        doc_->end_drag();
        doc_->set_mission(std::make_shared<const missions::MissionFile>(after),
                          label);
        retroeng::Log::info("Edit", "Mission: " + label);
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit",
                            std::string("Mission not changed: ") + e.what());
    }
}

}  // namespace skynet::editor
