// Port of the C# DmMasterTests.cs and the master parts of ConfigSampleTests.cs
// (docs/multiplayer.md "Master server"), all on 127.0.0.1 with ephemeral
// ports: a public dedicated server listed and joined through the introduction,
// the join screen's INTERNET tab and PASSWORD box, the host screen's PUBLIC,
// SERVER STATUS's YES / NO; skynet-master's master.json, command line and
// console; the tracked samples.

#include "support/test_support.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "retroeng/core/sha256.h"
#include "retroeng/net/master/master_announcer.h"
#include "retroeng/net/master/master_browser.h"
#include "retroeng/net/master/master_server.h"
#include "retroeng/net/net_endpoint.h"
#include "retroeng/net/net_writer.h"
#include "retroeng/net/udp_socket.h"
#include "retroeng/net/udp_transport.h"
#include "formats/game_data.h"
#include "master/master_console.h"
#include "master/master_options.h"
#include "master/master_settings.h"
#include "net/dm_client.h"
#include "net/dm_dedicated.h"
#include "net/dm_host.h"
#include "net/dm_protocol.h"
#include "net/dm_run_options.h"
#include "net/dm_server.h"
#include "net/master_addresses.h"
#include "net/server_config.h"
#include "settings/menu_settings.h"
#include "ui/menu/menu_actions.h"
#include "ui/menu/menu_frame.h"
#include "ui/menu/menu_input.h"
#include "ui/menu/menu_system.h"
#include "ui/menu/net_screens.h"
#include "ui/menu/screens.h"
#include "ui/menu/server_status_screen.h"

namespace skynet_tests {

namespace {

namespace fs = std::filesystem;
namespace mnet = retroeng::net;
namespace master = retroeng::net::master;
using skynet::menu::MenuContext;
using skynet::menu::MenuFrame;
using skynet::menu::MenuInput;
using skynet::menu::MenuSystem;
using skynet::net::DmProtocol;
using skynet::settings::MenuSettings;

const MenuFrame frame(1280, 800);
/// Seconds a step of a test may wait for the network.
constexpr double network_wait = 15.0;

MenuInput accept_input() {
    MenuInput input;
    input.accept = true;
    return input;
}

MenuInput back_input() {
    MenuInput input;
    input.back = true;
    return input;
}

/// The installed game's own data, when SKYNET_TEST_DATA names its folder
/// (C#'s BehaviourDataFact; skipped otherwise).
std::string data_folder() {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    const bool found = _dupenv_s(&value, &length, "SKYNET_TEST_DATA") == 0 &&
                       value != nullptr;
    const std::string dir = found ? value : std::string();
    std::free(value);
    return dir;
#else
    const char* value = std::getenv("SKYNET_TEST_DATA");
    return value != nullptr ? value : std::string();
#endif
}

/// The menus' network wishes: the games START asked for.
class NetRecorder final : public skynet::menu::MenuActions {
public:
    void start_game(skynet::formats::GameKind, int,
                    const skynet::campaign::Pilot&) override {}
    void begin_mission() override {}
    void resume() override {}
    void restart_mission() override {}
    void quit_to_title() override {}
    void quit() override {}
    void load_game(int) override {}
    bool save_game(int) override { return false; }
    void settings_changed(const MenuSettings&) override {}
    void sound(std::string_view) override {}
    std::optional<std::string> start_net_game(
        const skynet::net::DmRunOptions& options) override {
        started.push_back(options);
        return std::nullopt;
    }
    void stop_dedicated() override { ++stopped; }

    std::vector<skynet::net::DmRunOptions> started;
    int stopped = 0;
};

/// The test's clock and everything polled on it, owned until the end.
class Rig {
public:
    Rig() : start_(std::chrono::steady_clock::now()) {}

    double now() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                             start_)
            .count();
    }

    /// A master on 127.0.0.1, any free port.
    master::MasterServer& master() {
        master::MasterConfig config;
        config.bind = mnet::IpAddress::loopback();
        config.port = 0;
        std::string error;
        masters_.push_back(master::MasterServer::start(config, error));
        CHECK(masters_.back() != nullptr);
        master::MasterServer* m = masters_.back().get();
        pollers_.push_back([m](double now) { m->poll(now); });
        return *m;
    }

    std::string address(const master::MasterServer& m) const {
        return "127.0.0.1:" + std::to_string(m.port());
    }

