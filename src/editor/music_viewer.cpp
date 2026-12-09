#include "editor/music_viewer.h"

#include <array>
#include <cctype>
#include <cstdio>
#include <optional>
#include <string>

#include <imgui.h>

#include "editor/play_key.h"
#include "formats/hmi_file.h"
#include "audio/music_tracks.h"

namespace skynet::editor {
namespace {

bool same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto left = static_cast<unsigned char>(a[i]);
        const auto right = static_cast<unsigned char>(b[i]);
        if (std::tolower(left) != std::tolower(right)) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::vector<std::string> MusicUsage::uses(std::string_view song) {
    std::vector<std::string> found;
    const std::array<std::string_view, 12>& tracks =
        audio::MusicTracks::by_map_type();
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (same(tracks[i], song)) {
            found.push_back("maptype " + std::to_string(i));
        }
    }
    if (same(audio::MusicTracks::title, song)) {
        found.push_back("the menus");
    }
    return found;
}

bool MusicViewer::playing() const {
    if (song_.empty()) {
        return false;
    }
    const std::optional<EditorAudio::SongAt> at = audio_->song_at();
    return at && same(at->name, song_);
}

void MusicViewer::toggle_play() {
    if (playing()) {
        audio_->stop_song();
        return;
    }
    if (!song_.empty()) {
        audio_->play_song(song_);
    }
}

void MusicViewer::draw(std::string_view song) {
    song_ = std::string(song);
    audio_->tick(ImGui::GetTime(), ImGui::GetIO().DeltaTime);
    const formats::HmiFile* hmi = audio_->song(song);
    if (hmi == nullptr) {
        ImGui::TextDisabled("No preview: it does not parse.");
        return;
    }

    const double length =
        hmi->rate() > 0
            ? static_cast<double>(hmi->length()) / hmi->rate()
            : 0.0;
    ImGui::TextUnformatted(song_.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%d tracks, %d events, %d ticks/s, %s",
                        static_cast<int>(hmi->tracks().size()),
                        static_cast<int>(hmi->events().size()), hmi->rate(),
                        time_text(length).c_str());

    if (ImGui::Button("Play")) {
        audio_->play_song(song_);
    }
    PlayKey::tooltip();
    PlayKey::poll(*this, PlayFocus::AssetViewer);
    ImGui::SameLine();
    if (ImGui::Button("Stop")) {
        audio_->stop_song();
    }

    // How far the song is, while this one plays.
    ImGui::SameLine();
    const std::optional<EditorAudio::SongAt> current = audio_->song_at();
    const double at = current && same(current->name, song_) ? current->seconds
                                                            : 0.0;
    ImGui::ProgressBar(
        length > 0.0 ? static_cast<float>(at / length) : 0.0f,
        ImVec2(progress_width, 0.0f),
        (time_text(at) + " / " + time_text(length)).c_str());
    if (!audio_->audible()) {
        ImGui::SameLine();
        ImGui::TextDisabled("(no audio device)");
    }

    const std::vector<std::string> uses = MusicUsage::uses(song);
    if (uses.empty()) {
        ImGui::TextUnformatted(
            "Played by no maptype (a mission instance's music property may "
            "name it).");
    } else {
        std::string line = "Played by: ";
        for (std::size_t i = 0; i < uses.size(); ++i) {
            line += (i > 0 ? ", " : "") + uses[i];
        }
        ImGui::TextUnformatted(line.c_str());
    }
}

std::string MusicViewer::time_text(double seconds) {
    const int whole = static_cast<int>(seconds);
    char text[32];
    std::snprintf(text, sizeof(text), "%d:%02d", whole / 60, whole % 60);
    return text;
}

}  // namespace skynet::editor
