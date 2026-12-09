#pragma once

// Port of SkyNet.Game/Weapons/ImpactPieces.cs: DOS's impact pieces, the sparks
// and fragments a shot throws where it strikes (FUN_0012311f -> FUN_0011f761
// with the ammo row's +0x2a count and +0x2e type), flown by FUN_0011f91e.

#include <array>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/sim_random.h"

namespace retroeng::physics {
class CollisionWorld;
}

namespace skynet::weapons {

/// One row of DOS's piece-type table (SKYNET.EXE v1.01 0x3844b, 24 bytes,
/// ended by type -1; looked up by FUN_0011f902): the sprite index
/// (bank << 7 | record), the life in 70 Hz ticks (the clock 0x38c00), the speed
/// in u/s (negative: back against the bounced direction), the spread (16.16, a
/// random offset on the two minor axes of the direction) and the flags.
struct PieceType {
    /// Flag bits as FUN_0011f91e reads them: 4 falls (392 u/s^2), 8 expires
    /// after its life, 0x40 animates, 0x80 loops the animation (12 frames a
    /// second from a random frame; else the frames span the life), 0x100 drawn.
    static constexpr int flag_gravity = 0x04;
    static constexpr int flag_timed = 0x08;
    static constexpr int flag_animated = 0x40;
    static constexpr int flag_drawn = 0x100;
    static constexpr int flag_loop = 0x80;
    /// The piece clock runs at 70 ticks a second (FUN_00124c63: 0x460000 /
    /// fps).
    static constexpr float ticks_per_second = 70.0f;

    int type = 0;
    int sprite = 0;
    int life_ticks = 0;
    int speed = 0;
    int spread = 0;
    int flags = 0;

    float life() const {
        return static_cast<float>(life_ticks) / ticks_per_second;
    }
    bool falls() const { return (flags & flag_gravity) != 0; }
    bool timed() const { return (flags & flag_timed) != 0; }
    bool animated() const { return (flags & flag_animated) != 0; }
    bool loops() const { return (flags & flag_loop) != 0; }
    bool drawn() const { return (flags & flag_drawn) != 0; }

    bool operator==(const PieceType& other) const {
        return type == other.type && sprite == other.sprite &&
               life_ticks == other.life_ticks && speed == other.speed &&
               spread == other.spread && flags == other.flags;
    }
};

/// DOS's impact pieces: a fixed pool of capacity slots (DOS stops at 0x94), so
/// a burst allocates nothing.
///
/// DOS gives the pieces no collision at all: they fall through the floor until
/// their life is out. Here a piece stops on what it meets (it lies on a floor,
/// slides off a wall), so a burst on the ground does not sink out of sight.
class ImpactPieces {
public:
    /// DOS's pool: a spawn finds no slot past index 0x93.
    static constexpr int capacity = 0x94;
    /// Gravity flag 4: 0x1880000 (16.16) a second, down.
    static constexpr float gravity = 392.0f;
    /// The looped animation: 0xC0 sixteenths of a frame a second.
    static constexpr float loop_fps = 12.0f;
    /// A surface whose normal is this far up is a floor the piece lies on.
    static constexpr float floor_up = 0.7f;
    /// A wall keeps this share of the piece's speed (port only; DOS has no
    /// collision).
    static constexpr float wall_keep = 0.3f;

    /// One slot of the pool.
    struct Piece {
        retroeng::Vec3 position;
        /// The place at the previous tick's end (render interpolation; never
        /// simulated).
        retroeng::Vec3 previous{};
        retroeng::Vec3 velocity;
        float age = 0.0f;
        float life = 0.0f;
        int sprite = 0;
        int flags = 0;
        /// The looped animation's start frame (random, as DOS's rand & 0xF0).
        int phase = 0;
        bool active = false;
        bool resting = false;
    };

    /// The piece types (v1.01 0x3844b, types 1-5), as shipped in assets/tables
    /// impact_pieces. Read once and kept, as the C# static does.
    static const std::vector<PieceType>& types();
    static const PieceType* type_of(int type);

    explicit ImpactPieces(int seed = 1) : random(seed) {}

    /// The pieces' generator: looks only, so never the simulation's (the
    /// session hands its cosmetic one).
    retroeng::SimRandom random;

    /// The pool; read slots 0 to high() - 1 with Piece::active set.
    const Piece* slots() const { return pieces_.data(); }
    int high() const { return high_; }
    int active_count() const;

    /// `count` pieces of `type` at `at`: each flies along the shot's direction
    /// bounced in the surface (FUN_0011c100 at full keep), pushed on its two
    /// minor axes by a random share of the type's spread (FUN_0011fae5), at the
    /// type's speed. Returns how many found a slot.
    int spawn(int count, int type, const retroeng::Vec3& at,
              const retroeng::Vec3& incoming, const retroeng::Vec3& normal);

    /// One tick: the fall, the flight against `world` (null: none, as DOS) and
    /// the expiry.
    void step(float dt, retroeng::physics::CollisionWorld* world);

    /// A tick's start: every piece's place becomes the one the frames glide
    /// from (render interpolation).
    void keep_poses();

    /// The frame to draw of a sprite with `frames` frames (FUN_0011f91e):
    /// looped at 12 a second from the piece's phase, else spread over its life.
    static int frame_of(const Piece& piece, int frames);

    void clear();

private:
    int fold(int k);
    int free_slot();

    std::array<Piece, capacity> pieces_{};
    int high_ = 0;
};

}  // namespace skynet::weapons
