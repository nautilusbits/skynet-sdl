#include "assets/mods/material_table.h"

#include <cmath>
#include <limits>

#include "retroeng/core/json.h"

namespace skynet::mods {

namespace {

using retroeng::JsonDataException;
using retroeng::JsonItem;
using retroeng::JsonKind;
using retroeng::JsonWriter;

const char* const top_keys[] = {"default", "banks", "textures", "patterns",
                                "comment"};
const char* const entry_keys[] = {"preset", "roughness", "specular"};

std::string d3(int value) {
    std::string text = std::to_string(value);
    while (text.size() < 3) {
        text.insert(text.begin(), '0');
    }
    return text;
}

bool ascii_digit(char c) { return c >= '0' && c <= '9'; }

bool ascii_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

char ascii_lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equals_ignore_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

std::string join(const char* const* keys, std::size_t count) {
    std::string text;
    for (std::size_t i = 0; i < count; ++i) {
        if (i != 0) {
            text += ", ";
        }
        text += keys[i];
    }
    return text;
}

template <std::size_t N>
bool contains(const char* const (&keys)[N], std::string_view name) {
    for (const char* key : keys) {
        if (name == key) {
            return true;
        }
    }
    return false;
}

/// int.TryParse(NumberStyles.None): digits only, non-empty, within int.
bool number_of(std::string_view text, int& value) {
    if (text.empty()) {
        return false;
    }
    long long number = 0;
    for (char c : text) {
        if (!ascii_digit(c)) {
            return false;
        }
        number = number * 10 + (c - '0');
        if (number > std::numeric_limits<int>::max()) {
            return false;
        }
    }
    value = static_cast<int>(number);
    return true;
}

template <std::size_t N>
void only(const JsonItem& object, const char* const (&keys)[N]) {
    for (const retroeng::JsonMember& member : object.members()) {
        if (!contains(keys, member.first)) {
            throw member.second->error(
                "unknown key \"" + member.first + "\" (" +
                join(keys, N) + ")");
        }
    }
}

void write_surface(JsonWriter& writer, const Surface& surface) {
    if (surface.preset == SurfacePreset::Matte ||
        (surface.roughness == 1.0f && surface.specular == 1.0f)) {
        writer.write_string_value(MaterialTable::name_of(surface.preset));
        return;
    }

    writer.write_start_object();
    writer.write_string("preset", MaterialTable::name_of(surface.preset));
    if (surface.roughness != 1.0f) {
        writer.write_number(
            "roughness",
            std::round(static_cast<double>(surface.roughness) * 1000.0) / 1000.0);
    }
    if (surface.specular != 1.0f) {
        writer.write_number(
            "specular",
            std::round(static_cast<double>(surface.specular) * 1000.0) / 1000.0);
    }
    writer.write_end_object();
}

void section(JsonWriter& writer, std::string_view name,
             const std::vector<std::pair<std::string, Surface>>& entries) {
    if (entries.empty()) {
        return;
    }
    writer.write_property_name(name);
    writer.write_start_object();
    for (const std::pair<std::string, Surface>& entry : entries) {
        writer.write_property_name(entry.first);
        write_surface(writer, entry.second);
    }
    writer.write_end_object();
}

}  // namespace

std::string MaterialTable::key(int bank, int record) {
    return d3(bank) + "/" + d3(record);
}

Surface MaterialTable::resolve(int bank, int record) const {
    const auto own = textures.find(std::make_pair(bank, record));
    if (own != textures.end()) {
        return own->second;
    }

    const std::string text = key(bank, record);
    for (auto it = patterns.rbegin(); it != patterns.rend(); ++it) {
        if (matches(it->first, text)) {
            return it->second;
        }
    }

    return resolve_bank(bank);
}

Surface MaterialTable::resolve_bank(int bank) const {
    const auto found = banks.find(bank);
    return found != banks.end() ? found->second
                                : default_surface.value_or(Surface{});
}

MaterialTable MaterialTable::over(const MaterialTable& later) const {
    MaterialTable out = *this;
    if (later.default_surface) {
        out.default_surface = later.default_surface;
    }
    for (const auto& entry : later.banks) {
        out.banks[entry.first] = entry.second;
    }
    for (const auto& entry : later.textures) {
        out.textures[entry.first] = entry.second;
    }
    out.patterns.insert(out.patterns.end(), later.patterns.begin(),
                        later.patterns.end());
    return out;
}

MaterialTable MaterialTable::with_texture(
    int bank, int record, const std::optional<Surface>& surface) const {
    MaterialTable out = *this;
    const std::pair<int, int> key_pair{bank, record};
    if (surface) {
        out.textures[key_pair] = *surface;
    } else {
        out.textures.erase(key_pair);
    }
    return out;
}

MaterialTable MaterialTable::parse(formats::ByteSpan utf8) {
    const JsonItem parsed = JsonItem::parse(
        std::string_view(reinterpret_cast<const char*>(utf8.data), utf8.size),
        true);
    const JsonItem& root = parsed.as_object();
    only(root, top_keys);

    MaterialTable table;
    if (const JsonItem* banks = root.opt("banks")) {
        for (const retroeng::JsonMember& member : banks->members()) {
            int number = 0;
            if (!number_of(member.first, number)) {
                throw member.second->error(
                    "\"" + member.first +
                    "\" is not a bank number (\"210\")");
            }
            table.banks[number] = entry(*member.second);
        }
    }

    if (const JsonItem* textures = root.opt("textures")) {
        for (const retroeng::JsonMember& member : textures->members()) {
            // "230/014" (or "230/14").
            const std::size_t slash = member.first.find('/');
            int bank = 0;
            int record = 0;
            if (slash == std::string::npos ||
                !number_of(std::string_view(member.first).substr(0, slash),
                           bank) ||
                !number_of(std::string_view(member.first).substr(slash + 1),
                           record)) {
                throw member.second->error(
                    "\"" + member.first +
                    "\" is not a record (\"230/014\")");
            }
            table.textures[std::make_pair(bank, record)] =
                entry(*member.second);
        }
    }

    if (const JsonItem* patterns = root.opt("patterns")) {
        for (const retroeng::JsonMember& member : patterns->members()) {
            bool valid = !member.first.empty();
            for (char c : member.first) {
                if (!ascii_digit(c) && c != '/' && c != '*' && c != '?') {
                    valid = false;
                    break;
                }
            }
            if (!valid) {
                throw member.second->error("pattern \"" + member.first +
                                           "\": digits, '/', '*' and '?' "
                                           "only");
            }
            table.patterns.emplace_back(member.first, entry(*member.second));
        }
    }

    if (const JsonItem* default_value = root.opt("default")) {
        table.default_surface = entry(*default_value);
    }
    return table;
}

std::string MaterialTable::name_of(SurfacePreset preset) {
    switch (preset) {
        case SurfacePreset::Matte:
            return "matte";
        case SurfacePreset::Stone:
            return "stone";
        case SurfacePreset::Concrete:
            return "concrete";
        case SurfacePreset::Wood:
            return "wood";
        case SurfacePreset::Metal:
            return "metal";
        case SurfacePreset::Painted:
            return "painted";
        case SurfacePreset::Glass:
            return "glass";
        case SurfacePreset::Emissive:
            return "emissive";
    }
    return "matte";
}

std::optional<SurfacePreset> MaterialTable::preset_of(std::string_view name) {
    if (equals_ignore_case(name, "screen")) {
        return SurfacePreset::Glass;
    }
    if (name.empty() || !ascii_letter(name[0])) {
        return std::nullopt;
    }
    static const SurfacePreset presets[] = {
        SurfacePreset::Matte,   SurfacePreset::Stone,  SurfacePreset::Concrete,
        SurfacePreset::Wood,    SurfacePreset::Metal,  SurfacePreset::Painted,
        SurfacePreset::Glass,   SurfacePreset::Emissive};
    for (SurfacePreset preset : presets) {
        if (equals_ignore_case(name, name_of(preset))) {
            return preset;
        }
    }
    return std::nullopt;
}

bool MaterialTable::matches(std::string_view pattern, std::string_view text) {
    if (pattern.empty()) {
        return text.empty();
    }
    if (pattern[0] == '*') {
        // A run of stars is one star: a mod's "****..." would otherwise try
        // every split of the text among them (hangs).
        const std::size_t stars = pattern.find_first_not_of('*');
        const std::string_view rest = stars == std::string_view::npos
                                          ? std::string_view()
                                          : pattern.substr(stars);
        for (std::size_t i = 0; i <= text.size(); ++i) {
            if (matches(rest, text.substr(i))) {
                return true;
            }
        }
        return false;
    }
    return !text.empty() &&
           (pattern[0] == '?' || pattern[0] == text[0]) &&
           matches(pattern.substr(1), text.substr(1));
}

std::vector<std::uint8_t> MaterialTable::to_json(
    const std::optional<std::string>& comment) const {
    JsonWriter writer(true, "\n");
    writer.write_start_object();
    if (comment) {
        writer.write_string("comment", *comment);
    }
    if (default_surface) {
        writer.write_property_name("default");
        write_surface(writer, *default_surface);
    }

    std::vector<std::pair<std::string, Surface>> bank_entries;
    bank_entries.reserve(banks.size());
    for (const auto& entry : banks) {
        bank_entries.emplace_back(std::to_string(entry.first), entry.second);
    }
    section(writer, "banks", bank_entries);

    std::vector<std::pair<std::string, Surface>> texture_entries;
    texture_entries.reserve(textures.size());
    for (const auto& entry : textures) {
        texture_entries.emplace_back(
            key(entry.first.first, entry.first.second), entry.second);
    }
    section(writer, "textures", texture_entries);
    section(writer, "patterns", patterns);

    writer.write_end_object();
    std::string text = writer.take_text();
    text.push_back('\n');
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

// A value: a preset's name, or { "preset", "roughness", "specular" }.
Surface MaterialTable::entry(const retroeng::JsonItem& value) {
    if (value.kind() == JsonKind::String) {
        return Surface(preset(value));
    }

    const JsonItem& object = value.as_object();
    only(object, entry_keys);
    return Surface(preset(object.member("preset")),
                   scale(object, "roughness"), scale(object, "specular"));
}

SurfacePreset MaterialTable::preset(const retroeng::JsonItem& name) {
    const std::string text = name.as_string();
    if (const auto found = preset_of(text)) {
        return *found;
    }
    throw name.error(
        "unknown preset \"" + text +
        "\" (matte, stone, concrete, wood, metal, painted, glass, emissive, "
        "screen)");
}

// A tweak: a factor of 0 or more; 1 when absent.
float MaterialTable::scale(const retroeng::JsonItem& object,
                           std::string_view key) {
    const JsonItem* value = object.opt(key);
    if (value == nullptr) {
        return 1.0f;
    }
    const double factor = value->as_double();
    if (!(factor >= 0.0) || !std::isfinite(factor)) {
        throw value->error("\"" + std::string(key) +
                           "\" is a factor of 0 or more");
    }
    return static_cast<float>(factor);
}

}  // namespace skynet::mods
