#include "app/data_check.h"

#include <chrono>
#include <exception>
#include <filesystem>

#include "retroeng/core/log.h"

#include "app/app_format.h"
#include "storage/user_folder.h"

namespace skynet::app {

namespace {

using retroeng::Log;
using storage::DataCheck;
using storage::DataVersions;

/// The data version check's log tag.
constexpr const char* data_log = "Data";

std::string cache_file() {
    return (std::filesystem::u8path(storage::cache_folder()) /
            DataVersions::cache_name)
        .u8string();
}

void log_unknown(const char* name, const DataCheck& check,
                 const std::string& ms) {
    std::string differs;
    for (const std::string& file : check.differs) {
        differs += (differs.empty() ? "" : ", ") + file;
    }
    Log::warn(data_log, std::string(name) + " data: an unknown version (" +
                            ms + " ms); differs: " + differs);
    for (const storage::DataFile& f : check.files) {
        Log::warn(data_log, "  " + f.name + " " + std::to_string(f.size) +
                                " bytes sha256 " + f.sha256);
    }
    for (const std::string& file : check.skipped) {
        Log::warn(data_log,
                  "  " + file + " not hashed (over " +
                      std::to_string(DataVersions::max_archive_size /
                                     (1024 * 1024)) +
                      " MB or past " +
                      std::to_string(DataVersions::max_archives) +
                      " archives)");
    }
}

}  // namespace

std::vector<DataCheck> unknown_data(const std::vector<DataFolder>& folders) {
    std::vector<DataCheck> unknown;
    for (const auto& [dir, game] : folders) {
        const char* name = game_name(game);
        const std::chrono::steady_clock::time_point clock =
            std::chrono::steady_clock::now();
        DataCheck check;
        try {
            check = DataVersions::check(dir, game, cache_file());
        } catch (const std::exception&) {
            // Advisory: never stops the start (no message: it may hold local
            // paths).
            Log::warn(data_log, std::string(name) + " data version not checked");
            continue;
        }
        const std::string ms = whole(ms_since(clock));
        if (check.known()) {
            Log::info(data_log,
                      std::string(name) + " data: a known version (" + ms + " ms)");
            continue;
        }

        log_unknown(name, check, ms);
        unknown.push_back(std::move(check));
    }
    return unknown;
}

const std::string* DataPrint::of(const formats::GameData& data) {
    if (print_ && print_->first == data.dir()) {
        return &print_->second;
    }

    try {
        const storage::DataCheck check =
            DataVersions::check(data.dir(), data.game(), cache_file());
        print_ =
            std::make_pair(data.dir(), DataVersions::fingerprint(check.files));
    } catch (const std::exception&) {
        Log::warn(data_log, "data not fingerprinted: no baked light");
        return nullptr;
    }
    return &print_->second;
}

}  // namespace skynet::app