    /// A game server on 127.0.0.1 announcing `info` to `m`; its game port.
    int announce(master::MasterServer& m, const master::ServerInfo& info) {
        const mnet::IpAddress loopback = mnet::IpAddress::loopback();
        std::unique_ptr<mnet::UdpTransport> owned =
            mnet::UdpTransport::listen(0, DmProtocol::app_key, 4, &loopback);
        CHECK(owned != nullptr);
        mnet::UdpTransport& t = *owned;
        const int port = t.local_port();
        auto announcer = std::make_shared<master::MasterAnnouncer>(
            t, "127.0.0.1", m.port(), [info] { return info; }, &loopback);
        auto responder = std::make_shared<master::InfoResponder>(
            t, [info] { return info; });
        t.enable_unconnected(false);
        t.unconnected = [this, announcer, responder](const mnet::IpEndpoint& from,
                                                     mnet::ByteSpan data) {
            if (!announcer->handle(from, data)) {
                responder->handle(from, data, now());
            }
        };
        endpoints_.push_back(std::make_unique<mnet::NetEndpoint>(std::move(owned)));
        mnet::NetEndpoint* ep = endpoints_.back().get();
        pollers_.push_back([ep, announcer](double now) {
            ep->poll();
            announcer->poll(now);
        });
        run([announcer] {
            return announcer->state() == master::MasterEntryState::Listed;
        });
        return port;
    }

    void add(std::function<void(double)> poller) {
        pollers_.push_back(std::move(poller));
    }

    /// Polls everything until `done`; false (and a failure) after the wait.
    bool run(const std::function<bool()>& done, double seconds = network_wait) {
        const double until = now() + seconds;
        while (!done()) {
            if (now() >= until) {
                FAIL_CHECK("timed out");
                return false;
            }
            const double t = now();
            const std::vector<std::function<void(double)>> due = pollers_;
            for (const auto& p : due) {
                p(t);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return true;
    }

private:
    std::chrono::steady_clock::time_point start_;
    std::vector<std::unique_ptr<master::MasterServer>> masters_;
    std::vector<std::unique_ptr<mnet::NetEndpoint>> endpoints_;
    /// Last: they go first, before what they poll.
    std::vector<std::function<void(double)>> pollers_;
};

// ---- with the game's data ----

skynet::net::ServerConfig public_server(const std::string& master_address) {
    const std::string json =
        R"({ "name": "PUBLIC TEST", "port": 0, "bind": "127.0.0.1",
             "discovery": false, "log_file": "", "ban_file": "",
             "public": true, "master": ")" +
        master_address +
        R"(", "password": "sesame", "idle_kick_seconds": 0,
             "rotation": [ { "map": "MAP.605", "time": 0 } ] })";
    return skynet::net::ServerConfig::parse(skynet::formats::ByteSpan{
        reinterpret_cast<const std::uint8_t*>(json.data()), json.size()});
}

void test_public_dedicated_listed_and_joined() {
    const std::string dir = data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    CHECK(data != nullptr);
    if (!data) {
        return;
    }

    Rig rig;
    master::MasterServer& m = rig.master();
    std::string error;
    std::unique_ptr<skynet::net::DmDedicated> server =
        skynet::net::DmDedicated::start(*data, public_server(rig.address(m)),
                                        &error);
    CHECK(server != nullptr);
    if (!server) {
        return;
    }
    skynet::net::DmDedicated* s = server.get();
    double last = rig.now();
    bool serving = true;
    rig.add([s, &last, &serving](double now) {
        if (serving) {
            s->update(now - last);
        }
        last = now;
    });
    rig.run([s] {
        const master::MasterAnnouncer* a = s->host().master();
        return a != nullptr && a->state() == master::MasterEntryState::Listed;
    });
    bool said = false;
    for (const std::string& line : s->lines()) {
        said = said || line.find("listed as 127.0.0.1:") != std::string::npos;
    }
    CHECK(said);

    // The INTERNET list of this game and build: the server, its ping, its lock.
    std::unique_ptr<master::MasterBrowser> browser = master::MasterBrowser::start(
        rig.address(m), DmProtocol::game_id(data->game()), DmProtocol::version);
    CHECK(browser != nullptr);
    if (!browser) {
        return;
    }
    master::MasterBrowser* b = browser.get();
    rig.add([b](double now) { b->poll(now); });
    rig.run([b] {
        return b->servers().size() == 1 && b->servers()[0].ping_ms.has_value();
    });
    if (b->servers().size() != 1) {
        return;
    }
    const master::BrowsedServer entry = b->servers()[0];
    CHECK_EQ(std::string("PUBLIC TEST"), entry.info.name);
    CHECK_EQ(std::string("MAP.605"), entry.info.map);
    CHECK(entry.info.password);
    CHECK_EQ(s->port(), static_cast<int>(entry.address.port));

    // Joined through the introduction, with the password.
    skynet::net::DmRunOptions o;
    o.join_host = entry.address.address.text();
    o.port = entry.address.port;
    o.name = "ALPHA";
    o.password = "sesame";
    o.master = rig.address(m);
    o.introduce = true;
    std::unique_ptr<mnet::NetTransport> transport =
        skynet::net::client_transport(o);
    CHECK(transport != nullptr);
    if (!transport) {
        return;
    }
    auto* udp = dynamic_cast<mnet::UdpTransport*>(transport.get());
    mnet::NetEndpoint endpoint(std::move(transport));
    skynet::net::DmClient client(endpoint, "ALPHA", skynet::net::DmClass::Human,
                                 o.password);
    client.welcomed = [&client] { client.report_level_ready(); };
    rig.add([&client](double) { client.update(0.01); });
    rig.run([&] { return client.active() && s->server().humans() == 1; });
    CHECK_EQ(1, m.introductions());
    CHECK((udp != nullptr && udp->direct_fallbacks() == 0));

    // The ping answer has the player now; the master hears the next heartbeat.
    b->refresh();
    rig.run([b] {
        return b->servers().size() == 1 && b->servers()[0].info.players == 1;
    });

    // The stop says goodbye: the list is empty at once.
    s->stop("test over");
    serving = false;
    server.reset();
    rig.run([&m] { return m.listed() == 0; });
}

