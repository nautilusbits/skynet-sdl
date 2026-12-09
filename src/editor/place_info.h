#pragma once

// What a Place panel item is: the built-in descriptions (prop_info.json beside
// the editor, read-only) and the user's notes (notes.json beside the
// preferences). A note wins over the description.
//
//   prop_info.json ─┐
//                   ├─► PlaceInfo::shown(item) ─► the Place panel's column
//   notes.json ─────┘   (note, else description)
//
// Both files: { "<section>": { "<key>": "text" } }, sections and keys by
// key_of(): props "CAR01", robots "37", pickups / sprites "200/5", markers
// "105", lights "200".

#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "editor/place_palette.h"

namespace skynet::editor {

/// Where an item's text lives: its section and its key there.
struct PlaceInfoKey {
    std::string section;
    std::string key;
};

class PlaceInfo {
public:
    /// The built-in descriptions' file, beside the editor's executable.
    static constexpr const char* descriptions_name = "prop_info.json";
    /// The user's notes' file, beside the preferences.
    static constexpr const char* notes_name = "notes.json";

    /// section -> key -> text.
    using Texts = std::map<std::string, std::map<std::string, std::string>>;

    /// `json`'s texts; not JSON or not that shape: empty (a value not a
    /// string is skipped).
    static Texts parse(std::string_view json);
    /// The file's texts; missing or broken: empty.
    static Texts read(const std::string& path);
    /// `texts` written to a temporary file, then renamed over `path`; false
    /// when that fails.
    static bool write(const std::string& path, const Texts& texts);

    /// The item's section and key; null: none (no such field).
    static std::optional<PlaceInfoKey> key_of(const PlaceItem& item);
    /// The item's name without the label's bracket ("CAR01  (hp 5)" -> "CAR01").
    static std::string name_of(const PlaceItem& item);

    /// Reads the descriptions and the notes; null paths: none (a null notes
    /// path keeps notes for this run only). A notes file that does not read
    /// is moved aside to "<path>.bad" before anything is written over it.
    void load(const std::optional<std::string>& descriptions_path,
              const std::optional<std::string>& notes_path);

    /// The built-in description; empty: none.
    std::string description(const PlaceItem& item) const;
    /// The user's note; empty: none.
    std::string note(const PlaceItem& item) const;
    /// The note, else the description.
    std::string shown(const PlaceItem& item) const;
    /// Whether `text` (case ignored; empty: all) is in the item's label, its
    /// description or its note: the Place filter ("car" finds a burnt-out
    /// car).
    bool matches(const PlaceItem& item, const std::string& text) const;
    /// Sets the item's note (empty: removed) and writes the notes file; false
    /// when the item has no key or the file cannot be written.
    bool set_note(const PlaceItem& item, const std::string& text);

private:
    /// `json`'s texts; null: not JSON, or not an object.
    static std::optional<Texts> parse_checked(std::string_view json);
    /// The notes file read into notes_; a broken one moved aside (no notes
    /// file this run when that fails).
    void load_notes();
    static std::string text_in(const Texts& texts, const PlaceItem& item);

    Texts descriptions_;
    Texts notes_;
    std::optional<std::string> notes_path_;
};

}  // namespace skynet::editor
