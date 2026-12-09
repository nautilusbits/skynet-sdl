#include "storage/data_dialogs.h"

#include <utility>

#include <SDL3/SDL.h>

#include "retroeng/core/log.h"
#include "retroeng/platform/file_dialogs.h"
#include "retroeng/platform/message_box.h"

namespace skynet::storage {

namespace {

using retroeng::platform::MessageAnswer;
using retroeng::platform::MessageButtons;
using retroeng::platform::MessageDialog;
using retroeng::platform::MessageKind;

constexpr const char* log_category = "Data";

/// How often the wait for the picker looks for its answer.
constexpr Uint32 pick_poll_ms = 20;

constexpr const char* picker_suffix = ": pick the SkyNET folder";

}  // namespace

SystemDataDialogs::SystemDataDialogs(std::string title) : title_(std::move(title)) {}

DataReply SystemDataDialogs::ask(const std::string& text) {
    const MessageAnswer answer = MessageDialog::show(
        nullptr, MessageKind::Info, MessageButtons::OkCancel, title_, text);
    if (answer == MessageAnswer::Failed) {
        retroeng::Log::error(log_category, "Cannot show a message box");
    }
    return answer == MessageAnswer::Ok ? DataReply::Ok : DataReply::Cancel;
}

std::optional<std::string> SystemDataDialogs::pick(
    const std::optional<std::string>& start) {
    // The answer comes through SDL's event queue (FileDialogs::pump).
    if (!SDL_InitSubSystem(SDL_INIT_EVENTS)) {
        retroeng::Log::error(log_category, std::string("SDL events: ") + SDL_GetError());
        return std::nullopt;
    }

    retroeng::platform::FileDialogs dialogs;
    std::optional<std::string> picked;
    bool answered = false;
    dialogs.open_folder(
        nullptr, retroeng::platform::FileDialogs::start_folder(start),
        [&](std::optional<std::string> path) {
            picked = std::move(path);
            answered = true;
        },
        title_ + picker_suffix);

    while (!answered) {
        SDL_PumpEvents();
        dialogs.pump();
        if (!answered) {
            SDL_Delay(pick_poll_ms);
        }
    }

    SDL_QuitSubSystem(SDL_INIT_EVENTS);
    return picked;
}

}  // namespace skynet::storage
