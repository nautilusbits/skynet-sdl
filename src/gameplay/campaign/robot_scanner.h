#pragma once

// The campaign's motion detector: the robots round the soldier while he holds
// it. A deathmatch has its own (DmGame's).

#include "gameplay/weapons/scanner.h"

namespace skynet::audio {
class SoundBank;
}

namespace skynet::enemies {
class Robots;
}

namespace skynet::player {
class PlayerController;
}

namespace skynet::weapons {
class Inventory;
}

namespace skynet::campaign {

class Soldier;

class RobotScanner {
public:
    /// `sounds` may be null.
    RobotScanner(const player::PlayerController& player, const Soldier& soldier,
                 const weapons::Inventory& inventory, audio::SoundBank* sounds)
        : player_(player),
          soldier_(soldier),
          inventory_(inventory),
          sounds_(sounds) {}

    /// It can read (FUN_0011ff00 from the weapon draw 0x125d1a): record 13 in
    /// hand, alive, on foot.
    bool in_hand() const;
    /// The plot of the robots round the soldier (Robots::listed,
    /// Scanner::scan).
    weapons::ScannerPlot plot(const enemies::Robots* robots) const;

    /// The scanner in hand beeps once a sweep (MOTLOOP2.RAW, 0x11ffff). Sound
    /// only: nothing the simulation reads.
    void sweep(float dt);
    /// Put away: the next draw starts a sweep.
    void put_away() { sweep_.reset(); }

private:
    const player::PlayerController& player_;
    const Soldier& soldier_;
    const weapons::Inventory& inventory_;
    audio::SoundBank* sounds_;
    weapons::ScannerSweep sweep_;
};

}  // namespace skynet::campaign
