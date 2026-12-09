#include "assets/fire_sprites.h"

namespace skynet {

bool FireSprites::full_bright(int sprite_index) {
    if (sprite_index == 0x6701 || sprite_index == 0x6002 ||
        sprite_index == 0x6000) {
        return true;
    }

    const int record = sprite_index & 0x7F;
    switch (sprite_index >> 7) {
        case 0xd0:
            return record >= 2 && record <= 3;
        case 0xd8:
            return record == 5 || record == 11 || record == 12;
        case 0xda:
            return record <= 3;
        default:
            return false;
    }
}

const std::map<int, std::pair<FireKind, float>>& FireSprites::kinds() {
    static const std::map<int, std::pair<FireKind, float>> value{
        {27653, {FireKind::Flame, 1.0f}},   // 216/005
        {27659, {FireKind::Flame, 1.0f}},   // 216/011
        {27660, {FireKind::Flame, 1.0f}},   // 216/012
        {27661, {FireKind::Flame, 1.0f}},   // 216/013
        {27904, {FireKind::Camp, 1.0f}},    // 218/000
        {27905, {FireKind::Camp, 1.0f}},    // 218/001
        {27906, {FireKind::Camp, 0.9f}},    // 218/002
        {27907, {FireKind::Camp, 1.0f}},    // 218/003
        {26626, {FireKind::Barrel, 1.0f}},  // 208/002
        {26369, {FireKind::Barrel, 1.0f}},  // 206/001
        {26627, {FireKind::Wreck, 1.0f}},   // 208/003 burning tyres
        {27662, {FireKind::Flame, 1.0f}},   // 216/014 a small flame
    };
    return value;
}

bool FireSprites::is_fire(int sprite_index) {
    return kinds().count(sprite_index) != 0 || full_bright(sprite_index);
}

}  // namespace skynet
