#include "editor/autosave_store.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <exception>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "retroeng/core/mod_manifest.h"

namespace skynet::editor {

namespace {

namespace fs = std::filesystem;

/// `text` as file name characters: letters, digits, '-' and '_' kept.
std::string file_safe(const std::string& text) {
    std::string out;
    for (const char c : text) {
        const bool kept = std::isalnum(static_cast<unsigned char>(c)) != 0 ||
                          c == '-' || c == '_';
        out += kept ? c : '_';
    }
    return out;
}

bool ends_with(const std::string& text, const std::string& end) {
    return text.size() >= end.size() &&
           text.compare(text.size() - end.size(), end.size(), end) == 0;
}

/// Every file under `folder`, relative to it.
std::vector<fs::path> files_of(const fs::path& folder) {
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::recursive_directory_iterator it(folder, error), end;
         !error && it != end; it.increment(error)) {
        if (it->is_regular_file(error)) {
            files.push_back(fs::relative(it->path(), folder, error));
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::string bytes_of(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>());
}

/// Whether two copies hold the same files with the same bytes; the mod.json
/// each names its own folder in is not compared.
bool same_copy(const fs::path& a, const fs::path& b) {
    const std::vector<fs::path> files = files_of(a);
    if (files != files_of(b)) {
        return false;
    }
    return std::all_of(files.begin(), files.end(), [&](const fs::path& file) {
        return file == retroeng::ModManifest::file_name ||
               bytes_of(a / file) == bytes_of(b / file);
    });
}

/// `path` removed; a link (symlink, junction) in it is removed itself, never
/// followed into what it points at.
void remove_tree(const fs::path& path) {
    std::error_code error;
    const fs::file_status status = fs::symlink_status(path, error);
    if (error) {
        return;
    }

    // A real folder's entries resolve inside it; one that resolves elsewhere
    // is a link (a junction may report as a folder) and goes as a link.
    const fs::path inside = fs::canonical(path, error);
    if (fs::is_directory(status) && !error) {
        std::vector<fs::path> entries;
        for (fs::directory_iterator it(path, error), end; !error && it != end;
             it.increment(error)) {
            entries.push_back(it->path());
        }
        for (const fs::path& entry : entries) {
            std::error_code where;
            const fs::path resolved = fs::canonical(entry, where);
            if (fs::is_symlink(fs::symlink_status(entry, where)) ||
                resolved.parent_path() != inside) {
                fs::remove(entry, where);
                continue;
            }
            remove_tree(entry);
        }
    }
    fs::remove(path, error);
}

}  // namespace

AutosaveStore::AutosaveStore(std::string root) : root_(std::move(root)) {}

std::string AutosaveStore::doc_name(const std::string& mod,
                                    const std::string& mod_folder,
                                    const std::string& open) {
    if (mod.empty()) {
        return "unsaved-" + file_safe(open);
    }

    // FNV-1a of the folder's path: "My Mod" and "My_Mod" read the same.
    constexpr std::uint32_t fnv_offset = 2166136261u;
    constexpr std::uint32_t fnv_prime = 16777619u;
    std::uint32_t hash = fnv_offset;
    for (const char c : mod_folder) {
        hash = (hash ^ static_cast<unsigned char>(c)) * fnv_prime;
    }
    char hex[16];
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(hash));
    return file_safe(mod) + "-" + hex + "-" + file_safe(open);
}

std::string AutosaveStore::stamp_of(std::chrono::system_clock::time_point at) {
    const std::time_t time = std::chrono::system_clock::to_time_t(at);
    // UTC: a clock change or a trip never reorders the copies.
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &time);
#else
    gmtime_r(&time, &utc);
#endif
    char text[32] = {};
    std::strftime(text, sizeof(text), "%Y%m%d-%H%M%S", &utc);
    return text;
}

std::optional<std::string> AutosaveStore::write(
    const std::string& doc, const std::string& stamp,
    const std::function<void(const std::string&)>& fill, std::string& error) {
    const fs::path to = folder(doc) / stamp;
    const fs::path part = folder(doc) / (stamp + part_suffix);
    std::error_code code;
    fs::remove_all(part, code);

    try {
        fs::create_directories(part);
        fill(part.u8string());
    } catch (const std::exception& e) {
        error = e.what();
        fs::remove_all(part, code);
        return std::nullopt;
    }

    // Nothing new since the newest copy: no copy of it.
    const std::vector<std::string> kept = list(doc);
    if (!kept.empty() && same_copy(part, fs::u8path(kept.back()))) {
        fs::remove_all(part, code);
        return std::nullopt;
    }

    fs::remove_all(to, code);
    fs::rename(part, to, code);
    if (code) {
        error = code.message();
        fs::remove_all(part, code);
        return std::nullopt;
    }

    prune(doc);
    return to.u8string();
}

std::vector<std::string> AutosaveStore::list(const std::string& doc) const {
    std::vector<std::string> copies;
    std::error_code error;
    for (fs::directory_iterator it(folder(doc), error), end;
         !error && it != end; it.increment(error)) {
        const std::string name = it->path().filename().u8string();
        if (it->is_directory(error) && !ends_with(name, part_suffix)) {
            copies.push_back(it->path().u8string());
        }
    }
    std::sort(copies.begin(), copies.end());
    return copies;
}

std::optional<std::string> AutosaveStore::newer(
    const std::string& doc, const std::string& mod_folder,
    const std::string& before) const {
    const std::vector<std::string> copies = list(doc);
    const auto found =
        std::find_if(copies.rbegin(), copies.rend(), [&](const std::string& c) {
            return fs::u8path(c).filename().u8string() < before;
        });
    if (found == copies.rend()) {
        return std::nullopt;
    }

    // Never saved: the copy holds the only record of the edits.
    if (mod_folder.empty()) {
        return *found;
    }

    // The copy's newest file against the mod's newest of the same files.
    const fs::path copy = fs::u8path(*found);
    std::error_code error;
    fs::file_time_type written = fs::file_time_type::min();
    fs::file_time_type saved = fs::file_time_type::min();
    for (const fs::path& file : files_of(copy)) {
        written = std::max(written, fs::last_write_time(copy / file, error));
        const fs::path in_mod = fs::u8path(mod_folder) / file;
        if (fs::exists(in_mod, error)) {
            saved = std::max(saved, fs::last_write_time(in_mod, error));
        }
    }
    return written > saved ? std::optional<std::string>(*found) : std::nullopt;
}

void AutosaveStore::remove(const std::string& doc) {
    remove_tree(folder(doc));
}

void AutosaveStore::remove_since(const std::string& doc,
                                 const std::string& stamp) {
    for (const std::string& copy : list(doc)) {
        if (fs::u8path(copy).filename().u8string() >= stamp) {
            remove_tree(fs::u8path(copy));
        }
    }
}

fs::path AutosaveStore::folder(const std::string& doc) const {
    return fs::u8path(root_) / doc;
}

void AutosaveStore::prune(const std::string& doc) {
    const std::vector<std::string> copies = list(doc);
    const std::size_t keep = static_cast<std::size_t>(keep_count);
    for (std::size_t i = 0; i + keep < copies.size(); ++i) {
        remove_tree(fs::u8path(copies[i]));
    }
}

}  // namespace skynet::editor
