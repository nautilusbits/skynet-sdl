#include "gameplay/weapons/impact_pieces.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

#include "retroeng/physics/collision_world.h"
#include "data/game_tables.h"

namespace skynet::weapons {

const std::vector<PieceType>& ImpactPieces::types() {
    static const std::vector<PieceType> cached = [] {
        const std::shared_ptr<const std::vector<data::PieceRow>> rows =
            data::GameTables::pieces();
        std::vector<PieceType> types;
        if (rows) {
            types.reserve(rows->size());
            for (const data::PieceRow& row : *rows) {
                types.push_back(PieceType{row.type, row.sprite, row.life,
                                          row.speed, row.spread, row.flags});
            }
        }
        return types;
    }();
    return cached;
}

const PieceType* ImpactPieces::type_of(int type) {
    for (const PieceType& piece_type : types()) {
        if (piece_type.type == type) {
            return &piece_type;
        }
    }
    return nullptr;
}

int ImpactPieces::active_count() const {
    int count = 0;
    for (int i = 0; i < high_; ++i) {
        count += pieces_[static_cast<std::size_t>(i)].active ? 1 : 0;
    }
    return count;
}

int ImpactPieces::spawn(int count, int type, const retroeng::Vec3& at,
                        const retroeng::Vec3& incoming,
                        const retroeng::Vec3& normal) {
    const PieceType* piece_type = type_of(type);
    if (count <= 0 || piece_type == nullptr) {
        return 0;
    }

    retroeng::Vec3 direction = incoming.length_squared() > 1e-12f
                                   ? incoming.normalized()
                                   : -normal;
    if (normal.length_squared() > 1e-12f) {
        const retroeng::Vec3 unit = normal.normalized();
        direction = direction - unit * (2.0f * retroeng::dot(direction, unit));
    }

    // FUN_0011fae5: k = ((spread + 0x80) >> 8) * 2, offsets (rand & 0xFFF
    // folded into 0..k) - k/2, << 8 against a 16.16 unit direction.
    const int k = ((piece_type->spread + 0x80) >> 8) * 2;
    int made = 0;
    for (int n = 0; n < count; ++n) {
        const int slot = free_slot();
        if (slot < 0) {
            break;
        }

        const int a = fold(k) - k / 2;
        const int b = fold(k) - k / 2;
        const float oa = static_cast<float>(a) / 256.0f;
        const float ob = static_cast<float>(b) / 256.0f;
        retroeng::Vec3 v = direction;
        const float ax = std::fabs(direction.x);
        const float ay = std::fabs(direction.y);
        const float az = std::fabs(direction.z);
        if (ax >= ay && ax >= az) {
            v.y += oa;
            v.z += ob;
        } else if (ay >= az) {
            v.x += oa;
            v.z += ob;
        } else {
            v.x += oa;
            v.y += ob;
        }

        v = v.length_squared() > 1e-12f ? v.normalized() : direction;
        Piece& piece = pieces_[static_cast<std::size_t>(slot)];
        piece = Piece{};
        piece.position = at;
        piece.velocity = v * static_cast<float>(piece_type->speed);
        piece.life = piece_type->timed()
                         ? piece_type->life()
                         : std::numeric_limits<float>::max();
        piece.sprite = piece_type->sprite;
        piece.flags = piece_type->flags;
        piece.phase = piece_type->loops() ? random.next(16) : 0;
        piece.active = true;
        ++made;
    }

    return made;
}

int ImpactPieces::fold(int k) {
    int r = random.next(0x1000);
    if (k <= 0) {
        return 0;
    }

    while (r > k) {
        r -= k;
    }

    return r;
}

int ImpactPieces::free_slot() {
    for (int i = 0; i < high_; ++i) {
        if (!pieces_[static_cast<std::size_t>(i)].active) {
            return i;
        }
    }

    return high_ < capacity ? high_++ : -1;
}

void ImpactPieces::keep_poses() {
    for (int i = 0; i < high_; ++i) {
        Piece& piece = pieces_[static_cast<std::size_t>(i)];
        piece.previous = piece.position;
    }
}

void ImpactPieces::step(float dt, retroeng::physics::CollisionWorld* world) {
    for (int i = 0; i < high_; ++i) {
        Piece& piece = pieces_[static_cast<std::size_t>(i)];
        if (!piece.active) {
            continue;
        }

        piece.age += dt;
        if (piece.age >= piece.life) {
            piece.active = false;
            continue;
        }

        if (piece.resting) {
            continue;
        }

        if ((piece.flags & PieceType::flag_gravity) != 0) {
            piece.velocity.y -= gravity * dt;
        }

        const retroeng::Vec3 motion = piece.velocity * dt;
        const float length = motion.length();
        if (length < 1e-6f) {
            continue;
        }

        retroeng::physics::Hit hit;
        if (world != nullptr &&
            world->raycast(piece.position, motion / length, length, hit)) {
            piece.position = hit.point + hit.normal;
            if (hit.normal.y >= floor_up) {
                piece.velocity = retroeng::Vec3{};
                piece.resting = true;
            } else {
                piece.velocity =
                    (piece.velocity -
                     hit.normal *
                         (2.0f * retroeng::dot(piece.velocity, hit.normal))) *
                    wall_keep;
            }

            continue;
        }

        piece.position += motion;
    }

    while (high_ > 0 && !pieces_[static_cast<std::size_t>(high_ - 1)].active) {
        --high_;
    }
}

int ImpactPieces::frame_of(const Piece& piece, int frames) {
    if (frames <= 1 || (piece.flags & PieceType::flag_animated) == 0) {
        return 0;
    }

    if ((piece.flags & PieceType::flag_loop) != 0) {
        return (piece.phase + static_cast<int>(piece.age * loop_fps)) % frames;
    }

    if (piece.life >= std::numeric_limits<float>::max()) {
        return 0;
    }

    return std::clamp(
        static_cast<int>(piece.age / piece.life * static_cast<float>(frames + 1)),
        0, frames - 1);
}

void ImpactPieces::clear() {
    pieces_.fill(Piece{});
    high_ = 0;
}

}  // namespace skynet::weapons
