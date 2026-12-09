# Network deathmatch: master server

The C++ port's part of the C# `docs/multiplayer.md` (branch `csharp`): the
master server. The deathmatch, the dedicated server and `server.json` are
described there; the C++ port follows them.

## Master server

The owner's decisions (2026-10-11): the master server is a separate service
(its host is not decided yet, so every address is configurable); a home-hosted
game behind a NAT may be listed, so friends can join it; a NAT introduction is
the way in.

### Design

- **Game-agnostic.** The protocol, the service and both clients live in the
  engine (`external/retroeng`, `include/retroeng/net/master/`): `master_protocol`,
  `MasterServer`, `MasterAnnouncer` + `InfoResponder` for a game server,
  `MasterBrowser` for a join screen. The game only fills in a `ServerInfo`
  (game id, protocol version, name, map, players / cap, bots, password flag).
  `skynet-master` (`src/master/`) is the console program around `MasterServer`:
  no SDL, window, sound or game data; it links the engine's net library alone.
- **Everything is an unconnected UDP datagram** on the game's own socket, so a
  game server's heartbeats leave from its game port: the address and port the
  master sees are the NAT mapping players will use. The NAT introduction's
  token is the listed address.
- **A heartbeat** every 60 s (the master's ack can ask for another interval)
  and at once on a map change (`DmHost::change_arena`); a goodbye when the
  server stops. An unanswered heartbeat is sent again after 10 s. The master
  drops an entry after 3 missed beats (190 s:
  `heartbeat_seconds * missed_beats + 10`).
- **Reachability before listing.** The master stores nothing for a
  heartbeat without a stored entry's ticket: it answers with a stateless
  challenge (a 16-byte HMAC cookie of the sender's address, instance and game
  port, keyed per minute; the previous key still checks) that is smaller than
  the heartbeat. Only the master's own socket (or the probe port it named)
  gets a reply. The server echoes the cookie with its heartbeat again
  (`ChallengeReply`); a valid echo stores the entry (*checking*) and gives it
  a 16-byte ticket in the ack. Every heartbeat carries a fresh 16-byte nonce
  and the server takes only an ack from the master echoing it. From its second socket the master then sends a
  nonce to the heartbeat's IP at the reported game port (the "direct" check:
  the port is open to anyone): echoing it marks the entry *direct*; with no
  echo after a second's wait it is listed as *NAT* (`MasterReach`). Later
  heartbeats and the goodbye carry the ticket; without it they take the
  unproven path and never touch a stored entry. A restarted server (a new
  random 32-bit instance id) proves itself again. The ack tells the server
  the address the master sees and how it is listed, and the server logs it
  ("listed as ADDRESS:27015 (reachable directly)" or "(behind a NAT: players
  join through the master's introduction; ...)").
- **The list** is asked per game id and protocol version (a browser sees only
  games it can join), most players first, in pages that fit a datagram (about
  1000 bytes). The first request gets an 8-byte cookie (a keyed hash of the
  asker's address and the minute) instead of a page, and a page goes only to a
  request carrying a valid cookie: a spoofed sender cannot turn the master into
  an amplifier.
- **Ping.** The browser sends each listed server a query (padded to 231
  bytes, the biggest answer, so the answer is never bigger) straight to its game port; the server
  answers with its info now (`InfoResponder`). The INTERNET list shows the
  round trip and the fresh player count. A server behind a NAT may not answer
  (it shows `---`) until a player has been introduced to it.
- **Joining** an INTERNET entry always goes through the introduction
  (`UdpTransport::connect_introduced`): the client asks the master to introduce
  it to the listed address (`RNT2` request with a 16-byte nonce); the first
  request gets an 8-byte cookie back (echoing the nonce), and only a request
  echoing it is introduced. The master sends both sides each other's internal
  and external addresses and one random 16-byte secret, numbered and signed
  (a MAC keyed by the server's ticket or the client's nonce, which is single
  use); both punch (the server too, so its own NAT opens toward the
  client), every punch ping and pong carries the secret, and a punch without
  it is ignored. The client connects to wherever the server's punch came
  from. With no introduction within 5 s it connects to the listed address
  directly (an open or forwarded port still works).
- **Punch orders only from the master.** A transport follows an
  introduction only from its master: the client's is the one it asked, a
  server's is the one it announces to (`MasterAnnouncer` calls
  `UdpTransport::trust_master(master, ticket)` once the master's address and
  ticket are known; the game needs no call of its own). Orders from anyone
  else, unsigned, replayed (counter not higher than the last) or with an
  all-zero secret, are dropped; at most 1 order a second (burst 4) and 8 introductions
  punched at once.
- **Rate limits** (token buckets): heartbeats and goodbyes without a stored
  entry's ticket 0.5/s per address and port (burst 8); per IP address list
  pages 4/s (burst 16), introductions 1/s (burst 5); at most 8 servers per
  address and 4096 in all (refused with the reason in the ack, logged by the
  server). A client's internal address is believed only when it is behind
  the server's own NAT (same public address, same private range); otherwise
  the external one is used, so an introduction cannot make a server punch at
  a stranger.

### Messages

Every payload starts with `RMS3` and a kind byte (`RMS2` datagrams are
ignored; old and new builds do not understand each other); fields as `NetWriter` writes
them (little-endian, strings with a u16 length). An endpoint is 4 IPv4 bytes
and a u16 port.

| Kind | From → to | Fields |
|---|---|---|
| 1 Heartbeat | server → master | u32 instance, info, u16 game port, endpoint internal, 16-byte ticket (zeros before the first ack), 16-byte nonce |
| 2 HeartbeatAck | master → server | u32 instance, u8 state (0 checking, 1 listed, 2 refused), endpoint seen, u8 reach (1 direct, 2 NAT), u16 heartbeat seconds, string reason, 16-byte ticket, the heartbeat's 16-byte nonce |
| 3 Challenge | master → server | u32 instance, 16-byte cookie (main socket) or nonce (probe socket), u16 probe port |
| 4 ChallengeReply | server → master | u32 instance, the cookie or nonce, then the heartbeat's fields after the instance |
| 5 Goodbye | server → master | u32 instance, 16-byte ticket |
| 6 ListRequest | browser → master | string game id, i32 protocol, u16 page, 8-byte cookie (zeros at first) |
| 7 ListCookie | master → browser | 8-byte cookie |
| 8 ListPage | master → browser | u16 page, u16 pages, u16 total, u8 count, then per entry: endpoint, u8 reach, string name, string map, u8 players, u8 cap, u8 bots, u8 flags (bit 0 password) |
| 9 InfoQuery | browser → server | u32 nonce, padding to 231 bytes |
| 10 InfoReply | server → browser | u32 nonce, info |

Info: string game id (`skynet` or `shock`, `DmProtocol::game_id`), i32 protocol
(`DmProtocol::version`), string name (48), string map (`MAP.605`), u8 players,
u8 cap, u8 bots, u8 flags (bit 0 password).

NAT introductions are `RNT2` and a kind byte (the transport's own format,
`master_protocol.h` `NatMsg`):

| Kind | From → to | Fields |
|---|---|---|
| 1 Request | client → master | string token (the listed address), endpoint internal, 16-byte nonce, 8-byte cookie (missing on the first try) |
| 2 Introduction | master → both | string token, endpoint external, endpoint internal, 16-byte secret, u32 counter, 16-byte MAC |
| 3 Cookie | master → client | 8-byte cookie, the request's 16-byte nonce |

Punch ping and pong (transport types 0x09 / 0x0A) carry the token and the
secret.

The game's own connection (`connect`, `connect_introduced`) is transport
format 2: the server answers a first hello with a stateless 16-byte cookie
and admits only a hello echoing it (one more round trip; a spoofed address
takes no slot). Format-1 hellos are ignored. A hello from a connected
peer's address replaces that peer only once it passes every check; the game
then gets `Disconnected` for the old peer (`DmHost` removes its player).

### Running the master

```
skynet-master [--config master.json] [--port N] [--bind IP] [--quit-after S]
```

Each option takes `--key value` or `--key=value`. It logs its version line,
then `listening on port N` (port 0: any free one), then listings, map changes,
expiries, goodbyes, refusals and introductions (stdout and `log_file`). It
takes `status`, `list` and `quit` (also `stop`, `exit`) on stdin and stops on
Ctrl+C or SIGTERM. Exit codes: 0 stopped, 1 the port did not open, 2 a bad
command line or config. It needs UDP `port` open to the internet (and answers
from a second, ephemeral port for the direct check: allow outgoing UDP).

```jsonc
// master.json: every key optional; comments and trailing commas allowed, unknown keys refused
{
  "bind": "",                       // an IP address to serve on; "" every interface
  "port": 27900,
  "max_servers": 4096,
  "max_servers_per_address": 8,     // several servers behind one NAT
  "heartbeat_seconds": 60,          // what the master asks servers for
  "missed_beats": 3,                // an entry goes after this many (plus 10 s)
  "challenge_seconds": 10,          // unused since RMS2; kept for old files
  "query_rate": 4, "query_burst": 16,         // list pages a second per address
  "heartbeat_rate": 0.5, "heartbeat_burst": 8,
  "introduce_rate": 1, "introduce_burst": 5,
  "games": [],                      // the game ids listed; [] any (e.g. ["skynet", "shock"])
  "log_file": "logs/master.log"     // relative to this file; "" none (the last five kept)
}
```

`assets/config/master.sample.json` (tracked) is that file with every default
(the tests check it names every key and holds the defaults). Ship it beside the
program as `master.sample.json`, never over a real `master.json`.

The log holds players' and servers' IP addresses (personal data): keep only
the five rotated files, or set `log_file` to `""`. Keep `master.json` owned by
the service user and not writable by others; `log_file` may name any path.

Building: the normal build makes `skynet-master(.exe)` next to the game
(`out/dev`, `out/release`; target `skynet_master`). It needs no SDL3 library:
copy the exe (and `master.json`) to the server and run it there. On Linux,
`build release-linux` (or a build on the box) makes the Linux one.

### The game's side

- **Dedicated server**: `"public": true` and `"master": "host[:port]"` (default
  port 27900) in server.json. The log says what the master answered; `status`
  and SERVER STATUS show it (LISTED, LISTED (NAT), MASTER CHECKING, MASTER
  REFUSED, MASTER SILENT).
- **Menu host**: the host screen's PUBLIC Y/N (remembered) announces a hosted
  game or a menu DEDICATED server to the settings' master server. START with
  PUBLIC and no master set says so and does not start.
- **The master's address** (`net::MasterAddresses`): the repo holds none, and
  the default is empty (the INTERNET tab then says NO MASTER SERVER SET, with a
  hint; PUBLIC refuses to start). It comes from, in order: the command line
  (`--master HOST[:PORT]`, the game's and the dedicated server's) or
  server.json's `master`; the settings file beside the exe (`net.master` in
  skynet-cpp-settings.json); then `masters.txt` beside the exe, one
  `host[:port]` a line, `#` and `//` comments and empty lines skipped, the first
  usable line used. A release can ship that file; the tracked sample
  `assets/config/masters.sample.txt` (the format, comments only, no real host)
  ships as `masters.sample.txt`. Use a DNS name rather than an IP address, so
  the master can move without new builds or settings.