void test_server_status_asks_before_back() {
    const std::string dir = data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    if (!data) {
        return;
    }

    const std::string json =
        R"({ "name": "STATUS", "port": 0, "bind": "127.0.0.1",
             "discovery": false, "log_file": "", "ban_file": "",
             "rotation": [ "MAP.605" ] })";
    std::string error;
    std::unique_ptr<skynet::net::DmDedicated> server =
        skynet::net::DmDedicated::start(
            *data,
            skynet::net::ServerConfig::parse(skynet::formats::ByteSpan{
                reinterpret_cast<const std::uint8_t*>(json.data()),
                json.size()}),
            &error);
    CHECK(server != nullptr);
    if (!server) {
        return;
    }

    NetRecorder log;
    MenuSettings settings;
    MenuSystem menu(log, settings, MenuContext{});
    menu.open_title();
    auto* status = new skynet::menu::ServerStatusScreen(std::move(server));
    menu.push(status);
    menu.update(back_input(), frame);
    auto* box = dynamic_cast<skynet::menu::ConfirmBox*>(menu.current());
    CHECK(box != nullptr);
    if (box == nullptr) {
        return;
    }
    CHECK_EQ(std::string("STOP THE SERVER?"), box->caption().value_or(""));

    // The server runs on under the box; NO goes back to the status.
    const double before = status->server().uptime();
    menu.update(MenuInput{}, frame, 0.1f);
    CHECK(status->server().uptime() > before);
    box->select("no");
    menu.update(accept_input(), frame);
    CHECK(menu.current() == status);
    CHECK(!status->server().stopped());

    // YES stops it and leaves the status screen.
    menu.update(back_input(), frame);
    menu.current()->select("yes");
    menu.update(accept_input(), frame);
    CHECK_EQ(1, log.stopped);
    CHECK(dynamic_cast<skynet::menu::ServerStatusScreen*>(menu.current()) ==
          nullptr);
    CHECK(dynamic_cast<skynet::menu::ConfirmBox*>(menu.current()) == nullptr);
}

// ---- the menus (no game data needed) ----

MenuContext net_context(std::optional<std::string> master_address) {
    MenuContext context;
    context.net_levels = [] {
        return std::vector<skynet::formats::NetLevel>{
            skynet::formats::NetLevelList::default_level(605)};
    };
    context.lan_browser = [] {
        return std::unique_ptr<retroeng::net::DiscoveryBrowser>();
    };
    context.master_address = [master_address] { return master_address; };
    return context;
}

void to_multiplayer(MenuSystem& menu) {
    menu.open_title();
    menu.update(accept_input(), frame);
    menu.current()->select("multi");
    menu.update(accept_input(), frame);
}

master::ServerInfo info(std::string name, std::string map, int protocol,
                        int players, int bots, bool password) {
    master::ServerInfo i;
    i.game_id = "skynet";
    i.protocol = protocol;
    i.name = std::move(name);
    i.map = std::move(map);
    i.players = players;
    i.max_players = 8;
    i.bots = bots;
    i.password = password;
    return i;
}

