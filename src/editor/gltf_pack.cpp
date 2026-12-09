#include "editor/gltf_pack.h"

#include <cctype>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"

namespace skynet::editor {
namespace {

using retroeng::JsonDataException;
using retroeng::JsonItem;
using retroeng::JsonKind;
using retroeng::JsonMember;

constexpr std::uint32_t magic = 0x46546C67u;
constexpr std::uint32_t version = 2;
constexpr std::uint32_t json_chunk = 0x4E4F534Au;
constexpr std::uint32_t bin_chunk = 0x004E4942u;
constexpr std::size_t align = 4;
constexpr std::size_t header_size = 12;
constexpr std::size_t chunk_header_size = 8;

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

bool ends_with_ignore_case(std::string_view text, std::string_view tail) {
    if (text.size() < tail.size()) {
        return false;
    }
    text.remove_prefix(text.size() - tail.size());
    for (std::size_t i = 0; i < tail.size(); ++i) {
        if (lower(text[i]) != lower(tail[i])) {
            return false;
        }
    }
    return true;
}

bool starts_with_ignore_case(std::string_view text, std::string_view head) {
    if (text.size() < head.size()) {
        return false;
    }
    for (std::size_t i = 0; i < head.size(); ++i) {
        if (lower(text[i]) != lower(head[i])) {
            return false;
        }
    }
    return true;
}

// std::string_view::find folding case.
std::size_t find_ignore_case(std::string_view text, std::string_view part) {
    if (part.empty()) {
        return 0;
    }
    if (part.size() > text.size()) {
        return std::string_view::npos;
    }
    for (std::size_t at = 0; at + part.size() <= text.size(); ++at) {
        std::size_t i = 0;
        while (i < part.size() && lower(text[at + i]) == lower(part[i])) {
            ++i;
        }
        if (i == part.size()) {
            return at;
        }
    }
    return std::string_view::npos;
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// Uri.UnescapeDataString: %XX byte sequences decoded, everything else as it is.
std::string percent_unescape(std::string_view uri) {
    std::string text;
    text.reserve(uri.size());
    for (std::size_t i = 0; i < uri.size(); ++i) {
        if (uri[i] == '%' && i + 2 < uri.size()) {
            const int high = hex_digit(uri[i + 1]);
            const int low = hex_digit(uri[i + 2]);
            if (high >= 0 && low >= 0) {
                text.push_back(static_cast<char>((high << 4) | low));
                i += 2;
                continue;
            }
        }
        text.push_back(uri[i]);
    }
    return text;
}

// Convert.FromBase64String: standard alphabet, whitespace skipped, padding
// required for a partial group.
std::vector<std::uint8_t> decode_base64(std::string_view text) {
    auto value_of = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') {
            return c - 'A';
        }
        if (c >= 'a' && c <= 'z') {
            return c - 'a' + 26;
        }
        if (c >= '0' && c <= '9') {
            return c - '0' + 52;
        }
        if (c == '+') {
            return 62;
        }
        if (c == '/') {
            return 63;
        }
        return -1;
    };

    std::vector<std::uint8_t> bytes;
    bytes.reserve(text.size() / 4 * 3);
    std::uint32_t bits = 0;
    int count = 0;
    int padding = 0;
    for (const char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) != 0) {
            continue;
        }
        if (c == '=') {
            ++padding;
            continue;
        }
        if (padding > 0) {
            throw std::runtime_error("a data: URI that does not decode");
        }
        const int value = value_of(c);
        if (value < 0) {
            throw std::runtime_error("a data: URI that does not decode");
        }
        bits = (bits << 6) | static_cast<std::uint32_t>(value);
        if (++count == 4) {
            bytes.push_back(static_cast<std::uint8_t>(bits >> 16));
            bytes.push_back(static_cast<std::uint8_t>(bits >> 8));
            bytes.push_back(static_cast<std::uint8_t>(bits));
            bits = 0;
            count = 0;
        }
    }
    if (count == 0) {
        if (padding != 0) {
            throw std::runtime_error("a data: URI that does not decode");
        }
        return bytes;
    }
    if (padding != 4 - count) {
        throw std::runtime_error("a data: URI that does not decode");
    }
    bits <<= 6 * static_cast<std::uint32_t>(4 - count);
    bytes.push_back(static_cast<std::uint8_t>(bits >> 16));
    if (count > 2) {
        bytes.push_back(static_cast<std::uint8_t>(bits >> 8));
    }
    return bytes;
}

