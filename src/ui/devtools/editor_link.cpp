// Port of SkyNet.Game/DevTools/EditorLink.cs.

#include "ui/devtools/editor_link.h"

#include <cctype>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace skynet::devtools {

namespace {

using retroeng::net::ByteSpan;
using retroeng::net::IpAddress;
using retroeng::net::IpEndpoint;
using retroeng::net::UdpSocket;

constexpr std::size_t max_datagram = 512;

/// A loopback socket on a free port.
bool open_loopback(UdpSocket& socket) {
    if (!retroeng::net::network_ready()) {
        return false;
    }
    return socket.open() && socket.bind(IpEndpoint{IpAddress::loopback(), 0});
}

ByteSpan bytes_of(std::string_view text) {
    return ByteSpan{reinterpret_cast<const std::uint8_t*>(text.data()),
                    text.size()};
}

std::string trim(std::string text) {
    std::size_t begin = 0;
    while (begin < text.size() &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

/// The datagrams waiting on the socket, without blocking.
std::vector<std::pair<std::string, IpEndpoint>> drain(UdpSocket& socket) {
    std::vector<std::pair<std::string, IpEndpoint>> got;
    std::uint8_t buffer[max_datagram];
    while (socket.available() > 0) {
        IpEndpoint from;
        std::size_t size = 0;
        if (!socket.receive_from(from, buffer, sizeof(buffer), size)) {
            // A port that went away (Windows reports the last send's ICMP
            // here): nothing more to read.
            break;
        }
        got.emplace_back(
            trim(std::string(reinterpret_cast<const char*>(buffer), size)),
            from);
    }
    return got;
}

}  // namespace

EditorLinkHost::EditorLinkHost() { open_loopback(socket_); }

bool EditorLinkHost::send_reload() {
    if (!game_) {
        return false;
    }
    socket_.send_to(*game_, bytes_of(EditorLink::reload));
    return true;
}

std::vector<std::string> EditorLinkHost::poll() {
    std::vector<std::string> lines;
    for (const auto& received : drain(socket_)) {
        if (received.first == EditorLink::hello) {
            game_ = received.second;
        } else {
            lines.push_back(received.first);
        }
    }
    return lines;
}

EditorLinkClient::EditorLinkClient(int editor_port)
    : editor_(IpAddress::loopback(),
              static_cast<std::uint16_t>(editor_port)) {
    open_loopback(socket_);
    send(EditorLink::hello);
}

int EditorLinkClient::poll_reloads() {
    int reloads = 0;
    for (const auto& received : drain(socket_)) {
        if (received.first == EditorLink::reload &&
            received.second.port == editor_.port &&
            received.second.address.is_loopback()) {
            ++reloads;
        }
    }
    return reloads;
}

void EditorLinkClient::send(std::string_view line) {
    // A failed send is ignored: the editor is gone, the game plays on.
    socket_.send_to(editor_, bytes_of(line));
}

}  // namespace skynet::devtools