void test_internet_tab_lists_and_joins() {
    Rig rig;
    master::MasterServer& m = rig.master();
    const int open = rig.announce(
        m, info("OPEN GAME", "MAP.605", DmProtocol::version, 3, 1, false));
    const int locked = rig.announce(
        m, info("LOCKED GAME", "MAP.603", DmProtocol::version, 1, 0, true));
    rig.announce(m, info("OLD BUILD", "MAP.605", DmProtocol::version - 1, 0, 0,
                         false));

    NetRecorder log;
    MenuSettings settings;
    MenuSystem menu(log, settings, net_context(rig.address(m)));
    to_multiplayer(menu);
    menu.current()->select("join");
    menu.update(accept_input(), frame);
    auto* join = dynamic_cast<skynet::menu::NetJoinScreen*>(menu.current());
    CHECK(join != nullptr);
    if (join == nullptr) {
        return;
    }
    CHECK(!join->on_internet());
    join->select("tabinternet");
    menu.update(accept_input(), frame);
    CHECK(join->on_internet());

    // Both games of this build, most players first, pinged, via the master.
    rig.add([&menu](double) { menu.update(MenuInput{}, frame, 0.02f); });
    rig.run([join] {
        if (join->games().size() != 2) {
            return false;
        }
        for (const skynet::menu::JoinRow& g : join->games()) {
            if (!g.ping_ms) {
                return false;
            }
        }
        return true;
    });
    if (join->games().size() != 2) {
        return;
    }
    CHECK_EQ(std::string("OPEN GAME"), join->games()[0].name);
    CHECK_EQ(std::string("LOCKED GAME"), join->games()[1].name);
    CHECK(!join->games()[0].password);
    CHECK(join->games()[1].password);
    CHECK((join->games()[0].via_master && join->games()[1].via_master));
    CHECK_EQ(std::string("2 GAMES ON THE MASTER SERVER"), join->status());

    // A passworded game wants the PASSWORD box first.
    join->select("game1");
    menu.update(accept_input(), frame);
    CHECK_EQ(std::string("THIS GAME NEEDS A PASSWORD"),
             menu.toast().value_or(""));
    CHECK((join->highlighted() != nullptr &&
           join->highlighted()->id() == "password"));
    MenuInput typed;
    typed.typed = "Se Same";
    menu.update(typed, frame);
    join->select("game1");
    menu.update(accept_input(), frame);
    CHECK_EQ(std::size_t{1}, log.started.size());
    if (log.started.size() != 1) {
        return;
    }
    const skynet::net::DmRunOptions& o = log.started[0];
    CHECK_EQ(std::string("127.0.0.1"), o.join_host.value_or(""));
    CHECK_EQ(locked, o.port);
    CHECK_EQ(std::string("Se Same"), o.password.value_or(""));
    CHECK(o.introduce);
    CHECK_EQ(rig.address(m), o.master.value_or(""));
    CHECK(join->status().rfind("CONNECTING TO 127.0.0.1:", 0) == 0);
    CHECK(open != o.port);
}

void test_no_master_says_so() {
    NetRecorder log;
    MenuSettings settings;
    MenuSystem menu(log, settings, net_context(std::nullopt));
    to_multiplayer(menu);
    CHECK_EQ(std::string(), menu.settings().net.master);
    CHECK(!skynet::settings::NetMenuSettings::master_set(""));
    menu.current()->select("join");
    menu.update(accept_input(), frame);
    auto* join = dynamic_cast<skynet::menu::NetJoinScreen*>(menu.current());
    CHECK(join != nullptr);
    if (join == nullptr) {
        return;
    }
    join->show_tab(true);
    CHECK_EQ(std::string("NO MASTER SERVER SET"), join->status());
    CHECK_EQ(std::string(
                 "SET NET.MASTER IN THE SETTINGS OR A MASTERS.TXT BESIDE THE GAME"),
             menu.toast().value_or(""));
    CHECK(join->games().empty());
}

void test_public_needs_a_master() {
    NetRecorder log;
    MenuSettings settings;
    MenuSystem menu(log, settings, net_context(std::nullopt));
    to_multiplayer(menu);
    menu.update(accept_input(), frame);
    auto* host = dynamic_cast<skynet::menu::NetHostScreen*>(menu.current());
    CHECK(host != nullptr);
    if (host == nullptr) {
        return;
    }
    host->select("public");
    menu.update(accept_input(), frame);
    CHECK(host->options().public_game);
    host->select("start");
    menu.update(accept_input(), frame);
    CHECK_EQ(std::string("PUBLIC: NO MASTER SERVER SET (SETTINGS OR MASTERS.TXT)"),
             menu.toast().value_or(""));
    CHECK(log.started.empty());
    CHECK(menu.settings().net.public_game);

    // The settings file keeps the master, PUBLIC and DEDICATED.
    menu.settings().net.master = "master.example.org:27900";
    menu.settings().net.dedicated = true;
    const fs::path dir = unique_temp_dir("skynet_master_settings");
    const std::string path = (dir / "settings.json").string();
    CHECK(skynet::settings::SettingsStore::save(menu.settings(), path) ==
          skynet::settings::SaveResult::Saved);
    const MenuSettings back = skynet::settings::SettingsStore::load(path);
    CHECK_EQ(std::string("master.example.org:27900"), back.net.master);
    CHECK(back.net.public_game);
    CHECK(back.net.dedicated);
    std::error_code ec;
    fs::remove_all(dir, ec);

    // A new host screen starts from them.
    menu.update(back_input(), frame);
    menu.current()->select("new");
    menu.update(accept_input(), frame);
    auto* again = dynamic_cast<skynet::menu::NetHostScreen*>(menu.current());
    CHECK(again != nullptr);
    if (again == nullptr) {
        return;
    }
    CHECK(again->options().dedicated);
    CHECK_EQ(std::string("master.example.org:27900"),
             again->options().master.value_or(""));
}

