#include "editor/about_box.h"

#include <string>

#include <SDL3/SDL.h>

#include "retroeng/core/log_header.h"
#include "editor/editor_versions.h"

namespace skynet::editor {
namespace {

/// The process's architecture, as C#'s RuntimeInformation.ProcessArchitecture
/// names it.
const char* architecture() {
#if defined(_M_X64) || defined(__x86_64__)
    return "X64";
#elif defined(_M_ARM64) || defined(__aarch64__)
    return "Arm64";
#elif defined(_M_IX86) || defined(__i386__)
    return "X86";
#elif defined(_M_ARM) || defined(__arm__)
    return "Arm";
#else
    return "?";
#endif
}

}  // namespace

std::string AboutBox::version_info(const std::string& gpu,
                                   const std::string& backend) {
    const char* platform = SDL_GetPlatform();
    const std::string os =
        std::string(platform != nullptr ? platform : "?") + " (" +
        architecture() + ")";
    return std::string("SkyNetEdit ") + EditorVersions::editor() + " (" +
           EditorVersions::build_date() + ")\n" + "RetroEng " +
           EditorVersions::engine() + "\n" +
           retroeng::LogHeader::runtime_description() + "\n" + os + "\n" + gpu +
           " on " + backend;
}

}  // namespace skynet::editor
