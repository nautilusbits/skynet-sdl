#pragma once

// The motion detector in the arena: its plot of the others and its beeps, this
// machine's and the others'.

#include "net/dm_bodies.h"
#include "net/motion_detector.h"

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {

class DmDetector {
public:
    enum class Own { Reading, Off };

    /// Both must outlive it.
    DmDetector(campaign::GameSession& session, const DmBodies& bodies)
        : session_(session), bodies_(bodies) {}

    DmDetector(const DmDetector&) = delete;
    DmDetector& operator=(const DmDetector&) = delete;

    /// The plot of the others around this machine's player.
    ScannerPlot plot() const;

    /// The scanner in hand beeps once a sweep (MOTLOOP2.RAW, FUN_0011ff00), and
    /// so do the others' where they stand (DOS sends it, FUN_00122e41; here
    /// their pose's DmProtocol::flag_scanner).
    void tick(float seconds, Own own);

private:
    campaign::GameSession& session_;
    const DmBodies& bodies_;
    ScannerSweep sweep_;
    ScannerBeeps beeps_;
};

}  // namespace skynet::net
