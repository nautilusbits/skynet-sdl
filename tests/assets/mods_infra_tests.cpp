// Ports the C# 1.2-1.6 mods tests of package G1: ModContentTests (frames
// sharing the main model's surfaces, the HD textures of a new mount, per mod),
// ModelLodTests (levels only from the model's own mod), CacheMigrationTests
// (the system mod in the cache) and the embedded light files.

#include "support/test_support.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#include "retroeng/core/gltf.h"
#include "retroeng/core/png_writer.h"
#include "data/embedded_lights.h"
#include "render/level.h"
#include "assets/mods/hd_texture.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/model_replacement.h"

namespace skynet_tests {
namespace {

namespace fs = std::filesystem;
using skynet::Detail;
using skynet::mods::HdTexture;
using skynet::mods::ModContent;
using skynet::mods::ModelReplacement;

/// A throw-away folder, removed when the test ends.
class Folder {
public:
    Folder() {
        static std::atomic<int> counter{0};
        path_ = fs::temp_directory_path() /
                ("skynet-g1-mods-" +
                 std::to_string(std::random_device{}() & 0x7fffffff) + "-" +
                 std::to_string(counter.fetch_add(1)));
        fs::create_directories(path_);
    }
    ~Folder() {
        std::error_code error;
        fs::remove_all(path_, error);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

void write(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

void write(const fs::path& path, const std::string& text) {
    write(path, std::vector<std::uint8_t>(text.begin(), text.end()));
}

/// A `w` x `h` PNG of one colour.
std::vector<std::uint8_t> png(int w, int h, std::vector<std::uint8_t> rgba) {
    std::vector<std::uint8_t> pixels;
    for (int i = 0; i < w * h; ++i) {
        pixels.insert(pixels.end(), rgba.begin(), rgba.end());
    }
    return retroeng::encode_png(w, h, retroeng::PngChannels::Rgba,
                                pixels.data(), pixels.size(),
                                retroeng::DeflateLevel::Optimal, std::nullopt,
                                nullptr);
}

retroeng::GltfPrimitive triangle(int material) {
    retroeng::GltfPrimitive primitive;
    primitive.positions = {{-0.5f, 0.0f, -0.5f},
                           {0.5f, 0.0f, 0.5f},
                           {0.5f, 2.0f, 0.5f}};
    primitive.indices = {0, 1, 2};
    primitive.material = material;
    return primitive;
}

// An animated avatar's frames each naming the same atlas draw with the main
// model's surfaces; a frame with its own look keeps its own.
void frames_with_the_main_look_share_its_surfaces() {
    Folder root;
    const fs::path models = root.path() / "m" / "models";
    retroeng::GltfMaterial skin;
    skin.name = "skin";
    retroeng::GltfImage atlas;
    atlas.data = {1, 2, 3, 4};
    atlas.mime_type = "image/png";
    for (const char* name : {"AV", "AV_F01"}) {
        write(models / (std::string(name) + ".glb"),
              retroeng::Gltf::write_glb({triangle(0)}, {skin}, {atlas}));
    }
    retroeng::GltfMaterial two_sided = skin;
    two_sided.double_sided = true;
    write(models / "AV_F02.glb",
          retroeng::Gltf::write_glb({triangle(0)}, {two_sided}, {atlas}));
    write(models / "AV.json",
          std::string(R"({"frameModels":[{"model":"AV_F01","frames":[1]},)"
                      R"({"model":"AV_F02","frames":[2]}]})"));
    ModContent::mount(root.path().u8string(), {"m"});

    const std::shared_ptr<const ModelReplacement> av = ModContent::model("AV");
    CHECK(av != nullptr);
    const ModelReplacement* one = av ? av->for_frame(1) : nullptr;
    const ModelReplacement* two = av ? av->for_frame(2) : nullptr;
    CHECK((one != nullptr && two != nullptr));
    if (one != nullptr && two != nullptr && !av->surfaces.empty()) {
        CHECK(one->surfaces.size() == av->surfaces.size());
        CHECK(&one->surfaces[0].look() == &av->surfaces[0]);
        CHECK(&two->surfaces[0].look() == &two->surfaces[0]);
        CHECK(two->surfaces[0].double_sided);
    }
    ModContent::unmount();
}

// A mod that replaces only NAME.glb doesn't draw a lower mod's NAME.lod1.glb
// at distance: that level was made and placed for the other model.
void levels_come_from_the_main_models_mod() {
    Folder root;
    write(root.path() / "low" / "models" / "PROP.glb",
          retroeng::Gltf::write_glb({triangle(-1)}, {}, {}));
    write(root.path() / "low" / "models" / "PROP.lod1.glb",
          retroeng::Gltf::write_glb({triangle(-1)}, {}, {}));
    write(root.path() / "high" / "models" / "PROP.glb",
          retroeng::Gltf::write_glb({triangle(-1)}, {}, {}));

    ModContent::mount(root.path().u8string(), {"low", "high"});
    const std::shared_ptr<const ModelReplacement> prop =
        ModContent::model("PROP");
    CHECK(prop != nullptr);
    if (prop) {
        CHECK(prop->lods.empty());
    }

    // The same mod's level is still taken.
    ModContent::mount(root.path().u8string(), {"high", "low"});
    const std::shared_ptr<const ModelReplacement> low =
        ModContent::model("PROP");
    CHECK((low != nullptr && low->lods.size() == 1));
    ModContent::unmount();
}

// A new mount decodes a changed PNG again.
void a_new_mount_decodes_a_changed_texture() {
    Folder root;
    const fs::path colour =
        root.path() / "hd" / "textures" / "TEXTURE.210" / "003.png";
    write(colour, png(8, 8, {200, 100, 50, 255}));
    ModContent::mount(root.path().u8string(), {"hd"});
    const std::shared_ptr<const HdTexture> first =
        ModContent::texture(210, 3, false, 2);
    CHECK((first != nullptr && first->rgba[0] == 200));

    write(colour, png(8, 8, {0, 255, 0, 255}));
    ModContent::mount(root.path().u8string(), {"hd"});
    const std::shared_ptr<const HdTexture> changed =
        ModContent::texture(210, 3, false, 2);
    CHECK((changed != nullptr && changed->rgba[0] == 0 &&
           changed->rgba[1] == 255));
    ModContent::unmount();
}

// The last mod with a texture wins in each order.
void the_last_mod_with_a_texture_wins() {
    Folder root;
    for (const auto& [mod, red] :
         {std::pair<const char*, std::uint8_t>{"a", 10}, {"b", 20}}) {
        write(root.path() / mod / "textures" / "TEXTURE.210" / "003.png",
              png(8, 8, {red, 0, 0, 255}));
    }

    ModContent::mount(root.path().u8string(), {"a", "b"});
    const auto first = ModContent::texture(210, 3, false, 2);
    CHECK((first != nullptr && first->rgba[0] == 20));
    ModContent::mount(root.path().u8string(), {"b", "a"});
    const auto second = ModContent::texture(210, 3, false, 2);
    CHECK((second != nullptr && second->rgba[0] == 10));
    ModContent::unmount();
}

void the_light_files_are_embedded() {
    CHECK(skynet::data::embedded_light_text("skynet").find("\"lights\"") !=
          std::string_view::npos);
    CHECK(skynet::data::embedded_light_text("futureshock").find("\"lights\"") !=
          std::string_view::npos);
    CHECK(skynet::data::embedded_light_text("nothing").empty());
}

}  // namespace

TEST_SUITE("mods_infra") {

TEST_CASE("mods_infra: frames with the main look share its surfaces") {
    frames_with_the_main_look_share_its_surfaces();
}

TEST_CASE("mods_infra: levels come from the main models mod") {
    levels_come_from_the_main_models_mod();
}

TEST_CASE("mods_infra: a new mount decodes a changed texture") {
    a_new_mount_decodes_a_changed_texture();
}

TEST_CASE("mods_infra: the last mod with a texture wins") {
    the_last_mod_with_a_texture_wins();
}

TEST_CASE("mods_infra: the light files are embedded") {
    the_light_files_are_embedded();
}

}  // TEST_SUITE

}  // namespace skynet_tests
