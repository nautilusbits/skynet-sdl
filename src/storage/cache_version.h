#pragma once

// The cache belongs to the build that made it. A file's own key cannot tell
// that the code behind it changed (a reflection probe captured before a
// lighting fix still shows the old light), so another build starts afresh:
//
//   cache/version.txt == this build? -- yes -> keep
//                                    `- no  -> delete what is generated,
//                                              then write this build's name
//
// Only the folders and files listed in cache_version.cpp go. The editor's
// autosaves are the player's work and stay; so do the data files' hashes
// (datahash.txt), which name the data and not the build.

#include <string>

namespace skynet::storage {

class CacheVersion {
public:
    static constexpr const char* file_name = "version.txt";

    /// What refresh() found.
    enum class Result {
        /// This build's cache, kept.
        Current,
        /// Another build's (or an unnamed one): deleted.
        Cleared,
        /// Something could not be deleted: the next start tries again.
        Failed,
    };

    /// Makes `cache` (the cache folder) fit `build`, e.g. "2.0.10+<sha>".
    /// Before anything reads the cache. Never throws.
    static Result refresh(const std::string& cache, const std::string& build);
};

}  // namespace skynet::storage
