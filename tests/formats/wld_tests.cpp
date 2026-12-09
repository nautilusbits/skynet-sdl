#include "support/test_support.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "support/bytes_builder.h"
#include "formats/wld_file.h"
#include "formats/wld_terrain.h"

namespace skynet_tests {

using skynet::formats::ByteSpan;
using skynet::formats::WldFile;
using skynet::formats::WldLayer;
using skynet::formats::WldTerrain;

namespace {

using Layers = std::array<std::vector<std::uint8_t>, 4>;

template <typename Function>
Layers make_layers(Function function) {
    Layers layers;
    for (int layer = 0; layer < 4; ++layer) {
        layers[static_cast<std::size_t>(layer)].resize(65536);
        for (int row = 0; row < 256; ++row) {
            for (int col = 0; col < 256; ++col) {
                layers[static_cast<std::size_t>(layer)]
                      [static_cast<std::size_t>(row) * 256 +
                       static_cast<std::size_t>(col)] =
                    static_cast<std::uint8_t>(function(layer, col, row));
            }
        }
    }
    return layers;
}

/// A WLD file from four flat 256 x 256 layers, chunks stored in reverse order
/// to exercise the offset table.
std::vector<std::uint8_t> build(const Layers& source, int drop_tail = 0) {
    constexpr int chunk_cells = 128 * 128;
    constexpr int chunk_size = 22 + 4 * chunk_cells;
    Bytes bytes;
    bytes.u32(0).u32(2).u32(2).pad_to(0x90);
    const int data_start = 0x90 + 16;
    for (int ci = 0; ci < 4; ++ci) {
        bytes.u32(static_cast<std::uint32_t>(data_start + (3 - ci) * chunk_size));
    }
    for (int slot = 0; slot < 4; ++slot) {
        const int ci = 3 - slot;
        const int cy = ci / 2;
        const int cx = ci % 2;
        bytes.zeros(22);
        for (int layer = 0; layer < 4; ++layer) {
            for (int row = 0; row < 128; ++row) {
                const std::uint8_t* from =
                    source[static_cast<std::size_t>(layer)].data() +
                    static_cast<std::size_t>((cy * 128 + row) * 256 + cx * 128);
                bytes.raw(from, 128);
            }
        }
    }
    std::vector<std::uint8_t> out = bytes.data();
    out.resize(out.size() - static_cast<std::size_t>(drop_tail));
    return out;
}

int corner(int col, int row) {
    if (col == 1 && row == 0) {
        return 4;
    }
    if (col == 0 && row == 1) {
        return 7;
    }
    if (col == 1 && row == 1) {
        return 10 | 0x80;  // bit 7 is not part of the index
    }
    return 0;
}

bool close(double expected, double actual) {
    return std::abs(expected - actual) < 1e-9;
}

/// File offset of (col, row) of a layer in a 2 x 2 chunked file.
int offset_of(const std::vector<std::uint8_t>& bytes, int col, int row,
              int layer) {
    const int chunk = row / 128 * 2 + col / 128;
    const ByteSpan span{bytes};
    const int table = static_cast<int>(
        skynet::formats::read_u32(
            span, static_cast<std::size_t>(WldTerrain::chunk_table_offset) +
                      static_cast<std::size_t>(chunk) * 4));
    return table + WldTerrain::chunk_header_size + layer * 128 * 128 +
           row % 128 * 128 + col % 128;
}

void terrain_tests() {
    // Reassembles chunks through the offset table.
    {
        const Layers source = make_layers(
            [](int layer, int col, int row) {
                return (col * 7 + row * 13 + layer * 31) & 0xFF;
            });
        const std::vector<std::uint8_t> bytes = build(source);
        const std::optional<WldTerrain> terrain =
            WldTerrain::parse(ByteSpan{bytes}, false);
        CHECK(terrain.has_value());
        if (terrain) {
            for (int layer = 0; layer < 4; ++layer) {
                CHECK(terrain->layer(layer) ==
                      source[static_cast<std::size_t>(layer)]);
            }
            CHECK_EQ(0, terrain->missing_chunk_layers());
        }
    }

    // A cut-off layer stays zero.
    {
        const Layers source = make_layers([](int, int, int) { return 1; });
        const std::optional<WldTerrain> terrain =
            WldTerrain::parse(ByteSpan{build(source, 1)}, false);
        CHECK(terrain.has_value());
        if (terrain) {
            CHECK_EQ(1, terrain->missing_chunk_layers());
            CHECK_EQ(0, terrain->sample_byte(3, 0, 0));
            CHECK_EQ(1, terrain->sample_byte(3, 200, 0));
            CHECK_EQ(1, terrain->sample_byte(2, 0, 0));
        }
    }

    // Rejects other grid sizes.
    {
        std::vector<std::uint8_t> bytes = build(make_layers([](int, int, int) {
            return 0;
        }));
        bytes[4] = 1;  // chunks_x = 1
        CHECK(!WldTerrain::parse(ByteSpan{bytes}).has_value());
        const std::vector<std::uint8_t> short_file(0x90, 0);
        CHECK(!WldTerrain::parse(ByteSpan{short_file}).has_value());
    }

    // Height follows the NW-SE split.
    {
        const Layers source = make_layers([](int layer, int col, int row) {
            return layer != 0 ? 0 : corner(col, row);
        });
        const std::optional<WldTerrain> terrain =
            WldTerrain::parse(ByteSpan{build(source)});
        CHECK(terrain.has_value());
        if (terrain) {
            const double k = WldTerrain::z_flip_k;
            CHECK_EQ(160.0, terrain->corner_height(1, 1));
            CHECK(close(60.0, terrain->height_at(128, k - 64)));
            CHECK(close(70.0, terrain->height_at(64, k - 128)));
            CHECK(WldTerrain::cell_for_world(-10, k) ==
                  std::make_pair(0, 0));
            CHECK(WldTerrain::cell_for_world(0, 1) ==
                  std::make_pair(0, 255));
            CHECK_EQ(120.0f, terrain->height_grid()[256]);
        }
    }

    // Smoothing blends a cell ringed by one material.
    {
        const Layers source = make_layers([](int layer, int col, int row) {
            return layer == 2 ? ((col == 5 && row == 5) ? 1 : 2) : 0;
        });
        const std::vector<std::uint8_t> bytes = build(source);
        const std::optional<WldTerrain> terrain =
            WldTerrain::parse(ByteSpan{bytes});
        CHECK(terrain.has_value());
        if (terrain) {
            const std::vector<std::uint8_t>& layer2 = terrain->layer(2);
            CHECK_EQ(0x0D, layer2[5 * 256 + 5]);
            int twos = 0;
            for (std::uint8_t value : layer2) {
                twos += value == 2 ? 1 : 0;
            }
            CHECK_EQ(65535, twos);
        }
        const std::optional<WldTerrain> raw =
            WldTerrain::parse(ByteSpan{bytes}, false);
        CHECK(raw.has_value());
        if (raw) {
            CHECK_EQ(1, raw->sample_byte(2, 5, 5));
        }
    }

    // The coalesce retry cannot loop: after 0xFE the cell is redone with
    // BR = TR, so rBR == rTR, and no such pattern may give 0xFE.
    {
        const auto& tile = WldTerrain::coalesce_tile();
        for (int pattern = 0; pattern < 256; ++pattern) {
            if ((pattern >> 6) == (pattern & 3)) {
                CHECK(tile[static_cast<std::size_t>(pattern)] != 0xFE);
            }
        }
    }

    // Water tiles.
    {
        const Layers source = make_layers([](int layer, int col, int row) {
            return layer == 2 && col == 3 && row == 0 ? 58 | 0x40 : 0;
        });
        const std::optional<WldTerrain> terrain =
            WldTerrain::parse(ByteSpan{build(source)}, false);
        CHECK(terrain.has_value());
        if (terrain) {
            const double k = WldTerrain::z_flip_k;
            CHECK(terrain->is_water_at(3 * 256 + 10, k - 10));
            CHECK(!terrain->is_water_at(10, k - 10));
        }
    }
}

void file_tests() {
    // An edit lands in its chunk and nowhere else.
    {
        const WldFile file = WldFile::create();
        WldFile edited = file;
        edited.set(WldLayer::Height, 200, 140, 99);
        edited.set(WldLayer::Tile, 3, 4, 7);
        const std::vector<std::uint8_t> before = file.write();
        const std::vector<std::uint8_t> after = edited.write();
        CHECK_EQ(before.size(), after.size());

        const int height_at = offset_of(before, 200, 140, 0);
        const int tile_at = offset_of(before, 3, 4, 2);
        CHECK_EQ(99, after[static_cast<std::size_t>(height_at)]);
        CHECK_EQ(7, after[static_cast<std::size_t>(tile_at)]);
        for (std::size_t i = 0; i < before.size(); ++i) {
            if (before[i] != after[i]) {
                CHECK((static_cast<int>(i) == height_at ||
                       static_cast<int>(i) == tile_at));
            }
        }

        const std::optional<WldTerrain> terrain =
            WldTerrain::parse(ByteSpan{after}, false);
        CHECK(terrain.has_value());
        if (terrain) {
            CHECK_EQ(99, terrain->sample_byte(0, 200, 140));
            CHECK_EQ(7, terrain->sample_byte(2, 3, 4));
        }
    }

    // A new file has the shipped layout and the game reads it.
    {
        WldFile file = WldFile::create();
        file.set(WldLayer::Height, 10, 20, 50);
        const std::vector<std::uint8_t> bytes = file.write();

        CHECK_EQ(0x4A0 + 4 * (22 + 4 * 128 * 128), bytes.size());
        CHECK_EQ(0x4A0u, skynet::formats::read_u32(
                              ByteSpan{bytes},
                              WldTerrain::chunk_table_offset));
        const std::optional<WldTerrain> terrain =
            WldTerrain::parse(ByteSpan{bytes});
        CHECK(terrain.has_value());
        if (terrain) {
            CHECK_EQ(0, terrain->missing_chunk_layers());
            CHECK_EQ(static_cast<double>(WldTerrain::height_curve()[50]),
                     terrain->corner_height(10, 20));
        }
        const std::optional<WldFile> back = WldFile::read(ByteSpan{bytes});
        CHECK(back.has_value());
        if (back) {
            CHECK(back->write() == bytes);
        }
    }

    // Size is a property, not a limit.
    {
        WldFile file = WldFile::create(384, 128);
        CHECK_EQ(384, file.width());
        CHECK_EQ(128, file.height());
        CHECK_EQ(3, file.chunks_x());
        CHECK_EQ(1, file.chunks_y());
        file.set(WldLayer::Height, 383, 127, 127);
        const std::vector<std::uint8_t> bytes = file.write();
        const std::optional<WldFile> back = WldFile::read(ByteSpan{bytes});
        CHECK(back.has_value());
        if (back) {
            CHECK_EQ(384, back->width());
            CHECK_EQ(128, back->height());
            CHECK_EQ(127, back->get(WldLayer::Height, 383, 127));
        }
        CHECK_THROWS(WldFile::create(200, 256));
        // The game's own loader takes 256 x 256 only.
        CHECK(!WldTerrain::parse(ByteSpan{bytes}).has_value());
    }

    // A cut file is refused.
    {
        const std::vector<std::uint8_t> bytes = WldFile::create().write();
        CHECK(!WldFile::read(ByteSpan{bytes.data(), bytes.size() - 1})
                   .has_value());
        CHECK(!WldFile::read(ByteSpan{bytes.data(), 0x80}).has_value());
    }

    // A copy shares nothing with its source.
    {
        WldFile file = WldFile::create();
        WldFile copy = file.clone();
        copy.set(WldLayer::Height, 1, 1, 9);
        CHECK_EQ(0, file.get(WldLayer::Height, 1, 1));
        CHECK_EQ(9, copy.get(WldLayer::Height, 1, 1));
    }
}

}  // namespace

TEST_SUITE("wld") {

TEST_CASE("wld: terrain tests") {
    terrain_tests();
}

TEST_CASE("wld: file tests") {
    file_tests();
}

}  // TEST_SUITE

}  // namespace skynet_tests