void test_master_address_order() {
    using skynet::net::MasterAddresses;
    const std::vector<std::string> parsed = MasterAddresses::parse(
        "# shipped masters\r\nmaster.example.org   # the main one\n\n// a "
        "spare\nbackup.example.org:27901\nnot a host:0\nmaster.example.org\n");
    CHECK((parsed == std::vector<std::string>{"master.example.org",
                                              "backup.example.org:27901"}));

    const fs::path dir = unique_temp_dir("skynet_masters");
    const std::string folder = dir.string();
    CHECK(!MasterAddresses::pick("", "", folder).has_value());
    std::ofstream(dir / MasterAddresses::file_name) << "master.example.org:27900\n";
    CHECK_EQ(std::string("master.example.org:27900"),
             MasterAddresses::pick("", "", folder).value_or(""));
    CHECK_EQ(std::string("settings.example.org"),
             MasterAddresses::pick("", "settings.example.org", folder)
                 .value_or(""));
    CHECK_EQ(std::string("cli.example.org:1"),
             MasterAddresses::pick("cli.example.org:1", "settings.example.org",
                                   folder)
                 .value_or(""));
    std::error_code ec;
    fs::remove_all(dir, ec);
}

void test_lan_reply_password_flag() {
    skynet::net::DmSettings s;
    s.server_name = "X";
    s.map = 605;
    s.max_players = 8;
    const std::vector<std::uint8_t> locked =
        DmProtocol::discovery_info(s, 1, 0, 27015, true);
    const auto read = DmProtocol::read_discovery_info(
        mnet::ByteSpan{locked.data(), locked.size()});
    CHECK((read.has_value() && read->password));

    // An older build's reply ends before the flags byte.
    const std::vector<std::uint8_t> old = DmProtocol::discovery_info(s, 1, 0, 27015);
    const auto old_read = DmProtocol::read_discovery_info(
        mnet::ByteSpan{old.data(), old.size() - 1});
    CHECK((old_read.has_value() && !old_read->password));
}

// ---- skynet-master ----

std::string sample_text(const char* name) {
    const fs::path path =
        fs::path(SKYNET_TEST_SOURCE).parent_path() / "assets" / "config" / name;
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

void test_master_sample_is_the_defaults() {
    using skynet::master::MasterSettings;
    const fs::path path = fs::path(SKYNET_TEST_SOURCE).parent_path() / "assets" /
                          "config" / "master.sample.json";
    const skynet::master::MasterFile file = MasterSettings::load(path.string());
    const master::MasterConfig d;
    const master::MasterConfig& c = file.config;
    CHECK(!c.bind.has_value());
    CHECK_EQ(d.port, c.port);
    CHECK_EQ(d.max_servers, c.max_servers);
    CHECK_EQ(d.max_servers_per_address, c.max_servers_per_address);
    CHECK_EQ(d.heartbeat_seconds, c.heartbeat_seconds);
    CHECK_EQ(d.missed_beats, c.missed_beats);
    CHECK_EQ(d.challenge_seconds, c.challenge_seconds);
    CHECK_EQ(d.query_rate, c.query_rate);
    CHECK_EQ(d.query_burst, c.query_burst);
    CHECK_EQ(d.heartbeat_rate, c.heartbeat_rate);
    CHECK_EQ(d.heartbeat_burst, c.heartbeat_burst);
    CHECK_EQ(d.introduce_rate, c.introduce_rate);
    CHECK_EQ(d.introduce_burst, c.introduce_burst);
    CHECK(c.games.empty());
    CHECK_EQ(std::string(), file.log_file);

    const std::string text = sample_text("master.sample.json");
    for (const char* key : MasterSettings::keys()) {
        CHECK(text.find("\"" + std::string(key) + "\"") != std::string::npos);
    }
}

void test_masters_sample_lists_none() {
    const std::string text = sample_text("masters.sample.txt");
    CHECK(!text.empty());
    CHECK(skynet::net::MasterAddresses::parse(text).empty());
    CHECK(text.find("master.example.org") != std::string::npos);
}

void test_master_settings() {
    using skynet::master::MasterSettings;
    const skynet::master::MasterFile file = MasterSettings::parse(R"({
        // a comment
        "bind": "127.0.0.1", "port": 0, "games": ["skynet", "shock"],
        "heartbeat_seconds": 30, "query_rate": 0.5, "log_file": " logs/m.log ",
    })");
    CHECK((file.config.bind.has_value() &&
           *file.config.bind == mnet::IpAddress::loopback()));
    CHECK_EQ(0, file.config.port);
    CHECK((file.config.games == std::vector<std::string>{"skynet", "shock"}));
    CHECK_EQ(30.0, file.config.heartbeat_seconds);
    CHECK_EQ(0.5, file.config.query_rate);
    CHECK_EQ(std::string("logs/m.log"), file.log_file);
    CHECK(!MasterSettings::parse(R"({ "bind": " " })").config.bind.has_value());

    // An unknown key or a wrong value says where.
    const auto error_of = [](const char* json) {
        try {
            MasterSettings::parse(json);
        } catch (const retroeng::JsonDataException& e) {
            return std::string(e.what());
        }
        return std::string();
    };
    CHECK(error_of(R"({ "prot": 1 })").find("unknown key \"prot\"") !=
          std::string::npos);
    CHECK(error_of(R"({ "bind": "localhost" })").find("expected an IP address") !=
          std::string::npos);
    CHECK(error_of(R"({ "games": ["SkyNET"] })").find("a game id") !=
          std::string::npos);
    CHECK(error_of(R"({ "heartbeat_seconds": 5 })").find("expected 10-3600") !=
          std::string::npos);
    CHECK(!error_of(R"({ "port": 70000 })").empty());

    // A relative log file is beside the config; a missing config is an error.
    const fs::path dir = unique_temp_dir("skynet_master_json");
    std::ofstream(dir / "master.json") << R"({ "log_file": "logs/master.log" })";
    const skynet::master::MasterFile loaded =
        MasterSettings::load((dir / "master.json").string());
    CHECK(fs::path(loaded.log_file) ==
          (dir / "logs" / "master.log").lexically_normal());
    CHECK_THROWS(MasterSettings::load((dir / "none.json").string()));
    std::error_code ec;
    fs::remove_all(dir, ec);
}

