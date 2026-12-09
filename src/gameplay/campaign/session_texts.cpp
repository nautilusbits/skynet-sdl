#include "gameplay/campaign/session_texts.h"

#include <memory>

#include "formats/bsa.h"
#include "formats/game_data.h"
#include "retroeng/core/file_io.h"

namespace skynet::campaign {

SessionTexts::SessionTexts(const formats::GameData& data) {
    // Future Shock ships no STRINGS.PRS / VOICE.PRS: SKYNET.EXE reads
    // SkyNET's briefing archive.
    const auto [brif_path, brif_variant] = data.front_archive("MDMDBRIF.BSA");
    if (!retroeng::file_exists(brif_path)) {
        return;
    }

    const std::unique_ptr<formats::BsaArchive> brif =
        formats::BsaArchive::open(brif_path, brif_variant);
    if (!brif) {
        return;
    }

    if (auto bytes = brif->read("STRINGS.PRS")) {
        strings_ = formats::PrsFile::parse(formats::ByteSpan(*bytes));
    }
    if (auto bytes = brif->read("VOICE.PRS")) {
        voices_ = formats::PrsFile::parse(formats::ByteSpan(*bytes));
    }
}

std::string SessionTexts::text(std::string_view key,
                               std::string_view fallback) const {
    return strings_ ? strings_->text(key, fallback) : std::string(fallback);
}

std::string SessionTexts::voice_file(int id) const {
    if (!voices_) {
        return {};
    }

    std::string file = voices_->text("no." + std::to_string(id));
    for (char& c : file) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return file;
}

}  // namespace skynet::campaign
