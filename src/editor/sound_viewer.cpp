#include "editor/sound_viewer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include <imgui.h>

#include "editor/play_key.h"
#include "editor/sound_edits.h"
#include "audio/sound_bank.h"

namespace skynet::editor {
namespace {

constexpr ImVec4 mod_colour{0.55f, 0.85f, 0.55f, 1.0f};
constexpr ImVec4 playhead_colour{1.0f, 0.8f, 0.3f, 1.0f};

std::string number_text(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%g", value);
    return text;
}

std::string join_ids(const std::vector<int>& ids) {
    std::string line;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        line += (i > 0 ? ", " : "") + std::to_string(ids[i]);
    }
    return line;
}

}  // namespace

std::optional<SoundViewer::Clip> SoundViewer::clip_of(
    const std::string& name, const std::vector<std::uint8_t>& bytes) {
    const std::optional<SampleFormat> format = SampleFormat::of(name, bytes);
    if (!format) {
        return std::nullopt;
    }
    std::shared_ptr<retroeng::audio::Sound> sound =
        audio::SoundBank::decode(name, bytes);
    if (!sound) {
        return std::nullopt;
    }
    return Clip{sound, *format, peaks(*sound)};
}

bool SoundViewer::shows_mod() const {
    return modded_.has_value() && !hear_original_;
}

const SoundViewer::Clip* SoundViewer::shown() const {
    return shows_mod() ? &*modded_ : (original_ ? &*original_ : nullptr);
}

void SoundViewer::select(const std::string& sample,
                         const std::vector<std::uint8_t>& original) {
    host_->audio().stop();
    sample_ = sample;
    original_ = clip_of(sample, original);
    hear_original_ = false;
    uses_ = SoundUsage::uses(sample);
    refresh();
}

void SoundViewer::refresh() {
    if (sample_.empty()) {
        return;
    }

    // The game's own pick (SoundMods::effective): its sound plays, its file
    // gives the format.
    const std::optional<SampleEdit::Modded> mod = SampleEdit::modded(sample_);
    if (mod) {
        const std::optional<SampleFormat> format =
            SampleFormat::of(SampleEdit::mod_path(sample_), mod->bytes);
        if (format && mod->sound) {
            modded_ = Clip{mod->sound, *format, peaks(*mod->sound)};
            mod_origin_ = mod->origin;
            return;
        }
    }
    modded_.reset();
    mod_origin_.clear();
}

bool SoundViewer::playing() const {
    const Clip* clip = shown();
    if (clip == nullptr) {
        return false;
    }
    const std::optional<EditorAudio::Playing> sample = host_->audio().sample();
    return sample && sample->sound == clip->sound;
}

void SoundViewer::toggle_play() {
    if (playing()) {
        host_->audio().stop();
        return;
    }
    if (const Clip* clip = shown()) {
        host_->audio().play(clip->sound);
    }
}

void SoundViewer::draw() {
    if (sample_.empty() || !original_) {
        ImGui::TextDisabled("No preview: it does not load.");
        return;
    }

    host_->audio().tick(ImGui::GetTime(), ImGui::GetIO().DeltaTime);
    const Clip& clip = *shown();
    header(sample_, *original_);
    playback(clip);
    actions(sample_);
    uses();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    waveform(clip, retroeng::Vec2{avail.x, avail.y});
}

void SoundViewer::header(const std::string& sample,
                         const Clip& original) {
    const std::vector<int> ids = SoundUsage::ids(sample);
    const std::string prefix = ids.empty() ? "no DOS id"
                               : ids.size() == 1 ? "id "
                                                 : "ids ";
    ImGui::TextUnformatted(sample.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s   %s", (prefix + join_ids(ids)).c_str(),
                        describe(original.format).c_str());
    if (!modded_) {
        return;
    }

    ImGui::TextColored(mod_colour, "Plays %s   %s", mod_origin_.c_str(),
                       describe(modded_->format).c_str());
    ImGui::SameLine();
    if (ImGui::Checkbox("Hear the original", &hear_original_)) {
        host_->audio().stop();
    }
}

void SoundViewer::playback(const Clip& clip) {
    if (ImGui::Button("Play")) {
        host_->audio().play(clip.sound);
    }
    PlayKey::tooltip();
    PlayKey::poll(*this, PlayFocus::AssetViewer);

    ImGui::SameLine();
    if (ImGui::Button("Stop")) {
        host_->audio().stop();
    }

    ImGui::SameLine();
    const std::optional<EditorAudio::Playing> sample = host_->audio().sample();
    const float done = sample && sample->sound == clip.sound ? sample->done
                                                             : 0.0f;
    const double seconds = clip.format.seconds();
    char label[64];
    std::snprintf(label, sizeof(label), "%.2f / %.2f s", done * seconds,
                  seconds);
    ImGui::ProgressBar(done, ImVec2(progress_width, 0.0f), label);
    if (!host_->audio().audible()) {
        ImGui::SameLine();
        ImGui::TextDisabled("(no audio device)");
    }
}

