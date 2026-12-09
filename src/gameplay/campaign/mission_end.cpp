#include "gameplay/campaign/mission_end.h"

#include <algorithm>

namespace skynet::campaign {

const char* MissionEnd::banner_image() const {
    switch (phase_) {
        case SessionPhase::Complete:
            return complete_image;
        case SessionPhase::Failed:
            return failed_image;
        default:
            return nullptr;
    }
}

void MissionEnd::play() {
    phase_ = SessionPhase::Playing;
    complete_at_.reset();
    end_at_.reset();
}

void MissionEnd::complete(float clock) {
    if (!complete_at_) {
        complete_at_ = clock + complete_delay;
    }
}

bool MissionEnd::fail(float clock) {
    if (!playing()) {
        return false;
    }

    phase_ = SessionPhase::Failed;
    end_at_ = clock + failed_hold;
    return true;
}

bool MissionEnd::skip(float clock) {
    if (!end_at_) {
        return false;
    }

    end_at_ = clock;
    return true;
}

MissionEnd::Step MissionEnd::step(float clock, Typing typing) {
    // FUN_00121fe3 waits for the typewriter too: the last line is read before
    // WELL DONE.
    if (playing() && complete_at_ && clock >= *complete_at_ &&
        typing == Typing::done) {
        complete_at_.reset();
        phase_ = SessionPhase::Complete;
        end_at_ = clock + complete_hold;
        return Step::completed;
    }

    if (!end_at_ || clock < *end_at_) {
        return Step::none;
    }

    end_at_.reset();
    return Step::ended;
}

std::optional<float> MissionEnd::complete_in(float clock) const {
    return complete_at_
               ? std::optional<float>(std::max(0.0f, *complete_at_ - clock))
               : std::nullopt;
}

void MissionEnd::restore(const std::optional<float>& complete_in, float clock) {
    play();
    if (complete_in) {
        complete_at_ = clock + *complete_in;
    }
}

}  // namespace skynet::campaign
