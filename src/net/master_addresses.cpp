// Port of SkyNet.Game/Net/MasterAddresses.cs.

#include "net/master_addresses.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>

#include "retroeng/net/master/master_protocol.h"

namespace skynet::net {

namespace {

std::string trim(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string lower_ascii(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

}  // namespace

bool MasterAddresses::usable(std::string_view address) {
    std::string host;
    int port = 0;
    return retroeng::net::master::protocol::try_parse_address(
        address, retroeng::net::master::protocol::default_port, host, port);
}

std::vector<std::string> MasterAddresses::from_file(const std::string& folder) {
    const std::string path = folder + "/" + file_name;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    std::ostringstream text;
    text << in.rdbuf();
    if (!in.good() && !in.eof()) {
        return {};
    }
    return parse(text.str());
}

std::vector<std::string> MasterAddresses::parse(std::string_view text) {
    std::vector<std::string> list;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }

        std::string line(text.substr(start, end - start));
        for (const char* mark : {"#", "//"}) {
            const std::size_t at = line.find(mark);
            if (at != std::string::npos) {
                line.erase(at);
            }
        }

        line = trim(line);
        if (usable(line)) {
            const std::string key = lower_ascii(line);
            const bool seen =
                std::any_of(list.begin(), list.end(),
                            [&](const std::string& existing) {
                                return lower_ascii(existing) == key;
                            });
            if (!seen) {
                list.push_back(line);
            }
        }

        if (end == text.size()) {
            break;
        }
        start = end + 1;
    }
    return list;
}

std::optional<std::string> MasterAddresses::pick(std::string_view explicitly,
                                                 std::string_view settings,
                                                 const std::string& folder) {
    if (usable(explicitly)) {
        return trim(explicitly);
    }

    if (usable(settings)) {
        return trim(settings);
    }

    const std::vector<std::string> file = from_file(folder);
    if (!file.empty()) {
        return file.front();
    }
    return std::nullopt;
}

}  // namespace skynet::net
