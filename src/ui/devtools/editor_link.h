#pragma once

// Port of SkyNet.Game/DevTools/EditorLink.cs: the play-test channel between
// SkyNetEdit and a game it started - one-line ASCII datagrams on 127.0.0.1.
// The editor listens (EditorLinkHost) and passes its port as --editor-link
// PORT; the game (EditorLinkClient) says "hello", the editor sends "reload"
// after writing the layers again, the game answers "reloaded" (or "failed")
// with the map.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/net/net_address.h"
#include "retroeng/net/udp_socket.h"

namespace skynet::devtools {

class EditorLink {
public:
    static constexpr const char* hello = "hello";
    static constexpr const char* reload = "reload";
    static constexpr const char* reloaded = "reloaded";
    static constexpr const char* failed = "failed";
};

/// The editor's end: a socket on a free loopback port; the game's endpoint
/// learned from its hello.
class EditorLinkHost {
public:
    EditorLinkHost();
    EditorLinkHost(const EditorLinkHost&) = delete;
    EditorLinkHost& operator=(const EditorLinkHost&) = delete;
    ~EditorLinkHost() = default;

    /// The port the game is given (--editor-link).
    int port() const { return socket_.local_port(); }

    /// A game said hello (the reloads can reach it).
    bool connected() const { return game_.has_value(); }

    /// Asks the game to reload its level; false when no game has said hello
    /// yet.
    bool send_reload();

    /// The game's lines since the last call (its hello recorded, not
    /// returned).
    std::vector<std::string> poll();

private:
    retroeng::net::UdpSocket socket_;
    std::optional<retroeng::net::IpEndpoint> game_;
};

/// The game's end (--editor-link PORT): hello on start, the editor's reloads
/// polled once a frame.
class EditorLinkClient {
public:
    explicit EditorLinkClient(int editor_port);
    EditorLinkClient(const EditorLinkClient&) = delete;
    EditorLinkClient& operator=(const EditorLinkClient&) = delete;
    ~EditorLinkClient() = default;

    /// How many reloads the editor asked for since the last call (lines from
    /// elsewhere are ignored).
    int poll_reloads();

    /// Tells the editor a line ("reloaded" or "failed" with the map).
    void send(std::string_view line);

private:
    retroeng::net::UdpSocket socket_;
    retroeng::net::IpEndpoint editor_;
};

}  // namespace skynet::devtools
