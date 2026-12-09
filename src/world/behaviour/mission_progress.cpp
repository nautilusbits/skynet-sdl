#include "world/behaviour/mission_progress.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "formats/bsa.h"
#include "formats/game_data.h"

namespace skynet::behaviour {

MissionProgress::MissionProgress(
    int total, std::shared_ptr<const formats::Briefing> briefing)
    : owned_(std::move(briefing)), briefing_(owned_.get()), total_(total),
      left_(total) {}

MissionProgress::MissionProgress(int total,
                                 const formats::Briefing& briefing)
    : briefing_(&briefing), total_(total), left_(total) {}

MissionProgress MissionProgress::from(const formats::Briefing& briefing) {
    return MissionProgress(briefing.objective_count(), briefing);
}

MissionProgress MissionProgress::load(const formats::GameData& data,
                                      int start_map) {
    if (!data.exists("MDMDBRIF.BSA")) {
        return MissionProgress(0);
    }

    const std::unique_ptr<formats::BsaArchive> archive =
        data.open_archive("MDMDBRIF.BSA");
    if (!archive) {
        return MissionProgress(0);
    }

    char name[16];
    std::snprintf(name, sizeof(name), "%03d.TXT", start_map);
    const std::optional<std::vector<std::uint8_t>> bytes = archive->read(name);
    if (!bytes) {
        return MissionProgress(0);
    }

    auto briefing = std::make_shared<const formats::Briefing>(
        formats::Briefing::parse(*bytes));
    // Read the count before moving the pointer into the counter: a by-value
    // argument may be move-constructed before the other one is evaluated.
    const int count = briefing->objective_count();
    return MissionProgress(count, std::move(briefing));
}

std::string MissionProgress::take(int index) {
    if (left_ <= 0) {
        return "";
    }

    std::string text;
    if (briefing_ && index >= 0 && index < formats::Briefing::mission_sections) {
        const std::vector<std::string>& section =
            briefing_->mission_texts()[static_cast<std::size_t>(index)];
        if (cursor_[static_cast<std::size_t>(index)] <
            static_cast<int>(section.size())) {
            text = section[static_cast<std::size_t>(
                cursor_[static_cast<std::size_t>(index)])];
        }
        ++cursor_[static_cast<std::size_t>(index)];
    }

    --left_;
    if (left_ <= 0 && total_ > 0) {
        complete_ = true;
    }
    return text;
}

std::string MissionProgress::hint_text(int index) const {
    if (briefing_ && index >= 0 && index < formats::Briefing::hint_sections) {
        return briefing_->hints()[static_cast<std::size_t>(index)];
    }
    return "";
}

ProgressSnapshot MissionProgress::snapshot() const {
    ProgressSnapshot snapshot;
    snapshot.left = left_;
    snapshot.complete = complete_;
    snapshot.failed = failed_;
    snapshot.cursor.assign(cursor_.begin(), cursor_.end());
    return snapshot;
}

void MissionProgress::restore(const ProgressSnapshot& snapshot) {
    left_ = snapshot.left;
    complete_ = snapshot.complete;
    failed_ = snapshot.failed;
    cursor_.fill(0);
    const std::size_t count = std::min(snapshot.cursor.size(), cursor_.size());
    std::copy_n(snapshot.cursor.begin(), count, cursor_.begin());
}

void MissionProgress::reset() {
    left_ = total_;
    complete_ = false;
    failed_ = false;
    cursor_.fill(0);
}

}  // namespace skynet::behaviour