void test_master_command_line() {
    using skynet::master::MasterOptions;
    using skynet::master::OptionsVerdict;
    MasterOptions o;
    std::string error;
    CHECK(MasterOptions::parse({"--config", "m.json", "--port=0", "--bind",
                                "127.0.0.1", "--quit-after", "2.5"},
                               o, error) == OptionsVerdict::Run);
    CHECK_EQ(std::string("m.json"), o.config.value_or(""));
    CHECK_EQ(0, o.port.value_or(-1));
    CHECK((o.bind.has_value() && *o.bind == mnet::IpAddress::loopback()));
    CHECK_EQ(2.5, o.quit_after);

    MasterOptions help;
    CHECK(MasterOptions::parse({"--help"}, help, error) == OptionsVerdict::Help);
    // --help lists every option on a line of its own, with what it does.
    const std::string text = MasterOptions::help;
    for (const char* option :
         {"\n  --config ", "\n  --port ", "\n  --bind ", "\n  --quit-after ",
          "\n  --help "}) {
        INFO(option);
        CHECK(text.find(option) != std::string::npos);
    }
    for (const std::vector<std::string>& bad :
         {std::vector<std::string>{"--port", "65536"},
          std::vector<std::string>{"--port", "-1"},
          std::vector<std::string>{"--bind", "example.org"},
          std::vector<std::string>{"--quit-after", "-1"},
          std::vector<std::string>{"--map"}}) {
        MasterOptions b;
        std::string why;
        CHECK(MasterOptions::parse(bad, b, why) == OptionsVerdict::Bad);
        CHECK(!why.empty());
    }
}

void test_master_console() {
    using skynet::master::ConsoleAction;
    using skynet::master::MasterConsole;
    Rig rig;
    master::MasterServer& m = rig.master();
    rig.announce(m, info("LOCKED GAME", "MAP.603", DmProtocol::version, 1, 2, true));

    const auto status = MasterConsole::answer(m, " Status ", 3725.0);
    CHECK_EQ(std::size_t{1}, status.lines.size());
    CHECK(status.action == ConsoleAction::Continue);
    CHECK((!status.lines.empty() &&
           status.lines[0].rfind("1 listed, 0 being checked, ", 0) == 0 &&
           status.lines[0].find("up 01:02:05") != std::string::npos));

    const auto list = MasterConsole::answer(m, "list", 0.0);
    CHECK_EQ(std::size_t{1}, list.lines.size());
    const std::string row = list.lines.empty() ? "" : list.lines[0];
    CHECK(row.rfind("skynet/" + std::to_string(DmProtocol::version) +
                        " 127.0.0.1:",
                    0) == 0);
    CHECK(row.find("'LOCKED GAME' MAP.603 1/8 +2 bots password") !=
          std::string::npos);

    CHECK(MasterConsole::answer(m, "QUIT", 0.0).action == ConsoleAction::Stop);
    CHECK(MasterConsole::answer(m, "exit", 0.0).action == ConsoleAction::Stop);
    CHECK(MasterConsole::answer(m, "", 0.0).lines.empty());
    const auto help = MasterConsole::answer(m, "what", 0.0);
    CHECK((!help.lines.empty() &&
           help.lines[0] == "commands: status, list, quit"));
}

