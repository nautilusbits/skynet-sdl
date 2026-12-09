#include "gameplay/campaign/message_typing.h"

#include <memory>
#include <optional>

#include "formats/game_data.h"
#include "gameplay/hud/hud_font.h"
#include "gameplay/hud/message_box.h"
#include "gameplay/hud/text_layout.h"

namespace skynet::campaign {

namespace {

/// The message font's advance when HUDTEXT has none.
constexpr int fallback_advance = 6;

}  // namespace

void MessageTyping::start(const std::string& text, float clock) {
    // A message starts typing (FUN_0012fa3d): one character a step of the
    // 320 x 200 box's wrapped stream, at MessageBox::chars_per_second,
    // whatever HUD draws it.
    if (!advance_) {
        auto font = std::make_shared<std::optional<retroeng::render::BitmapFont>>(
            hud::load_font(data_, hud::font_file_name(hud::hud_text)));
        advance_ = [font](char c) {
            return *font ? (*font)->advance(static_cast<unsigned char>(c))
                         : fallback_advance;
        };
    }

    const std::string wrapped =
        hud::wrap(text, advance_, hud::MessageBox::wrap_px);
    typed_at_ = clock + static_cast<float>(wrapped.size()) /
                            hud::MessageBox::chars_per_second;
}

}  // namespace skynet::campaign
