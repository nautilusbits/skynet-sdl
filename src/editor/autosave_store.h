#pragma once

// The autosaves on disk: copies of an unsaved document, never in the user's
// mod, the last keep_count kept per document.
//
//   <cache>/autosave/<doc>/20261207-194501/maps/<layer>.layer.json ...
//                         /20261207-194801/...            newest last
//                         /20261207-195101.part/          being written
//
// A copy is written into <stamp>.part and renamed when complete: a crash
// mid-write leaves no half autosave. A copy equal to the newest is dropped.

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace skynet::editor {

class AutosaveStore {
public:
    static constexpr int keep_count = 5;
    static constexpr const char* part_suffix = ".part";

    /// `root`: the autosave folder (<cache>/autosave).
    explicit AutosaveStore(std::string root);

    const std::string& root() const { return root_; }

    /// A document's folder name: the save mod, a short hash of its folder's
    /// path (mods whose names read the same stay apart) and the open mission,
    /// as file name characters ("MyMod-1a2b3c4d-skynet-m01"; no mod:
    /// "unsaved-...").
    static std::string doc_name(const std::string& mod,
                                const std::string& mod_folder,
                                const std::string& open);

    /// "20261207-194501": `at` in UTC, sorting as it runs.
    static std::string stamp_of(std::chrono::system_clock::time_point at);

    /// `fill` writes the copy into the folder it is given; then it becomes
    /// <doc>/<stamp> and the oldest beyond keep_count go. The copy's folder;
    /// none when it equals the newest (dropped) or failed (`error` says why).
    std::optional<std::string> write(
        const std::string& doc, const std::string& stamp,
        const std::function<void(const std::string&)>& fill,
        std::string& error);

    /// The document's autosave folders, oldest first (no .part).
    std::vector<std::string> list(const std::string& doc) const;

    /// The newest autosave stamped before `before` (not this run's) written
    /// after every file of `mod_folder` it also holds (none there: newer);
    /// none: nothing to offer.
    std::optional<std::string> newer(const std::string& doc,
                                     const std::string& mod_folder,
                                     const std::string& before) const;

    /// The document's autosaves removed (links in them removed, not
    /// followed).
    void remove(const std::string& doc);
    /// The document's autosaves stamped `stamp` or later (this run's) removed.
    void remove_since(const std::string& doc, const std::string& stamp);

private:
    std::filesystem::path folder(const std::string& doc) const;
    void prune(const std::string& doc);

    std::string root_;
};

}  // namespace skynet::editor
