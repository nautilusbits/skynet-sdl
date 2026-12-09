// Port of SkyNet.Game/Net/BanList.cs.

#include "net/ban_list.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

#include "retroeng/core/json.h"

namespace skynet::net {

namespace {

std::string utc_now() {
    const std::time_t now =
        std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm parts{};
#ifdef _WIN32
    gmtime_s(&parts, &now);
#else
    gmtime_r(&now, &parts);
#endif
    char text[32];
    std::snprintf(text, sizeof text, "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  parts.tm_year + 1900, parts.tm_mon + 1, parts.tm_mday,
                  parts.tm_hour, parts.tm_min, parts.tm_sec);
    return text;
}

std::string trimmed(std::string text) {
    while (!text.empty() &&
           (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' ||
            text.back() == '\n')) {
        text.pop_back();
    }
    std::size_t begin = 0;
    while (begin < text.size() &&
           (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r' ||
            text[begin] == '\n')) {
        ++begin;
    }
    return text.substr(begin);
}

bool same(const BanEntry& entry, const IpAddress& address) {
    IpAddress parsed;
    return IpAddress::try_parse(entry.address, parsed) && parsed == address;
}

std::string member_string(const retroeng::JsonItem& value,
                          std::string_view name) {
    const retroeng::JsonItem* member = value.opt(name);
    return member ? member->as_string() : std::string();
}

}  // namespace

BanList BanList::load(std::string_view path) {
    BanList list{std::string(path)};
    if (!list.path_ || !std::filesystem::exists(*list.path_)) {
        return list;
    }

    std::ifstream file(*list.path_, std::ios::binary);
    if (!file) {
        return list;
    }
    const std::string text((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
    const retroeng::JsonItem root =
        retroeng::JsonItem::parse(text, true).as_object();
    for (const retroeng::JsonPtr& item : root.member("bans").as_array().items()) {
        const retroeng::JsonItem& entry = item->as_object();
        const std::string address = trimmed(entry.member("address").as_string());
        IpAddress parsed;
        if (!IpAddress::try_parse(address, parsed)) {
            throw entry.member("address").error(
                "expected an IP address, found \"" + address + "\"");
        }

        list.bans_.push_back(BanEntry{address, member_string(entry, "name"),
                                      member_string(entry, "reason"),
                                      member_string(entry, "when")});
    }

    return list;
}

bool BanList::is_banned(const IpAddress& address) const {
    return find(address).has_value();
}

std::optional<BanEntry> BanList::find(const IpAddress& address) const {
    for (const BanEntry& entry : bans_) {
        if (same(entry, address)) {
            return entry;
        }
    }
    return std::nullopt;
}

BanEntry BanList::add(const IpAddress& address, std::string name,
                      std::string reason) {
    if (const std::optional<BanEntry> known = find(address)) {
        return *known;
    }

    BanEntry entry{address.text(), std::move(name), std::move(reason),
                   utc_now()};
    bans_.push_back(entry);
    save();
    return entry;
}

bool BanList::remove(const IpAddress& address) {
    const auto first = std::remove_if(
        bans_.begin(), bans_.end(),
        [&](const BanEntry& entry) { return same(entry, address); });
    if (first == bans_.end()) {
        return false;
    }

    bans_.erase(first, bans_.end());
    save();
    return true;
}

void BanList::save() const {
    if (!path_) {
        return;
    }

    retroeng::JsonItem entries = retroeng::JsonItem::new_array();
    for (const BanEntry& entry : bans_) {
        retroeng::JsonItem item = retroeng::JsonItem::new_object();
        item.add("address", entry.address)
            .add("name", entry.name)
            .add("reason", entry.reason)
            .add("when", entry.when);
        entries.add(std::move(item));
    }

    retroeng::JsonItem root = retroeng::JsonItem::new_object();
    root.add("bans", std::move(entries));
    retroeng::JsonWriter writer(true);
    root.write_to(writer);

    const std::filesystem::path target(*path_);
    std::error_code ignored;
    const std::filesystem::path folder = target.parent_path();
    if (!folder.empty()) {
        std::filesystem::create_directories(folder, ignored);
    }

    std::string text = writer.take_text();
    text += "\n";
    const std::filesystem::path temporary = target.string() + ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
    }

    std::filesystem::rename(temporary, target, ignored);
    if (ignored) {
        std::filesystem::remove(target, ignored);
        std::filesystem::rename(temporary, target, ignored);
    }
}

}  // namespace skynet::net
