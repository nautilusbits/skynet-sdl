#pragma once

// Port of SkyNet.Edit/PreviewSession.cs: Play > Preview (editor plan step E9),
// the part without a window: the edited mission played by the game's own
// GameSession and CampaignControls. The session reads its own copy of the data
// (so its layer choices stay out of the editor's), and every map it loads goes
// through the document: a layer the document holds plays as edited (the
// GameData layer resolver wrapped while the preview runs), any other map as
// the game would play it. The document itself is only read.

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/loop.h"
#include "retroeng/core/world_definition.h"
#include "formats/game_data.h"
#include "gameplay/campaign/campaign_controls.h"

namespace skynet::baking {
class MapBlock;
}

namespace skynet::campaign {
class GameSession;
}  // namespace skynet::campaign

namespace skynet::missions {
struct Mission;
}  // namespace skynet::missions

namespace skynet::editor {

class EditDocument;

class PreviewSession {
public:
    /// A map's baked block when its layer has no edits; null: the session
    /// builds collision from the map.
    using CleanBlocks = std::function<std::shared_ptr<const baking::MapBlock>(
        const retroeng::WorldInstance&)>;

    /// Starts the preview: `mission` (the document's mission file, or the
    /// game's own when the document has none, as an arena) entered at
    /// `instance` by arrival set `arrival`; with `feet` the soldier then stands
    /// there looking along `yaw`. `clean_blocks` gives a map's baked block when
    /// its layer has no edits (null: the session builds collision from the
    /// map). `terrains` gives a map's edited WLD (null: as the game loads it),
    /// the GameData WLD resolver wrapped likewise.
    PreviewSession(formats::GameData& data, EditDocument& doc,
                   const missions::Mission* mission,
                   const std::string& instance, int arrival,
                   CleanBlocks clean_blocks = {},
                   std::optional<retroeng::Vec3> feet = std::nullopt,
                   float yaw = 0.0f,
                   formats::GameData::ByteResolver terrains = {});

    ~PreviewSession();

    PreviewSession(const PreviewSession&) = delete;
    PreviewSession& operator=(const PreviewSession&) = delete;

    /// The session's own data (its layer choices are its own).
    formats::GameData& data() const noexcept { return *data_; }

    campaign::GameSession& session() const noexcept { return *session_; }

    campaign::CampaignControls& controls() noexcept { return controls_; }

    /// One game tick from `input`, as the game's loop runs it.
    void tick(const retroeng::TickInput& input);

    /// Play > Fire trigger: record `key` of the map in play set off as the
    /// player would (TriggerFire::set_off); a doorway by the soldier stood on
    /// it and the use key pressed in the next tick. False: no map in play, no
    /// such record, or it cannot fire now.
    bool fire(int key);

private:
    void restore();

    std::unique_ptr<formats::GameData> owned_data_;
    formats::GameData* data_ = nullptr;
    std::unique_ptr<campaign::GameSession> session_;
    campaign::CampaignControls controls_;
    CleanBlocks clean_blocks_;
    EditDocument* doc_ = nullptr;
    formats::GameData::ByteResolver wld_resolver_;
    formats::GameData::ByteResolver map_resolver_;
    formats::GameData::LayerResolver layer_resolver_;
    bool disposed_ = false;
    /// The next tick presses the use key (a doorway fired).
    bool use_next_ = false;
};

}  // namespace skynet::editor
