#include "editor/editor_clock.h"

#include <SDL3/SDL.h>

namespace skynet::editor {

std::int64_t now_ns() {
    return static_cast<std::int64_t>(SDL_GetTicksNS());
}

}  // namespace skynet::editor
