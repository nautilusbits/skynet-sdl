// The Assets panel's thumbnails: their size kept in the prefs, the cache that
// keeps every one drawn in a frame, and a model drawn at the size asked. The
// model test needs the game's data (SKYNET_TEST_DATA); skipped without it.

#include "support/test_support.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

#include "retroeng/editor/asset_browser.h"
#include "retroeng/editor/assets_panel.h"
#include "editor/editor_prefs.h"
#include "editor/game_assets.h"
#include "editor/thumb_cache.h"
#include "formats/game_data.h"

namespace skynet_tests {
namespace {

using retroeng::editor::AssetEntry;
using retroeng::editor::AssetsPanel;
using skynet::editor::EditorPrefs;
using skynet::editor::GameAssets;
using skynet::editor::ThumbCache;

std::string test_data_folder() {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    const bool found =
        _dupenv_s(&value, &length, "SKYNET_TEST_DATA") == 0 && value != nullptr;
    const std::string dir = found ? value : std::string();
    std::free(value);
    return dir;
#else
    const char* value = std::getenv("SKYNET_TEST_DATA");
    return value != nullptr ? value : std::string();
#endif
}

/// An ImGui context with no renderer behind it, for one test.
class ImGuiHost {
public:
    ImGuiHost() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(800.0f, 600.0f);
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    }

    ~ImGuiHost() { ImGui::DestroyContext(); }

    ImGuiHost(const ImGuiHost&) = delete;
    ImGuiHost& operator=(const ImGuiHost&) = delete;
};

/// The width and height the vertices `source` adds to the window's draw list
/// span when it draws `entry`'s thumbnail at `side` pixels.
ImVec2 drawn_span(GameAssets& source, const AssetEntry& entry, float side) {
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(400.0f, 400.0f));
    ImGui::Begin("thumb");
    ImDrawList* list = ImGui::GetWindowDrawList();
    const int first = list->VtxBuffer.Size;
    const bool drawn = source.draw_thumbnail(entry, retroeng::Vec2{side, side});

    ImVec2 low(1e9f, 1e9f);
    ImVec2 high(-1e9f, -1e9f);
    for (int i = first; i < list->VtxBuffer.Size; ++i) {
        const ImVec2 at = list->VtxBuffer[i].pos;
        low = ImVec2(std::min(low.x, at.x), std::min(low.y, at.y));
        high = ImVec2(std::max(high.x, at.x), std::max(high.y, at.y));
    }
    ImGui::End();
    ImGui::EndFrame();

    if (!drawn || list->VtxBuffer.Size == first) {
        return ImVec2(0.0f, 0.0f);
    }
    return ImVec2(high.x - low.x, high.y - low.y);
}

}  // namespace

TEST_SUITE_BEGIN("asset_thumbs");

TEST_CASE("asset_thumbs: the size goes through the prefs file") {
    const std::filesystem::path dir = unique_temp_dir("asset_thumbs");
    const std::string path = (dir / EditorPrefs::file_name).string();

    EditorPrefs fresh;
    CHECK(fresh.asset_thumb == AssetsPanel::default_thumb);

    EditorPrefs prefs;
    prefs.asset_thumb = 144.0f;
    REQUIRE(prefs.save(path));
    CHECK(EditorPrefs::load(path).asset_thumb == 144.0f);

    // Out of the slider's range: kept inside it.
    prefs.asset_thumb = 10000.0f;
    REQUIRE(prefs.save(path));
    CHECK(EditorPrefs::load(path).asset_thumb == AssetsPanel::max_thumb);
    prefs.asset_thumb = 1.0f;
    REQUIRE(prefs.save(path));
    CHECK(EditorPrefs::load(path).asset_thumb == AssetsPanel::min_thumb);

    std::filesystem::remove_all(dir);
}

// Large tiles on a wide panel show more entries than the cap: none drawn this
// frame may go, or every frame would make them all again.
TEST_CASE("asset_thumbs: a frame's thumbnails outlast the cap") {
    constexpr int cap = 2;
    constexpr int shown = 5;
    ThumbCache<int> cache(cap);

    cache.begin_frame();
    for (int i = 0; i < shown; ++i) {
        cache.keep("entry" + std::to_string(i), i);
    }
    CHECK(cache.size() == shown);
    CHECK(cache.take_retired().empty());

    // Drawn again next frame: all still kept.
    cache.begin_frame();
    for (int i = 0; i < shown; ++i) {
        CHECK(cache.find("entry" + std::to_string(i)) != nullptr);
    }

    // A frame showing one new entry: the older ones go down to the cap.
    cache.begin_frame();
    cache.keep("new", shown);
    CHECK(cache.size() == cap);
    CHECK(cache.take_retired().size() == static_cast<std::size_t>(shown - 1));
    CHECK(cache.find("new") != nullptr);
}

TEST_CASE("asset_thumbs: a model is drawn at the size asked") {
    const std::string dir = test_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    REQUIRE(data != nullptr);

    const std::filesystem::path mods = unique_temp_dir("asset_thumbs_mods");
    GameAssets source(*data, nullptr, mods.string());
    const std::vector<AssetEntry> models = source.enumerate(GameAssets::models);
    REQUIRE(!models.empty());

    ImGuiHost host;
    constexpr float small = 32.0f;
    constexpr float large = 128.0f;
    const ImVec2 at_small = drawn_span(source, models.front(), small);
    const ImVec2 at_large = drawn_span(source, models.front(), large);

    // Fitted to the pane (0.9 of it at most), not a small one blown up: four
    // times the side, four times the span.
    const float small_span = std::max(at_small.x, at_small.y);
    const float large_span = std::max(at_large.x, at_large.y);
    CHECK(large_span > large * 0.5f);
    CHECK(large_span <= large);
    CHECK(large_span == doctest::Approx(small_span * (large / small)).epsilon(0.05));

    std::filesystem::remove_all(mods);
}

// The panel opened on a long list asks for every row's thumbnail in its first
// frame: only a few are made per frame (the rest draw the placeholder), so
// opening it never stalls; the next frames make the rest.
TEST_CASE("asset_thumbs: a frame makes a bounded number of thumbnails") {
    const std::string dir = test_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    REQUIRE(data != nullptr);

    const std::filesystem::path mods = unique_temp_dir("asset_thumbs_budget");
    GameAssets source(*data, nullptr, mods.string());
    std::vector<AssetEntry> models = source.enumerate(GameAssets::models);
    constexpr std::size_t shown = 40;
    REQUIRE(models.size() >= shown);
    models.resize(shown);

    // As many frames as rows: enough at any budget of one or more a frame.
    ImGuiHost host;
    std::vector<int> drawn_per_frame;
    for (std::size_t frame = 0; frame < shown; ++frame) {
        ImGui::NewFrame();
        ImGui::Begin("thumbs");
        source.free_retired();
        int drawn = 0;
        for (const AssetEntry& entry : models) {
            if (source.draw_thumbnail(entry, retroeng::Vec2{32.0f, 32.0f})) {
                ++drawn;
            }
        }
        ImGui::End();
        ImGui::EndFrame();
        drawn_per_frame.push_back(drawn);
    }

    // A model that does not load never draws: most do.
    CHECK(drawn_per_frame.front() > 0);
    CHECK(drawn_per_frame.front() <= GameAssets::thumbs_per_frame);
    CHECK(drawn_per_frame.back() >= static_cast<int>(shown * 3 / 4));

    std::filesystem::remove_all(mods);
}

TEST_SUITE_END();

}  // namespace skynet_tests