- **Headless**: `--host=MAP.605 --public --master=HOST:PORT`;
  `--find=NAME --master=HOST:PORT` (instead of `--join`) finds the server of
  that name in the master's list and joins it through the introduction.

### Checking it locally

All offscreen, on 127.0.0.1, every process stopped by its PID:

1. `skynet-master --bind 127.0.0.1 --port 0 --quit-after 120`; read the port
   from `listening on port N`.
2. `skynet-sdl --dedicated --offscreen --no-sound --config server.json` with
   `"public": true, "master": "127.0.0.1:N", "bind": "127.0.0.1", "port": 0`;
   its log says `listed as 127.0.0.1:PORT`.
3. A browser query (`MasterBrowser`, or `skynet-sdl --headless --find=NAME
   --master=127.0.0.1:N`) lists it; `list` on the master's stdin shows it.

### NAT notes

- The introduction works when both NATs keep one mapping per socket whatever
  the destination (endpoint-independent mapping, most home routers). Behind a
  symmetric NAT (some mobile and carrier NATs) the punch fails: the client
  falls back to a direct connection after 5 s, which works only when the
  server's port is open.
- **Port forwarding is the fallback**: forward UDP port 27015 (or the server's
  `port`) to the server machine. The master's direct check then finds it and
  lists it as reachable directly; nobody needs the introduction.
- Players behind the same NAT as the server: the introduction carries the
  internal (LAN) addresses too, so they reach it without hairpinning. On the
  LAN the LAN tab is simpler anyway.
- A public server takes part in NAT introductions, but only on its master's
  orders (`trust_master`, set by the announcer) and only with the
  introduction's secret: a stranger cannot make it punch at an address.
