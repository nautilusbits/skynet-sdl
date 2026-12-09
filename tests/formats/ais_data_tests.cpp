#include "support/test_support.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "formats/ais_data.h"
#include "formats/le_executable.h"

namespace skynet_tests {

using skynet::formats::AisAnimFrame;
using skynet::formats::AisCompare;
using skynet::formats::AisData;
using skynet::formats::AisFire;
using skynet::formats::AisOp;
using skynet::formats::AisOpKind;
using skynet::formats::AisPredicate;
using skynet::formats::ByteSpan;
using skynet::formats::EnemyDeathPart;
using skynet::formats::LeExecutable;

namespace {

constexpr std::uint32_t k_base = 0x30000;
constexpr int k_stub = 0x100;       // the application's MZ stub
constexpr int k_data_pages = 0x400; // relative to the stub
constexpr int k_obj_size = 0x20000;

/// A bound LE image: a leading "extender" MZ, then the app stub, header and
/// one object at VA 0x30000.
class Image {
public:
    std::vector<std::uint8_t> file =
        std::vector<std::uint8_t>(k_stub + k_data_pages + k_obj_size, 0);

    explicit Image(const std::string& version = "1.01") {
        file[0] = 'M';
        file[1] = 'Z';
        file[k_stub] = 'M';
        file[k_stub + 1] = 'Z';
        w(k_stub + 0x3C, 0x80);
        const int le = k_stub + 0x80;
        file[le] = 'L';
        file[le + 1] = 'E';
        w(le + 0x14, k_obj_size / 4096);
        w(le + 0x28, 4096);
        w(le + 0x2C, 4096);
        w(le + 0x40, 0xC4);
        w(le + 0x44, 1);
        w(le + 0x80, k_data_pages);
        const int object_table = le + 0xC4;
        w(object_table, k_obj_size);
        w(object_table + 4, k_base);
        w(object_table + 12, 1);
        w(object_table + 16, k_obj_size / 4096);
        str(0x4F000, "TFS: SkyNet v" + version + " (---)");
    }

    void w(int offset, std::int64_t value) {
        for (int i = 0; i < 4; ++i) {
            file[static_cast<std::size_t>(offset + i)] =
                static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF);
        }
    }

    int file_offset(std::uint32_t va) const {
        return k_stub + k_data_pages + static_cast<int>(va - k_base);
    }

