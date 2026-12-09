#pragma once

// Port of SkyNet.Game/Campaign/WinMovieSlot.cs: the won mission's movie (row
// +0x43), held from the WELL DONE banner until the next mission starts.
//
//   won(SEQ30A) -> take(Next): SEQ30A, before the briefing
//               \-> drop() (title, new game, load) or take(Restart): gone

#include <optional>
#include <string>
#include <utility>

namespace skynet::campaign {

/// How a mission starts: the next one, or the same one again.
enum class MissionStart { Next, Restart };

class WinMovieSlot {
public:
    void won(std::optional<std::string> movie) { movie_ = std::move(movie); }

    /// The game was left: the movie belongs to no mission now.
    void drop() { movie_.reset(); }

    /// The movie to play before a mission starts (none on a restart); empties
    /// the slot.
    std::optional<std::string> take(MissionStart start) {
        std::optional<std::string> movie = std::move(movie_);
        movie_.reset();
        return start == MissionStart::Next ? movie : std::nullopt;
    }

private:
    std::optional<std::string> movie_;
};

}  // namespace skynet::campaign