// ---- NAT punch orders ----

/// A loopback socket a test plays a master, a stranger or a punch target with.
struct Probe {
    mnet::UdpSocket socket;
    mnet::IpEndpoint at;
    /// The datagram hears() matched last.
    std::vector<std::uint8_t> heard;

    bool open() {
        const mnet::IpAddress loop = mnet::IpAddress::loopback();
        if (!socket.open() || !socket.bind(mnet::IpEndpoint{loop, 0})) {
            return false;
        }
        at = mnet::IpEndpoint{loop,
                              static_cast<std::uint16_t>(socket.local_port())};
        return true;
    }

    /// Whether a datagram starting with `lead` (two bytes; the transport's
    /// 0x9E + type, or the unconnected 0x9D + 'R') comes while `tick` runs.
    bool hears(const std::function<void()>& tick, std::uint8_t first,
               std::uint8_t second, double seconds) {
        std::vector<std::uint8_t> buffer(2048);
        const auto until =
            std::chrono::steady_clock::now() +
            std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(seconds));
        while (std::chrono::steady_clock::now() < until) {
            tick();
            mnet::IpEndpoint from;
            std::size_t size = 0;
            while (socket.receive_from(from, buffer.data(), buffer.size(),
                                       size)) {
                if (size >= 2 && buffer[0] == first && buffer[1] == second) {
                    heard.assign(buffer.begin(), buffer.begin() + size);
                    return true;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }
};

/// The transport's envelope bytes (udp_transport.cpp).
constexpr std::uint8_t unconnected_envelope = 0x9D;
constexpr std::uint8_t connected_envelope = 0x9E;
constexpr std::uint8_t nat_ping = 0x09;
/// "RNT2" kind 2: punch at an address (master_protocol.h NatMsg).
constexpr std::uint8_t nat_introduction = 2;
/// Bytes of an introduction's MAC (engine docs/multiplayer.md "RNT2").
constexpr std::size_t intro_mac_bytes = 16;
/// Where a heartbeat's instance starts: envelope, "RMS3", kind.
constexpr std::size_t heartbeat_instance_at = 6;

/// HMAC-SHA-256 (RFC 2104) of `data` under `key` (at most a block), cut to
/// an introduction's MAC.
std::array<std::uint8_t, intro_mac_bytes> intro_mac(
    const master::protocol::Ticket& key, mnet::ByteSpan data) {
    constexpr std::size_t block = 64;
    std::array<std::uint8_t, block> inner_pad{};
    std::array<std::uint8_t, block> outer_pad{};
    for (std::size_t i = 0; i < block; ++i) {
        const std::uint8_t k = i < key.size() ? key[i] : 0;
        inner_pad[i] = static_cast<std::uint8_t>(k ^ 0x36u);
        outer_pad[i] = static_cast<std::uint8_t>(k ^ 0x5Cu);
    }

    retroeng::Sha256 inner;
    inner.update(inner_pad.data(), inner_pad.size());
    inner.update(data.data, data.size);
    const retroeng::Sha256Digest inner_digest = inner.finish();
    retroeng::Sha256 outer;
    outer.update(outer_pad.data(), outer_pad.size());
    outer.update(inner_digest.bytes, sizeof(inner_digest.bytes));
    const retroeng::Sha256Digest digest = outer.finish();

    std::array<std::uint8_t, intro_mac_bytes> mac{};
    std::copy(digest.bytes, digest.bytes + mac.size(), mac.begin());
    return mac;
}

/// The master's ack of `heartbeat` (as heard, envelope first): listed,
/// with `ticket`, echoing the heartbeat's instance and nonce (its last
/// bytes).
void send_ack(Probe& from, const mnet::IpEndpoint& to,
              const std::vector<std::uint8_t>& heartbeat,
              const master::protocol::Ticket& ticket) {
    const std::size_t nonce_at =
        heartbeat.size() - master::protocol::nonce_length;
    mnet::NetWriter ack;
    ack.u8(unconnected_envelope)
        .bytes(mnet::ByteSpan{reinterpret_cast<const std::uint8_t*>(
                                  master::protocol::magic.data()),
                              master::protocol::magic.size()})
        .u8(static_cast<std::uint8_t>(master::MasterMsg::HeartbeatAck))
        .bytes(mnet::ByteSpan{heartbeat.data() + heartbeat_instance_at, 4})
        .u8(static_cast<std::uint8_t>(master::MasterEntryState::Listed));
    master::protocol::endpoint(ack, &to);
    ack.u8(static_cast<std::uint8_t>(master::MasterReach::Nat))
        .u16(static_cast<std::uint16_t>(master::protocol::heartbeat_seconds))
        .str("", 256)
        .bytes(mnet::ByteSpan{ticket.data(), ticket.size()})
        .bytes(mnet::ByteSpan{heartbeat.data() + nonce_at,
                              master::protocol::nonce_length});
    from.socket.send_to(to, ack.span());
}

/// A master's punch order to `to`: punch at `target` with a non-zero secret,
/// numbered `counter` and signed with `key` (the server's ticket).
void send_order(Probe& from, const mnet::IpEndpoint& to,
                const mnet::IpEndpoint& target,
                const master::protocol::Ticket& key, std::uint32_t counter) {
    std::array<std::uint8_t, master::protocol::nat_secret_length> secret{};
    secret.fill(7);
    mnet::NetWriter order;
    order.u8(unconnected_envelope)
        .bytes(mnet::ByteSpan{reinterpret_cast<const std::uint8_t*>(
                                  master::protocol::nat_magic.data()),
                              master::protocol::nat_magic.size()})
        .u8(nat_introduction)
        .str(to.text(), 300);
    master::protocol::endpoint(order, &target);
    master::protocol::endpoint(order, nullptr);
    order.bytes(mnet::ByteSpan{secret.data(), secret.size()}).u32(counter);

    // The MAC covers the payload after the envelope.
    const mnet::ByteSpan body = order.span();
    const auto mac =
        intro_mac(key, mnet::ByteSpan{body.data + 1, body.size - 1});
    order.bytes(mnet::ByteSpan{mac.data(), mac.size()});
    from.socket.send_to(to, order.span());
}

/// A public host follows punch orders from the master it announces to
/// (DmHost::start_master), signed with the ticket its ack gave, and from
/// nobody else.
void test_host_punches_for_its_master() {
    Probe fake_master;
    Probe stranger;
    Probe target;
    CHECK((fake_master.open() && stranger.open() && target.open()));

    const mnet::IpAddress loop = mnet::IpAddress::loopback();
    mnet::NetEndpoint endpoint(mnet::UdpTransport::listen(
        0, DmProtocol::app_key, DmProtocol::max_peers, &loop));
    skynet::net::DmServer server(skynet::net::DmSettings{}, 1);
    skynet::net::DmHost host(endpoint, server, std::nullopt,
                             skynet::net::DmClass::Human);
    CHECK(host.start_master(
        "127.0.0.1:" + std::to_string(fake_master.at.port), "skynet", &loop));
    const auto tick = [&host] { host.update(0.01); };
    const mnet::IpEndpoint host_at{loop,
                                   static_cast<std::uint16_t>(host.port())};

    // The first heartbeat: the announcer knows its master now. The ack's
    // ticket keys the master's introductions.
    CHECK(fake_master.hears(tick, unconnected_envelope, 'R', network_wait));
    master::protocol::Ticket ticket{};
    ticket.fill(5);
    send_ack(fake_master, host_at, fake_master.heard, ticket);

    send_order(stranger, host_at, target.at, ticket, 1);
    CHECK(!target.hears(tick, connected_envelope, nat_ping, 1.0));

    master::protocol::Ticket wrong{};
    wrong.fill(6);
    send_order(fake_master, host_at, target.at, wrong, 2);
    CHECK(!target.hears(tick, connected_envelope, nat_ping, 1.0));

    send_order(fake_master, host_at, target.at, ticket, 3);
    CHECK(target.hears(tick, connected_envelope, nat_ping, network_wait));
}

}  // namespace

TEST_SUITE("dm_master") {

TEST_CASE("dm_master: test master settings") {
    test_master_settings();
}

TEST_CASE("dm_master: test master command line") {
    test_master_command_line();
}

TEST_CASE("dm_master: test master sample is the defaults") {
    test_master_sample_is_the_defaults();
}

TEST_CASE("dm_master: test masters sample lists none") {
    test_masters_sample_lists_none();
}

TEST_CASE("dm_master: test master address order") {
    test_master_address_order();
}

TEST_CASE("dm_master: test lan reply password flag") {
    test_lan_reply_password_flag();
}

TEST_CASE("dm_master: test no master says so") {
    test_no_master_says_so();
}

TEST_CASE("dm_master: test public needs a master") {
    test_public_needs_a_master();
}

TEST_CASE("dm_master: test master console") {
    test_master_console();
}

TEST_CASE("dm_master: test host punches for its master") {
    test_host_punches_for_its_master();
}

TEST_CASE("dm_master: test internet tab lists and joins") {
    test_internet_tab_lists_and_joins();
}

TEST_CASE("dm_master: test public dedicated listed and joined") {
    test_public_dedicated_listed_and_joined();
}

TEST_CASE("dm_master: test server status asks before back") {
    test_server_status_asks_before_back();
}

}  // TEST_SUITE

}  // namespace skynet_tests