    void u32(std::uint32_t va, std::int64_t value) { w(file_offset(va), value); }
    void u16(std::uint32_t va, int value) {
        const int offset = file_offset(va);
        file[static_cast<std::size_t>(offset)] =
            static_cast<std::uint8_t>(value & 0xFF);
        file[static_cast<std::size_t>(offset) + 1] =
            static_cast<std::uint8_t>((value >> 8) & 0xFF);
    }
    void ptr(std::uint32_t va, std::uint32_t target) {
        u32(va, static_cast<std::int64_t>(target) - k_base);
    }
    void str(std::uint32_t va, const std::string& text) {
        std::copy(text.begin(), text.end(),
                  file.begin() + file_offset(va));
    }
    void op(std::uint32_t va, std::uint32_t handler_v100, std::int64_t a,
            std::int64_t b, std::int64_t c, std::uint32_t shift = 0x500) {
        u32(va, static_cast<std::int64_t>(handler_v100) + shift - k_base);
        u32(va + 4, a);
        u32(va + 8, b);
        u32(va + 12, c);
    }
};

Image globe() {
    Image image;
    const std::uint32_t table = AisData::v101().enemy_table;
    image.ptr(table, 0x46000);
    image.u32(table + 8, 6);
    image.ptr(table + 0x10, 0x46600);
    image.ptr(table + 0x14, 0x46100);
    image.str(0x46004, "GLOBE.3D");

    int p[36] = {};
    p[0] = 50;
    p[4] = 120;
    p[6] = 25;
    p[7] = 512;
    p[12] = 1;
    p[13] = 2;
    p[14] = 3;
    p[15] = 6;
    p[16] = 800;
    p[17] = 46340;
    p[19] = 100;
    p[20] = 500;
    for (int k = 0; k < 36; ++k) {
        image.u32(0x46100 + static_cast<std::uint32_t>(4 * k), p[k]);
    }
    image.ptr(0x46100 + 4 * 21, 0x46400);

    // IF see ne0 -> 0x46440; ANIM 0x46500; SOUND 9; GOTO start;
    // (0x46440) WAIT 70 freeze; unknown -> end.
    image.op(0x46400, 0x12A5C1, 0x12A6B8 + 0x500 - k_base, 0,
             0x46440 - k_base);
    image.op(0x46410, 0x12A60C, 0x46500 - k_base, 0, 0);
    image.op(0x46420, 0x12A640, 9, 0, 0);
    image.op(0x46430, 0x12A5D4, 0x46400 - k_base, 0, 0);
    image.op(0x46440, 0x12A5D9, 70, 0, 1);
    image.u32(0x46450, 0x1234);

    image.u32(0x46500, 1);
    image.u32(0x46504, 2);
    image.u32(0x46508, 12);
    image.u16(0x4650C, 0x108);
    image.u16(0x4650E, 3);
    image.u16(0x46510, 0);
    image.u16(0x46512, 4);
    image.u16(0x46514, 1);

    // Death: kind 1 -> a two-entry list.
    image.u32(0x46600, 1);
    image.ptr(0x46604, 0x46700);
    image.u32(0x46700, 1);
    image.u32(0x46704, 88);
    image.u32(0x46708, 35);
    image.u32(0x46720, 0);
    image.u32(0x46724, 89);
    image.u32(0x46728, static_cast<std::uint32_t>(-100));
    return image;
}

void le_image_is_found_behind_the_extender() {
    const Image image;
    const std::optional<LeExecutable> exe = LeExecutable::parse(image.file);
    CHECK(exe.has_value());
    if (!exe) {
        return;
    }
    CHECK_EQ(k_stub, exe->stub_offset());
    CHECK(exe->skynet_version().has_value());
    if (exe->skynet_version()) {
        CHECK_EQ(std::string("1.01"), *exe->skynet_version());
    }
    CHECK_EQ(k_stub + k_data_pages + 0x10,
             exe->file_offset_of(k_base + 0x10));
    CHECK_EQ(-1, exe->file_offset_of(k_base + k_obj_size));

    const std::string text = "not an exe";
    const std::vector<std::uint8_t> bytes(text.begin(), text.end());
    CHECK(!LeExecutable::parse(ByteSpan{bytes}).has_value());
}

void type_params_script_anim_and_death_decode() {
    const Image image = globe();
    const std::optional<AisData> ais = AisData::parse(image.file);
    CHECK(ais.has_value());
    if (!ais) {
        return;
    }

    CHECK_EQ(1u, ais->types().size());
    if (ais->types().empty()) {
        return;
    }
    const auto& type = ais->types()[0];
    CHECK_EQ(std::string("globe"), type.name);
    CHECK_EQ(std::string("GLOBE.3D"), type.model_file);
    CHECK_EQ(6, type.state);
    CHECK_EQ(50, type.hit_points);
    CHECK((type.speed.has_value() && *type.speed == 120));
    CHECK((type.near.has_value() && *type.near == 25));
    CHECK((type.turn.has_value() && *type.turn == 512));
    CHECK(!type.axis.has_value());
    CHECK(type.fire.has_value());
    if (type.fire) {
        CHECK_EQ((AisFire{1, 2, 3, 6, 800, 100, 500, 46340}), *type.fire);
    }
    CHECK((type.script_va.has_value() &&
           *type.script_va == static_cast<std::uint32_t>(0x46400)));
    CHECK_EQ((std::vector<EnemyDeathPart>{{88, 35, 0, 0}, {89, -100, 0, 0}}),
             type.death);

    const std::vector<AisOp> ops = ais->script_ops(0x46400);
    CHECK_EQ(6u, ops.size());
    if (ops.size() != 6) {
        return;
    }
    std::vector<AisOpKind> kinds;
    for (const AisOp& op : ops) {
        kinds.push_back(op.kind);
    }
    CHECK_EQ((std::vector<AisOpKind>{AisOpKind::If, AisOpKind::Anim,
                                     AisOpKind::Wait, AisOpKind::Sound,
                                     AisOpKind::End, AisOpKind::Goto}),
             kinds);
    CHECK_EQ(AisPredicate::See, ops[0].predicate);
    CHECK_EQ(AisCompare::Ne0, ops[0].compare);
    CHECK_EQ(static_cast<std::uint32_t>(0x46440), ops[0].target);
    CHECK_EQ(70, ops[2].a);
    CHECK_EQ(1, ops[2].c);

    const auto anim = ais->anims().find(ops[1].anim_va);
    CHECK(anim != ais->anims().end());
    if (anim != ais->anims().end()) {
        CHECK_EQ(12, anim->second.fps());
        CHECK_EQ(static_cast<std::uint16_t>(0x108), anim->second.flags);
        CHECK_EQ((std::vector<AisAnimFrame>{{3, 0}, {4, 1}}),
                 anim->second.frames);
    }
}

void rate_or_range_zero_means_no_fire_and_v100_uses_its_own_tables() {
    {
        Image image = globe();
        image.u32(0x46100 + 4 * 19, 0);
        const std::optional<AisData> ais = AisData::parse(image.file);
        CHECK(ais.has_value());
        if (ais && !ais->types().empty()) {
            CHECK(!ais->types()[0].fire.has_value());
        }
    }

    {
        // A v1.00 image: tables 0x100 lower, handlers unshifted; the v1.01
        // handler is unknown there.
        Image image("1.00");
        image.ptr(AisData::v100().enemy_table, 0x46000);
        image.u32(AisData::v100().enemy_table + 8, 10);
        image.ptr(AisData::v100().enemy_table + 0x14, 0x46100);
        image.ptr(0x46100 + 4 * 6, 0x46400);
        image.op(0x46400, 0x12A668, 56, 300, 0, 0);
        image.op(0x46410, 0x12A668, 56, 300, 0, 0x500);

        const std::optional<AisData> ais = AisData::parse(image.file);
        CHECK(ais.has_value());
        if (!ais) {
            return;
        }
        CHECK(ais->tables() == AisData::v100());
        const std::vector<AisOp> ops = ais->script_ops(0x46400);
        CHECK_EQ(2u, ops.size());
        if (ops.size() == 2) {
            CHECK_EQ(AisOpKind::Set, ops[0].kind);
            CHECK_EQ(AisOpKind::End, ops[1].kind);
        }
    }
}

void unknown_version_is_rejected() {
    const Image image("2.00");
    CHECK(!AisData::parse(image.file).has_value());
}

}  // namespace

TEST_SUITE("ais_data") {

TEST_CASE("ais_data: le image is found behind the extender") {
    le_image_is_found_behind_the_extender();
}

TEST_CASE("ais_data: type params script anim and death decode") {
    type_params_script_anim_and_death_decode();
}

TEST_CASE("ais_data: rate or range zero means no fire and v100 uses its own tables") {
    rate_or_range_zero_means_no_fire_and_v100_uses_its_own_tables();
}

TEST_CASE("ais_data: unknown version is rejected") {
    unknown_version_is_rejected();
}

}  // TEST_SUITE

}  // namespace skynet_tests
