#include "editor/place_info.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <utility>

#include "retroeng/core/file_io.h"
#include "retroeng/core/json.h"
#include "retroeng/core/log.h"

namespace skynet::editor {

namespace {

using retroeng::JsonItem;
using retroeng::JsonKind;
using retroeng::JsonMember;

/// A sprite index's record bits (index = bank << 7 | record).
constexpr int record_bits = 7;
constexpr int record_mask = (1 << record_bits) - 1;

/// What ends a label's name: "CAR01  (hp 50, act 27)".
constexpr const char* label_note = "  (";

/// The temporary a write goes through before its rename.
constexpr const char* temp_suffix = ".tmp";
/// Where a notes file that does not read is kept.
constexpr const char* bad_suffix = ".bad";

std::optional<int> field(const PlaceItem& item, const char* name) {
    const auto found = item.fields.find(name);
    if (found == item.fields.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::string upper(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return text;
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

/// "200/5" of sprite index 200 << 7 | 5.
std::string sprite_key(int index) {
    return std::to_string(index >> record_bits) + "/" +
           std::to_string(index & record_mask);
}

std::optional<PlaceInfoKey> sprite_section(const PlaceItem& item,
                                           const char* section) {
    const std::optional<int> sprite = field(item, "sprite");
    if (!sprite) {
        return std::nullopt;
    }
    return PlaceInfoKey{section, sprite_key(*sprite)};
}

}  // namespace

std::optional<PlaceInfo::Texts> PlaceInfo::parse_checked(
    std::string_view json) {
    JsonItem root;
    try {
        root = JsonItem::parse(json);
    } catch (const std::exception&) {
        return std::nullopt;
    }
    if (root.kind() != JsonKind::Object) {
        return std::nullopt;
    }

    // Objects of strings only; anything else in them is skipped.
    Texts texts;
    for (const JsonMember& section : root.members()) {
        if (section.second->kind() != JsonKind::Object) {
            continue;
        }
        for (const JsonMember& entry : section.second->members()) {
            if (entry.second->kind() != JsonKind::String) {
                continue;
            }
            texts[section.first][entry.first] = entry.second->as_string();
        }
    }
    return texts;
}

PlaceInfo::Texts PlaceInfo::parse(std::string_view json) {
    return parse_checked(json).value_or(Texts{});
}

PlaceInfo::Texts PlaceInfo::read(const std::string& path) {
    if (!retroeng::file_exists(path)) {
        return {};
    }
    try {
        return parse(retroeng::read_text_file(path));
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit", path + " does not read (" + e.what() + ")");
        return {};
    }
}

bool PlaceInfo::write(const std::string& path, const Texts& texts) {
    retroeng::JsonWriter w(true, "\n");
    w.write_start_object();
    for (const auto& [section, entries] : texts) {
        if (entries.empty()) {
            continue;
        }
        w.write_property_name(section);
        w.write_start_object();
        for (const auto& [key, text] : entries) {
            w.write_string(key, text);
        }
        w.write_end_object();
    }
    w.write_end_object();

    // Whole or not at all: a crash mid-write leaves the old file.
    const std::string temp = path + temp_suffix;
    try {
        retroeng::write_text_file(temp, w.text() + "\n");
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit", path + " cannot be written (" + e.what() + ")");
        return false;
    }
    if (!retroeng::move_file_overwrite(temp, path)) {
        retroeng::Log::warn("Edit", path + " cannot be replaced");
        return false;
    }
    return true;
}

std::optional<PlaceInfoKey> PlaceInfo::key_of(const PlaceItem& item) {
    switch (item.kind) {
        case PlaceKind::Prop:
            return PlaceInfoKey{"props", upper(item.name ? *item.name
                                                         : name_of(item))};
        case PlaceKind::Robot: {
            const std::optional<int> enemy = field(item, "enemy");
            if (!enemy) {
                return std::nullopt;
            }
            return PlaceInfoKey{"robots", std::to_string(*enemy)};
        }
        case PlaceKind::Pickup:
            return sprite_section(item, "pickups");
        case PlaceKind::Sprite:
            return sprite_section(item, "sprites");
        case PlaceKind::Marker: {
            const std::optional<int> sprite = field(item, "sprite");
            if (!sprite) {
                return std::nullopt;
            }
            return PlaceInfoKey{"markers",
                                std::to_string(*sprite & record_mask)};
        }
        case PlaceKind::Light: {
            const std::optional<int> light = field(item, "light");
            if (!light) {
                return std::nullopt;
            }
            return PlaceInfoKey{"lights", std::to_string(*light)};
        }
    }
    return std::nullopt;
}

std::string PlaceInfo::name_of(const PlaceItem& item) {
    return item.label.substr(0, item.label.find(label_note));
}

void PlaceInfo::load(const std::optional<std::string>& descriptions_path,
                     const std::optional<std::string>& notes_path) {
    descriptions_ = descriptions_path ? read(*descriptions_path) : Texts{};
    notes_ = {};
    notes_path_ = notes_path;
    load_notes();
}

void PlaceInfo::load_notes() {
    if (!notes_path_ || !retroeng::file_exists(*notes_path_)) {
        return;
    }

    std::optional<Texts> read_notes;
    try {
        read_notes = parse_checked(retroeng::read_text_file(*notes_path_));
    } catch (const std::exception& e) {
        retroeng::Log::warn("Edit", *notes_path_ + " does not read (" +
                                        e.what() + ")");
    }
    if (read_notes) {
        notes_ = std::move(*read_notes);
        return;
    }

    // Broken: kept aside, never overwritten by the next note.
    const std::string aside = *notes_path_ + bad_suffix;
    if (retroeng::move_file_overwrite(*notes_path_, aside)) {
        retroeng::Log::warn("Edit", *notes_path_ +
                                        " is not valid JSON: kept as " + aside);
        return;
    }
    retroeng::Log::warn("Edit", *notes_path_ +
                                    " is not valid JSON and cannot be moved "
                                    "aside: notes are kept for this run only");
    notes_path_.reset();
}

std::string PlaceInfo::text_in(const Texts& texts, const PlaceItem& item) {
    const std::optional<PlaceInfoKey> key = key_of(item);
    if (!key) {
        return {};
    }
    const auto section = texts.find(key->section);
    if (section == texts.end()) {
        return {};
    }
    const auto found = section->second.find(key->key);
    return found == section->second.end() ? std::string() : found->second;
}

std::string PlaceInfo::description(const PlaceItem& item) const {
    return text_in(descriptions_, item);
}

std::string PlaceInfo::note(const PlaceItem& item) const {
    return text_in(notes_, item);
}

std::string PlaceInfo::shown(const PlaceItem& item) const {
    const std::string own = note(item);
    return own.empty() ? description(item) : own;
}

bool PlaceInfo::matches(const PlaceItem& item, const std::string& text) const {
    const std::string needle = lower(text);
    return needle.empty() || lower(item.label).find(needle) != std::string::npos ||
           lower(description(item)).find(needle) != std::string::npos ||
           lower(note(item)).find(needle) != std::string::npos;
}

bool PlaceInfo::set_note(const PlaceItem& item, const std::string& text) {
    const std::optional<PlaceInfoKey> key = key_of(item);
    if (!key) {
        return false;
    }

    if (text.empty()) {
        notes_[key->section].erase(key->key);
    } else {
        notes_[key->section][key->key] = text;
    }

    // No notes file (an offscreen run on borrowed preferences): this run only.
    if (!notes_path_) {
        return true;
    }
    return write(*notes_path_, notes_);
}

}  // namespace skynet::editor