// A deep copy; numbers keep their text.
JsonItem clone(const JsonItem& item) {
    switch (item.kind()) {
        case JsonKind::Null:
            return JsonItem::null();
        case JsonKind::False:
            return JsonItem::boolean(false);
        case JsonKind::True:
            return JsonItem::boolean(true);
        case JsonKind::Number:
            return JsonItem::parse(item.number_text());
        case JsonKind::String:
            return JsonItem::string_value(item.as_string());
        case JsonKind::Array: {
            JsonItem copy = JsonItem::new_array();
            for (const auto& child : item.items()) {
                copy.add(clone(*child));
            }
            return copy;
        }
        case JsonKind::Object: {
            JsonItem copy = JsonItem::new_object();
            for (const auto& member : item.members()) {
                copy.add(member.first, clone(*member.second));
            }
            return copy;
        }
    }
    return JsonItem::null();
}

// A top-level array's object items.
std::vector<const JsonItem*> objects_in(const JsonItem& json,
                                        std::string_view name) {
    std::vector<const JsonItem*> objects;
    const JsonItem* array = json[name];
    if (array == nullptr || array->kind() != JsonKind::Array) {
        return objects;
    }
    for (const auto& item : array->items()) {
        if (item->kind() == JsonKind::Object) {
            objects.push_back(item.get());
        }
    }
    return objects;
}

// The member's integer, `fallback` when absent.
int member_int(const JsonItem& object, std::string_view name, int fallback) {
    const JsonItem* member = object[name];
    if (member == nullptr || member->is_null()) {
        return fallback;
    }
    return member->as_int();
}

bool has_string_member(const JsonItem& object, std::string_view name) {
    const JsonItem* member = object[name];
    return member != nullptr && member->kind() == JsonKind::String;
}

std::string string_member(const JsonItem& object, std::string_view name) {
    return object[name]->as_string();
}

// A buffer view moved to the packed buffer 0.
JsonItem moved_view(const JsonItem& view, int start) {
    const int buffer = member_int(view, "buffer", 0);
    if (buffer < 0) {
        throw std::runtime_error("a buffer view names buffer " +
                                 std::to_string(buffer));
    }
    const int offset = member_int(view, "byteOffset", 0) + start;

    JsonItem moved = JsonItem::new_object();
    bool has_offset = false;
    bool has_buffer = false;
    for (const auto& member : view.members()) {
        if (member.first == "byteOffset") {
            moved.add(member.first, JsonItem::number(offset));
            has_offset = true;
        } else if (member.first == "buffer") {
            moved.add(member.first, JsonItem::number(0));
            has_buffer = true;
        } else {
            moved.add(member.first, clone(*member.second));
        }
    }
    if (!has_offset) {
        moved.add("byteOffset", JsonItem::number(offset));
    }
    if (!has_buffer) {
        moved.add("buffer", JsonItem::number(0));
    }
    return moved;
}

// An image by its view at the packed buffer's end.
JsonItem viewed_image(const JsonItem& image, int view, const std::string& mime) {
    JsonItem moved = JsonItem::new_object();
    bool has_view = false;
    bool has_mime = false;
    for (const auto& member : image.members()) {
        if (member.first == "uri") {
            continue;
        }
        if (member.first == "bufferView") {
            moved.add(member.first, JsonItem::number(view));
            has_view = true;
        } else if (member.first == "mimeType") {
            has_mime = !member.second->is_null();
            moved.add(member.first,
                      has_mime ? clone(*member.second)
                               : JsonItem::string_value(mime));
        } else {
            moved.add(member.first, clone(*member.second));
        }
    }
    if (!has_view) {
        moved.add("bufferView", JsonItem::number(view));
    }
    if (!has_mime) {
        moved.add("mimeType", JsonItem::string_value(mime));
    }
    return moved;
}