void SoundViewer::actions(const std::string& sample) {
    const std::optional<std::string> mod = host_->save_mod();
    ImGui::BeginDisabled(!mod.has_value());
    if (ImGui::Button("Replace in mod...")) {
        host_->replace_sound(sample);
    }
    ImGui::EndDisabled();
    if (!mod && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("No mod to write to: File > Save As picks one.");
    }

    ImGui::SameLine();
    if (ImGui::Button("Edit sound settings")) {
        host_->edit_settings(sample);
    }

    const std::optional<data::SoundEventRow> row = host_->settings(sample);
    if (!row) {
        return;
    }

    const std::string cells =
        "volume " + number_text(row->volume) + ", range " +
        number_text(row->range) + ", pitch " + number_text(row->pitch) +
        ", priority " + std::to_string(row->priority) + ", loop " +
        (row->loop ? "yes" : "no");
    ImGui::SameLine();
    ImGui::TextColored(mod_colour, "%s", cells.c_str());
}

void SoundViewer::uses() {
    ImGui::TextUnformatted(
        uses_.empty() ? "Played by nothing in the tables."
                      : ("Played by " + std::to_string(uses_.size()) + ":")
                            .c_str());
    if (uses_.empty()) {
        return;
    }

    const float height =
        std::min(uses_height, static_cast<float>(uses_.size()) *
                                  ImGui::GetTextLineHeightWithSpacing() +
                              4.0f);
    if (ImGui::BeginChild("##soundUses", ImVec2(0.0f, height))) {
        for (const SoundUse& use : uses_) {
            ImGui::TextDisabled("%s", use.kind.c_str());
            ImGui::SameLine(110.0f);
            ImGui::TextUnformatted(use.what.c_str());
        }
    }
    ImGui::EndChild();
}

void SoundViewer::waveform(const Clip& clip, const retroeng::Vec2& size) {
    const retroeng::Vec2 area{std::max(size.x, 64.0f),
                              std::max(size.y, 32.0f)};
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(area.x, area.y));
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImU32 colour = ImGui::GetColorU32(ImGuiCol_PlotLines);
    const float middle = at.y + area.y * 0.5f;
    const std::vector<float>& wave = clip.wave;
    for (std::size_t c = 0; c < wave.size(); ++c) {
        const float x =
            at.x + (static_cast<float>(c) + 0.5f) * area.x /
                       static_cast<float>(wave.size());
        const float half = std::max(wave[c] * area.y * 0.5f, 0.5f);
        list->AddLine(ImVec2(x, middle - half), ImVec2(x, middle + half),
                      colour);
    }

    const std::optional<EditorAudio::Playing> sample = host_->audio().sample();
    if (sample && sample->sound == clip.sound) {
        const float x = at.x + sample->done * area.x;
        list->AddLine(ImVec2(x, at.y), ImVec2(x, at.y + area.y),
                      ImGui::GetColorU32(playhead_colour));
    }
}

std::vector<float> SoundViewer::peaks(
    const retroeng::audio::Sound& sound) {
    const std::vector<float>& samples = sound.samples();
    const int count =
        std::max(1, std::min(wave_columns, sound.frames()));
    std::vector<float> wave(static_cast<std::size_t>(count), 0.0f);
    for (int c = 0; c < count; ++c) {
        const std::size_t from = static_cast<std::size_t>(c) * samples.size() /
                                 static_cast<std::size_t>(count);
        const std::size_t to = static_cast<std::size_t>(c + 1) *
                               samples.size() /
                               static_cast<std::size_t>(count);
        for (std::size_t i = from; i < to; ++i) {
            wave[static_cast<std::size_t>(c)] =
                std::max(wave[static_cast<std::size_t>(c)],
                         std::abs(samples[i]));
        }
    }
    return wave;
}

std::string SoundViewer::describe(const SampleFormat& format) {
    const std::string channels =
        format.channels == 1
            ? "mono"
            : format.channels == 2
                  ? "stereo"
                  : std::to_string(format.channels) + " channels";
    char seconds[32];
    std::snprintf(seconds, sizeof(seconds), "%.2f", format.seconds());
    return std::to_string(format.rate) + " Hz, " +
           std::to_string(format.bits) + "-bit " + channels + ", " + seconds +
           " s";
}

}  // namespace skynet::editor
