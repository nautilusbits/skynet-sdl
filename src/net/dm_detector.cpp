#include "net/dm_detector.h"

#include "audio/sound_bank.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"

namespace skynet::net {

ScannerPlot DmDetector::plot() const {
    return MotionDetector::scan(bodies_.list(), session_.player().position,
                                session_.player().yaw);
}

void DmDetector::tick(float seconds, Own own) {
    const std::vector<const DmAvatar*> list = bodies_.list();
    for (const DmAvatar* avatar : beeps_.tick(list, seconds)) {
        if (session_.sounds() != nullptr) {
            session_.sounds()->play_3d(Scanner::sweep_sound,
                                       avatar->centre());
        }
    }

    if (own == Own::Off) {
        sweep_.reset();
        return;
    }
    if (sweep_.tick(seconds) && session_.sounds() != nullptr) {
        session_.sounds()->play_2d(Scanner::sweep_sound);
    }
}

}  // namespace skynet::net