std::string mime_of(std::string_view uri) {
    return ends_with_ignore_case(uri, ".jpg") ||
                   ends_with_ignore_case(uri, ".jpeg") ||
                   starts_with_ignore_case(uri, "data:image/jpeg")
               ? "image/jpeg"
               : "image/png";
}

void pad(std::vector<std::uint8_t>& bytes) {
    while (bytes.size() % align != 0) {
        bytes.push_back(0);
    }
}

std::vector<std::uint8_t> read_beside(const std::filesystem::path& dir,
                                      const std::string& uri) {
    const std::filesystem::path path =
        std::filesystem::path(dir) / std::filesystem::path(uri);
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        throw std::runtime_error(uri + ": not found beside the .gltf");
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error(uri + ": not found beside the .gltf");
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(stream),
                                     std::istreambuf_iterator<char>());
}

// A URI's bytes: a data: URI decoded, else the file beside the .gltf.
std::vector<std::uint8_t> bytes_of(const std::string& uri,
                                   const GltfPack::Resolve& resolve) {
    if (!starts_with_ignore_case(uri, "data:")) {
        return resolve(percent_unescape(uri));
    }

    const std::size_t at = find_ignore_case(uri, ";base64,");
    if (at == std::string::npos) {
        throw std::runtime_error("a data: URI that is not base64");
    }
    return decode_base64(std::string_view(uri).substr(at + 8));
}

// Header, the JSON chunk (padded with spaces), the BIN chunk (padded with zeros).
std::vector<std::uint8_t> glb(const std::string& json,
                              const std::vector<std::uint8_t>& bin) {
    const std::size_t json_at = header_size + chunk_header_size;
    const std::size_t json_length = (json.size() + align - 1) & ~(align - 1);
    const std::size_t bin_at = json_at + json_length;
    const std::size_t total = bin_at + chunk_header_size + bin.size();
    std::vector<std::uint8_t> bytes(total, 0);

    auto write_u32 = [&bytes](std::size_t at, std::uint32_t value) {
        bytes[at] = static_cast<std::uint8_t>(value);
        bytes[at + 1] = static_cast<std::uint8_t>(value >> 8);
        bytes[at + 2] = static_cast<std::uint8_t>(value >> 16);
        bytes[at + 3] = static_cast<std::uint8_t>(value >> 24);
    };

    write_u32(0, magic);
    write_u32(4, version);
    write_u32(8, static_cast<std::uint32_t>(total));
    write_u32(12, static_cast<std::uint32_t>(json_length));
    write_u32(16, json_chunk);
    for (std::size_t i = 0; i < json.size(); ++i) {
        bytes[json_at + i] = static_cast<std::uint8_t>(json[i]);
    }
    for (std::size_t i = json_at + json.size(); i < bin_at; ++i) {
        bytes[i] = static_cast<std::uint8_t>(' ');
    }
    write_u32(bin_at, static_cast<std::uint32_t>(bin.size()));
    write_u32(bin_at + 4, bin_chunk);
    for (std::size_t i = 0; i < bin.size(); ++i) {
        bytes[bin_at + chunk_header_size + i] = bin[i];
    }
    return bytes;
}

}  // namespace

GltfPack::Bytes GltfPack::read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error(path.string() + ": cannot be read");
    }
    const Bytes bytes{std::istreambuf_iterator<char>(stream),
                      std::istreambuf_iterator<char>()};
    if (!ends_with_ignore_case(path.string(), ".gltf")) {
        return bytes;
    }

    const std::filesystem::path dir =
        std::filesystem::path(std::filesystem::absolute(path)).parent_path();
    return pack(bytes, [dir](const std::string& uri) {
        return read_beside(dir, uri);
    });
}

