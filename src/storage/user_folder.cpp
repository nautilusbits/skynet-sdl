#include "storage/user_folder.h"

#include <utility>

#include "retroeng/core/cache_migration.h"
#include "retroeng/platform/user_folder.h"

namespace skynet::storage {

namespace {

/// The C++ port's folder in the user's application data (the C# port's is
/// SkyNET-CSharp).
constexpr const char* app_folder_name = "SkyNET-Cpp";

/// set_user_folder's folder; empty: the engine's.
std::string& chosen_folder() {
    static std::string folder;
    return folder;
}

}  // namespace

void set_user_folder(std::string folder) { chosen_folder() = std::move(folder); }

std::string user_folder() {
    if (!chosen_folder().empty()) {
        return chosen_folder();
    }
    return retroeng::platform::user_folder(app_folder_name);
}

std::string app_data_folder() {
    return retroeng::platform::app_data_folder(app_folder_name);
}

std::string cache_folder() { return retroeng::CacheRoot::in(user_folder()); }

}  // namespace skynet::storage
