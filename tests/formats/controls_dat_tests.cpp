#include "support/test_support.h"

#include <cstdint>
#include <vector>

#include "support/bytes_builder.h"
#include "formats/controls_dat.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::ControlsDat;

namespace {

void reads_bindings_and_trailer() {
    const int codes[ControlsDat::bindings] = {
        0x11, 0x1f, 0x4b, 0x4d, 0x1e, 0x20, 0x81, 0x36, 0x21,
        0x32, 0x2a, 0x39, 0x1d, 0x48, 0x50, 0x47, 0x0f};

    Bytes bytes;
    for (int code : codes) {
        bytes.u32(static_cast<std::uint32_t>(code));
    }
    bytes.pad_to(ControlsDat::shipped_size);

    const std::optional<ControlsDat> controls = ControlsDat::parse(bytes);
    CHECK(controls.has_value());
    if (!controls) {
        return;
    }

    CHECK_EQ(static_cast<std::size_t>(ControlsDat::bindings),
             controls->scancodes().size());
    for (int i = 0; i < ControlsDat::bindings; ++i) {
        CHECK_EQ(codes[i], (*controls)[i]);
    }
    CHECK_EQ(static_cast<std::size_t>(
                 ControlsDat::shipped_size - ControlsDat::bindings_size),
             controls->trailer().size());
    CHECK_EQ(0x11, controls->scancode_of("forward"));
    CHECK_EQ(0x0f, controls->scancode_of("automap"));
    CHECK_EQ(-1, controls->scancode_of("nope"));
    CHECK_EQ(static_cast<std::size_t>(ControlsDat::bindings),
             ControlsDat::actions().size());

    const std::vector<std::uint8_t> too_short(67, 0);
    CHECK(!ControlsDat::parse(ByteSpan{too_short}).has_value());
}

}  // namespace

TEST_SUITE("controls_dat") {

TEST_CASE("controls_dat: reads bindings and trailer") {
    reads_bindings_and_trailer();
}

}  // TEST_SUITE

}  // namespace skynet_tests