GltfPack::Bytes GltfPack::pack(const Bytes& gltf, const Resolve& resolve) {
    JsonItem json;
    try {
        // A UTF-8 byte order mark (some editors write one) is not JSON.
        std::string_view text(reinterpret_cast<const char*>(gltf.data()),
                              gltf.size());
        constexpr std::string_view bom("\xEF\xBB\xBF");
        if (text.substr(0, bom.size()) == bom) {
            text.remove_prefix(bom.size());
        }
        json = JsonItem::parse(text);
        json.as_object();
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string("not glTF JSON (") +
                                 error.what() + ")");
    }

    Bytes bin;

    // Buffers one after another; each view moved by its buffer's start.
    std::vector<int> starts;
    for (const JsonItem* buffer : objects_in(json, "buffers")) {
        pad(bin);
        starts.push_back(static_cast<int>(bin.size()));
        if (!has_string_member(*buffer, "uri")) {
            throw std::runtime_error(
                "a buffer without a URI (a .gltf has no BIN chunk)");
        }
        const Bytes data = bytes_of(string_member(*buffer, "uri"), resolve);
        bin.insert(bin.end(), data.begin(), data.end());
    }

    const JsonItem* views_item = json["bufferViews"];
    JsonItem views =
        views_item != nullptr && views_item->kind() == JsonKind::Array
            ? clone(*views_item)
            : JsonItem::new_array();

    JsonItem moved_views = JsonItem::new_array();
    for (const auto& view : views.items()) {
        if (view->kind() != JsonKind::Object) {
            moved_views.add(clone(*view));
            continue;
        }
        const int buffer = member_int(*view, "buffer", 0);
        if (buffer < 0 || buffer >= static_cast<int>(starts.size())) {
            throw std::runtime_error("a buffer view names buffer " +
                                     std::to_string(buffer));
        }
        moved_views.add(moved_view(*view, starts[static_cast<std::size_t>(buffer)]));
    }

    // Images by URI: a view each at the end.
    const JsonItem* images_item = json["images"];
    const bool has_images =
        images_item != nullptr && images_item->kind() == JsonKind::Array;
    JsonItem rebuilt_images = JsonItem::new_array();
    if (has_images) {
        for (const auto& image : images_item->items()) {
            if (image->kind() != JsonKind::Object ||
                !has_string_member(*image, "uri")) {
                rebuilt_images.add(clone(*image));
                continue;
            }

            const std::string uri = string_member(*image, "uri");
            pad(bin);
            const Bytes data = bytes_of(uri, resolve);
            JsonItem view = JsonItem::new_object();
            view.add("buffer", JsonItem::number(0));
            view.add("byteOffset", JsonItem::number(static_cast<int>(bin.size())));
            view.add("byteLength", JsonItem::number(static_cast<int>(data.size())));
            bin.insert(bin.end(), data.begin(), data.end());
            moved_views.add(std::move(view));
            rebuilt_images.add(viewed_image(
                *image, static_cast<int>(moved_views.items().size() - 1),
                mime_of(uri)));
        }
    }

    pad(bin);

    // The root with the packed views and the one buffer in place.
    JsonItem root = JsonItem::new_object();
    bool has_views = false;
    bool has_buffers = false;
    for (const auto& member : json.members()) {
        if (member.first == "bufferViews") {
            root.add(member.first, std::move(moved_views));
            has_views = true;
        } else if (member.first == "buffers") {
            JsonItem buffers = JsonItem::new_array();
            JsonItem buffer = JsonItem::new_object();
            buffer.add("byteLength",
                       JsonItem::number(static_cast<int>(bin.size())));
            buffers.add(std::move(buffer));
            root.add(member.first, std::move(buffers));
            has_buffers = true;
        } else if (member.first == "images" && has_images) {
            root.add(member.first, std::move(rebuilt_images));
        } else {
            root.add(member.first, clone(*member.second));
        }
    }
    if (!has_views) {
        root.add("bufferViews", std::move(moved_views));
    }
    if (!has_buffers) {
        JsonItem buffers = JsonItem::new_array();
        JsonItem buffer = JsonItem::new_object();
        buffer.add("byteLength", JsonItem::number(static_cast<int>(bin.size())));
        buffers.add(std::move(buffer));
        root.add("buffers", std::move(buffers));
    }

    return glb(root.to_string(), bin);
}

}  // namespace skynet::editor
