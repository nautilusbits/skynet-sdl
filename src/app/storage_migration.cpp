#include "app/storage_migration.h"

#include <cstdint>
#include <filesystem>
#include <system_error>
#include <vector>

#include "gameplay/demos/campaign_demo.h"
#include "retroeng/core/cache_migration.h"
#include "settings/menu_settings.h"

namespace skynet::app {

namespace {

namespace fs = std::filesystem;

constexpr const char* history_name = "console-history.txt";
constexpr const char* saves_name = "saves";
constexpr const char* part_suffix = ".part";

// Copies when the target is missing or older; 1 when copied.
int copy_newer(const fs::path& from, const fs::path& to) {
    std::error_code error;
    if (!fs::is_regular_file(from, error)) {
        return 0;
    }
    if (fs::exists(to, error) &&
        fs::last_write_time(to, error) >= fs::last_write_time(from, error)) {
        return 0;
    }

    fs::create_directories(to.parent_path(), error);
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, error);
    return error ? 0 : 1;
}

// Through a temporary file: a copy cut short never leaves half a file.
void copy_whole(const fs::path& from, const fs::path& to) {
    fs::path part = to;
    part += part_suffix;
    fs::create_directories(to.parent_path());
    fs::copy_file(from, part, fs::copy_options::overwrite_existing);
    fs::rename(part, to);
}

// The folder and its folders, where no file is left.
void delete_empty(const fs::path& dir) {
    std::error_code error;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir, error)) {
        // A link is never entered: its target's folders are not ours.
        if (!entry.is_symlink(error) && entry.is_directory(error)) {
            delete_empty(entry.path());
        }
    }
    if (fs::is_empty(dir, error)) {
        fs::remove(dir, error);
    }
}

}  // namespace

int StorageMigration::copy_user_files(const std::string& from,
                                      const std::string& to) {
    std::error_code error;
    const fs::path source = fs::u8path(from);
    const fs::path target = fs::u8path(to);
    if (!fs::is_directory(source, error) || same_folder(from, to)) {
        return 0;
    }

    // The settings and the console's history (in the cache).
    const fs::path history = fs::path(retroeng::CacheRoot::name) / history_name;
    int copied = copy_newer(source / settings::SettingsStore::file_name,
                            target / settings::SettingsStore::file_name);
    copied += copy_newer(source / history, target / history);

    // Saves and demos, every file.
    for (const char* folder : {saves_name, demos::CampaignDemo::folder_name}) {
        const fs::path dir = source / folder;
        if (!fs::is_directory(dir, error)) {
            continue;
        }
        for (fs::recursive_directory_iterator it(dir, error), end;
             !error && it != end; it.increment(error)) {
            if (it->is_symlink(error) || !it->is_regular_file(error)) {
                continue;
            }
            copied += copy_newer(it->path(), target / folder /
                                                 it->path().lexically_relative(dir));
        }
    }
    return copied;
}

int StorageMigration::move_tree(const std::string& from,
                                const std::string& to) {
    std::error_code error;
    const fs::path source = fs::u8path(from);
    const fs::path target = fs::u8path(to);
    if (!fs::is_directory(source, error) || same_folder(from, to)) {
        return 0;
    }

    // Listed first: the walk does not see its own deletions. Links are
    // neither moved nor followed (the walk does not enter linked folders).
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(source, error), end;
         !error && it != end; it.increment(error)) {
        if (!it->is_symlink(error) && it->is_regular_file(error)) {
            files.push_back(it->path());
        }
    }

    int copied = 0;
    for (const fs::path& file : files) {
        const fs::path into = target / file.lexically_relative(source);
        const std::uintmax_t size = fs::file_size(file);
        std::error_code missing;
        if (!fs::is_regular_file(into, missing) ||
            fs::file_size(into, missing) != size) {
            copy_whole(file, into);
            ++copied;
        }

        // The source file goes only when its copy is all there.
        if (fs::file_size(into) == size) {
            fs::remove(file);
        }
    }

    delete_empty(source);
    return copied;
}

bool StorageMigration::same_folder(const std::string& a, const std::string& b) {
    // weakly_canonical resolves links and "..", lexically_normal the rest.
    const auto canonical = [](const std::string& path) {
        std::error_code error;
        fs::path full = fs::weakly_canonical(fs::u8path(path), error);
        if (error) {
            full = fs::absolute(fs::u8path(path), error);
        }
        std::string text = full.lexically_normal().u8string();
        while (text.size() > 1 && (text.back() == '/' || text.back() == '\\')) {
            text.pop_back();
        }
        return text;
    };
    return canonical(a) == canonical(b);
}

}  // namespace skynet::app
