#include "v8_net.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using socket_t = SOCKET;
#define close_socket closesocket
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using socket_t = int;
constexpr socket_t INVALID_SOCKET = -1;
#define close_socket close
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

void convert_to_n64_range(float x, float y, int8_t& stick_x, int8_t& stick_y);

namespace v8::net {
namespace {
    // Raise it when the packets or the game hooks change: two different versions wouldn't compute the same match.
    constexpr uint32_t kVersion = 2;
    constexpr uint32_t kMagic = 0x5638'4E50; // "V8NP"
    constexpr uint32_t kHistory = 512;       // Steps kept, a power of two
    constexpr uint32_t kMaxSteps = 48;       // Steps of one player in a packet
    constexpr int64_t kResendMs = 8, kHelloMs = 200, kTimeoutMs = 10000;
    constexpr int64_t kSearchMs = 700, kRoomMs = 3000, kAnswerMs = 6000; // Before the match starts
    constexpr size_t kNameBytes = 24;
    enum : uint8_t { HELLO = 1, WELCOME = 2, INPUT = 3, SEARCH = 4, ROOM = 5, REFUSED = 6, BYE = 7 };

    struct Peer {
        bool present = false, lost = false;
        std::string name;
        sockaddr_in address{};
        int64_t heard = 0;
        uint32_t acked[kMaxPlayers] = {}; // First step of each player that it still doesn't have
    };

    struct Found {
        Room room;
        uint32_t id = 0;
        int64_t heard = 0;
    };

    struct Session {
        std::mutex mutex;
        Config config;
        State state = State::Off;
        Reason reason = Reason::None;
        std::vector<Found> found;
        std::vector<sockaddr_in> targets;        // Where the rooms are looked for
        std::string names[kMaxPlayers];          // Of the room, for the ones that joined
        int64_t started = 0;
        socket_t socket = INVALID_SOCKET;
        std::thread thread;
        std::atomic<bool> running{ false }, ready{ false };
        std::atomic<int> players{ 0 }, local{ 0 };
        uint32_t id = 0, seed = 0;
        Peer peers[kMaxPlayers];                 // The host has one for each player. The others only use the first one.
        Pad pads[kMaxPlayers][kHistory];
        uint32_t known[kMaxPlayers] = {};        // First step that is still unknown
        uint32_t used = 0;                       // Last step that the game asked for
        uint32_t check_step[kMaxPlayers] = {}, check_value[kMaxPlayers] = {};
        uint32_t checked = 0;
        std::atomic<uint32_t> different{ 0 };
        int64_t sent = 0;
        bool dirty = false;

        std::atomic<uint32_t> held{ 0 }, pressed{ 0 };
        std::atomic<int> stick{ 0 };
    };
    Session s;

    int64_t now_ms() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // Everything travels as big endian.
    struct Writer {
        std::vector<uint8_t> data;
        void u8(uint8_t v) { data.push_back(v); }
        void u16(uint16_t v) { u8(uint8_t(v >> 8)); u8(uint8_t(v)); }
        void u32(uint32_t v) { u16(uint16_t(v >> 16)); u16(uint16_t(v)); }
        void text(const std::string& v) { u8(uint8_t(v.size())); data.insert(data.end(), v.begin(), v.end()); }
    };
    struct Reader {
        const uint8_t* data;
        size_t size, at = 0;
        bool good = true;
        uint8_t u8() { if (at >= size) { good = false; return 0; } return data[at++]; }
        uint16_t u16() { const uint16_t high = u8(); return uint16_t(high << 8 | u8()); }
        uint32_t u32() { const uint32_t high = u16(); return high << 16 | u16(); }
        std::string text() {
            const size_t length = u8();
            if (length > size - at) { good = false; return {}; }
            at += length;
            return std::string(reinterpret_cast<const char*>(data + at - length), length);
        }
    };

    // Short, in one line, and without half of a character at the end.
    std::string clean_name(const std::string& text) {
        std::string name;
        for (const char c : text) if (uint8_t(c) >= 0x20 && c != 0x7F) name += c;
        if (name.size() > kNameBytes) {
            size_t end = kNameBytes;
            while (end > 0 && (uint8_t(name[end]) & 0xC0) == 0x80) end--;
            name.resize(end);
        }
        name.erase(0, std::min(name.find_first_not_of(' '), name.size()));
        name.erase(name.find_last_not_of(' ') + 1);
        return name;
    }

    std::string address_text(const sockaddr_in& address) {
        char text[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &address.sin_addr, text, sizeof(text));
        return text;
    }

    int present_players() {
        int count = 1;
        for (int i = 1; i < s.config.players; i++) count += s.peers[i].present ? 1 : 0;
        return count;
    }

    void send_to(const sockaddr_in& address, const Writer& w) {
        sendto(s.socket, reinterpret_cast<const char*>(w.data.data()), int(w.data.size()), 0,
               reinterpret_cast<const sockaddr*>(&address), sizeof(address));
    }

    Writer packet(uint8_t type) {
        Writer w;
        w.u32(kMagic);
        w.u8(type);
        w.u8(uint8_t(s.local.load()));
        w.u32(s.id);
        return w;
    }

    void send_inputs(const Peer& peer, int peer_player) {
        Writer w = packet(INPUT);
        for (uint32_t step : s.known) w.u32(step);
        w.u32(s.check_step[s.local]);
        w.u32(s.check_value[s.local]);
        for (int player = 0; player < s.players; player++) {
            // The host passes on what it knows about the others.
            if (player == peer_player || (!s.config.host && player != s.local)) continue;
            const uint32_t from = peer.acked[player];
            const uint32_t count = std::min(s.known[player] - std::min(from, s.known[player]), kMaxSteps);
            if (count == 0) continue;
            w.u8(uint8_t(player));
            w.u8(uint8_t(count));
            w.u32(from);
            for (uint32_t i = 0; i < count; i++) {
                const Pad& pad = s.pads[player][(from + i) % kHistory];
                w.u16(pad.buttons);
                w.u8(uint8_t(pad.x));
                w.u8(uint8_t(pad.y));
            }
        }
        send_to(peer.address, w);
    }

    void send_welcome(int player) {
        Writer w = packet(WELCOME);
        w.u32(kVersion);
        w.u8(uint8_t(player));
        w.u8(uint8_t(s.config.players));
        w.u8(uint8_t(s.config.delay));
        w.u32(s.seed);
        w.u8(s.ready ? 1 : 0);
        for (int i = 0; i < kMaxPlayers; i++) w.text(i == 0 ? s.config.name : s.peers[i].present ? s.peers[i].name : std::string());
        send_to(s.peers[player].address, w);
    }

    void refuse(const sockaddr_in& to, Reason reason) {
        Writer w = packet(REFUSED);
        w.u8(uint8_t(reason));
        send_to(to, w);
    }

    void answer_search(const sockaddr_in& to) {
        if (!s.config.host) return;
        Writer w = packet(ROOM);
        w.u32(kVersion);
        w.u8(uint8_t(present_players()));
        w.u8(uint8_t(s.config.players));
        w.u8(s.ready ? 1 : 0);
        w.text(s.config.name);
        send_to(to, w);
    }

    void receive_room(uint32_t id, const sockaddr_in& from, Reader& r) {
        Found found;
        const uint32_t version = r.u32();
        found.room.players = r.u8();
        found.room.limit = r.u8();
        const bool playing = r.u8() != 0;
        found.room.name = clean_name(r.text());
        if (!r.good) return;
        found.room.address = address_text(from);
        if (found.room.name.empty()) found.room.name = found.room.address;
        found.room.problem = version != kVersion ? Reason::OtherVersion : playing ? Reason::Playing
            : found.room.players >= found.room.limit ? Reason::Full : Reason::None;
        found.id = id;
        found.heard = now_ms();
        // A device with several networks answers through all of them. The first address stays, so that the list doesn't jump.
        for (Found& known : s.found) {
            if (known.id != id) continue;
            // Except the ones that a network without a router invents.
            if (known.room.address.rfind("169.254.", 0) != 0) found.room.address = known.room.address;
            known = found;
            return;
        }
        if (s.found.size() < 32) s.found.push_back(found);
    }

    void fail(Reason reason) {
        s.state = State::Failed;
        s.reason = reason;
    }

    void begin(int players, int delay) {
        s.players = players;
        s.config.delay = delay;
        // Nobody presses anything during the first steps.
        for (int player = 0; player < kMaxPlayers; player++) s.known[player] = uint32_t(delay);
        for (Peer& peer : s.peers) std::fill(std::begin(peer.acked), std::end(peer.acked), uint32_t(delay));
    }

    bool same(const sockaddr_in& a, const sockaddr_in& b) {
        return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
    }

    void receive_hello(const sockaddr_in& from, Reader& r) {
        if (!s.config.host) return;
        if (r.u32() != kVersion) {
            refuse(from, Reason::OtherVersion);
            return;
        }
        const std::string name = clean_name(r.text());
        if (!r.good) return;
        int player = 0;
        for (int i = 1; i < s.config.players; i++) if (s.peers[i].present && same(s.peers[i].address, from)) player = i;
        for (int i = 1; player == 0 && i < s.config.players && !s.ready; i++) {
            if (s.peers[i].present) continue;
            s.peers[i].present = true;
            s.peers[i].address = from;
            player = i;
            fprintf(stderr, "[Net] player %d arrived\n", i + 1);
        }
        if (player == 0) {
            refuse(from, s.ready ? Reason::Playing : Reason::Full);
            return;
        }
        s.peers[player].heard = now_ms();
        s.peers[player].name = name.empty() ? "P" + std::to_string(player + 1) : name;
        if (!s.config.room && present_players() == s.config.players && !s.ready.exchange(true)) {
            s.state = State::Ready;
            fprintf(stderr, "[Net] all the players are here\n");
        }
        send_welcome(player);
    }

    void receive_welcome(uint32_t id, Reader& r) {
        const uint32_t version = r.u32();
        const int player = r.u8(), players = r.u8(), delay = r.u8();
        const uint32_t seed = r.u32();
        const bool ready = r.u8() != 0;
        std::string names[kMaxPlayers];
        for (std::string& name : names) name = clean_name(r.text());
        if (s.config.host || s.ready || s.state == State::Failed || !r.good || version != kVersion || players < 2 || players > kMaxPlayers || player < 1 || player >= players || delay > 30) return;
        s.id = id;
        s.seed = seed;
        s.local = player;
        s.peers[0].present = true;
        s.peers[0].heard = now_ms();
        std::copy(std::begin(names), std::end(names), std::begin(s.names));
        s.state = State::Waiting;
        begin(players, delay);
        if (ready) {
            s.state = State::Ready;
            s.ready = true;
            fprintf(stderr, "[Net] joined as player %d of %d, delay %d\n", player + 1, players, delay);
        }
    }

    void compare(int player) {
        const uint32_t step = s.check_step[s.local];
        if (step == 0 || step != s.check_step[player] || step <= s.checked) return;
        s.checked = step;
        const bool equal = s.check_value[s.local] == s.check_value[player];
        if (!equal) s.different = step;
        if (!equal || step % 600 == 0) {
            fprintf(stderr, "[Net] step %u: %s\n", step, equal ? "same match" : "THE MATCHES ARE DIFFERENT");
            fflush(stderr);
        }
    }

    void receive_input(int sender, const sockaddr_in& from, Reader& r) {
        const int index = s.config.host ? sender : 0;
        if (sender < 0 || sender >= s.players || (!s.config.host && sender != 0) || (s.config.host && sender == 0)) return;
        Peer& peer = s.peers[index];
        if (!peer.present || !same(peer.address, from)) return;
        uint32_t acked[kMaxPlayers];
        for (uint32_t& step : acked) step = r.u32();
        const uint32_t check_step = r.u32(), check_value = r.u32();
        if (!r.good) return;
        peer.heard = now_ms();
        for (int player = 0; player < s.players; player++) {
            // Packets may arrive in any order: never go back.
            if (acked[player] > peer.acked[player] && acked[player] <= s.known[player]) peer.acked[player] = acked[player];
        }
        if (check_step > s.check_step[sender]) {
            s.check_step[sender] = check_step;
            s.check_value[sender] = check_value;
            compare(sender);
        }
        while (r.at < r.size) {
            const int player = r.u8();
            const uint32_t count = r.u8(), first = r.u32();
            if (!r.good || player >= s.players || player == s.local || count > kMaxSteps || (s.config.host && player != sender)) return;
            for (uint32_t i = 0; i < count; i++) {
                Pad pad;
                pad.buttons = r.u16();
                pad.x = int8_t(r.u8());
                pad.y = int8_t(r.u8());
                if (!r.good) return;
                // In order and without holes. Never write over steps that the game may still need.
                if (first + i != s.known[player] || s.known[player] >= s.used + kHistory / 2) continue;
                s.pads[player][s.known[player] % kHistory] = pad;
                s.known[player]++;
                s.dirty = true;
            }
        }
    }

    void receive_bye(uint32_t id, const sockaddr_in& from) {
        if (id != s.id) return;
        for (int i = s.config.host ? 1 : 0; i < (s.config.host ? s.config.players : 1); i++) {
            Peer& peer = s.peers[i];
            if (!peer.present || peer.lost || !same(peer.address, from)) continue;
            fprintf(stderr, "[Net] player %d left\n", i + 1);
            if (s.ready) peer.lost = true;
            else if (s.config.host) peer = {};
            else fail(Reason::Closed);
        }
    }

    void receive(const uint8_t* data, size_t size, const sockaddr_in& from) {
        Reader r{ data, size };
        if (r.u32() != kMagic) return;
        const uint8_t type = r.u8();
        const int sender = r.u8();
        const uint32_t id = r.u32();
        if (!r.good) return;
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.state == State::Searching) {
            if (type == ROOM) receive_room(id, from, r);
        }
        else if (type == SEARCH) answer_search(from);
        else if (type == BYE) receive_bye(id, from);
        else if (type == REFUSED && s.state == State::Joining && s.config.room && same(from, s.peers[0].address)) fail(Reason(r.u8()));
        else if (type == HELLO) receive_hello(from, r);
        else if (type == WELCOME && !s.config.host && same(from, s.peers[0].address)) receive_welcome(id, r);
        else if (type == INPUT && id == s.id && s.ready) receive_input(sender, from, r);
    }

    void send_all() {
        s.sent = now_ms();
        s.dirty = false;
        if (s.config.host) {
            for (int i = 1; i < s.players; i++) if (s.peers[i].present && !s.peers[i].lost) send_inputs(s.peers[i], i);
        } else if (!s.peers[0].lost) {
            send_inputs(s.peers[0], 0);
        }
    }

    // A receive with a time limit isn't safe on Windows: it may finish after giving up and write over the stack of the thread.
    void wait_packet() {
#ifdef _WIN32
        WSAPOLLFD entry{ s.socket, POLLRDNORM, 0 };
        WSAPoll(&entry, 1, 4);
#else
        pollfd entry{ s.socket, POLLIN, 0 };
        poll(&entry, 1, 4);
#endif
    }

    void before_match(int64_t now) {
        if (s.state == State::Searching) {
            std::erase_if(s.found, [&](const Found& found) { return now - found.heard > kRoomMs; });
            if (now - s.sent < kSearchMs) return;
            s.sent = now;
            Writer w = packet(SEARCH);
            w.u32(kVersion);
            for (const sockaddr_in& target : s.targets) send_to(target, w);
        } else if (s.config.host) {
            for (int i = 1; s.config.room && i < s.config.players; i++) {
                if (!s.peers[i].present || now - s.peers[i].heard < kRoomMs) continue;
                fprintf(stderr, "[Net] player %d is gone\n", i + 1);
                s.peers[i] = {};
            }
        } else if (s.state != State::Failed) {
            const int64_t heard = s.peers[0].present ? s.peers[0].heard : s.started;
            if (s.config.room && now - heard >= kAnswerMs) {
                fail(s.peers[0].present ? Reason::Closed : Reason::NoAnswer);
                return;
            }
            if (now - s.sent < kHelloMs) return;
            s.sent = now;
            Writer w = packet(HELLO);
            w.u32(kVersion);
            w.text(s.config.name);
            send_to(s.peers[0].address, w);
        }
    }

    void run() {
        uint8_t buffer[2048];
        while (s.running) {
            wait_packet();
            sockaddr_in from{};
#ifdef _WIN32
            int length = sizeof(from);
#else
            socklen_t length = sizeof(from);
#endif
            const auto size = recvfrom(s.socket, reinterpret_cast<char*>(buffer), sizeof(buffer), 0, reinterpret_cast<sockaddr*>(&from), &length);
            if (size > 0) receive(buffer, size_t(size), from);

            std::lock_guard<std::mutex> lock(s.mutex);
            const int64_t now = now_ms();
            if (!s.ready) {
                before_match(now);
                continue;
            }
            // What arrives from one player goes out to the others at once. The rest is repeated in case it was lost.
            if ((s.config.host && s.dirty && s.players > 2) || now - s.sent >= kResendMs) send_all();
            for (int i = s.config.host ? 1 : 0; i < (s.config.host ? s.players.load() : 1); i++) {
                Peer& peer = s.peers[i];
                if (!peer.present || peer.lost || now - peer.heard < kTimeoutMs) continue;
                peer.lost = true;
                fprintf(stderr, "[Net] lost the connection with player %d\n", i + 1);
                fflush(stderr);
            }
        }
    }

    // The addresses of this device and the ones that reach everybody in each of its networks.
    void networks(std::vector<sockaddr_in>& own, std::vector<sockaddr_in>& everybody) {
        const auto add = [&](sockaddr_in address, sockaddr_in mask) {
            const uint32_t ip = ntohl(address.sin_addr.s_addr);
            if (ip >> 24 == 127 || ip == 0) return;
            own.push_back(address);
            address.sin_addr.s_addr |= ~mask.sin_addr.s_addr;
            everybody.push_back(address);
        };
#ifdef _WIN32
        const socket_t handle = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (handle == INVALID_SOCKET) return;
        INTERFACE_INFO list[32];
        DWORD bytes = 0;
        if (WSAIoctl(handle, SIO_GET_INTERFACE_LIST, nullptr, 0, list, sizeof(list), &bytes, nullptr, nullptr) == 0) {
            for (DWORD i = 0; i < bytes / sizeof(INTERFACE_INFO); i++) {
                if ((list[i].iiFlags & IFF_UP) && (list[i].iiFlags & IFF_BROADCAST)) add(list[i].iiAddress.AddressIn, list[i].iiNetmask.AddressIn);
            }
        }
        close_socket(handle);
#else
        ifaddrs* list = nullptr;
        if (getifaddrs(&list) != 0) return;
        for (const ifaddrs* i = list; i != nullptr; i = i->ifa_next) {
            if (i->ifa_addr == nullptr || i->ifa_netmask == nullptr || i->ifa_addr->sa_family != AF_INET) continue;
            if ((i->ifa_flags & IFF_UP) && (i->ifa_flags & IFF_BROADCAST)) add(*reinterpret_cast<const sockaddr_in*>(i->ifa_addr), *reinterpret_cast<const sockaddr_in*>(i->ifa_netmask));
        }
        freeifaddrs(list);
#endif
    }

    bool open_socket(uint16_t port) {
#ifdef _WIN32
        static const bool ready = [] { WSADATA data; return WSAStartup(MAKEWORD(2, 2), &data) == 0; }();
        if (!ready) return false;
#endif
        s.socket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s.socket == INVALID_SOCKET) return false;
        sockaddr_in local{};
        local.sin_family = AF_INET;
        local.sin_addr.s_addr = htonl(INADDR_ANY);
        local.sin_port = htons(port);
#ifdef _WIN32
        u_long no_wait = 1;
        ioctlsocket(s.socket, FIONBIO, &no_wait);
        // Without this, a packet to a device that isn't listening yet makes the next reads fail.
        BOOL report = FALSE;
        DWORD returned = 0;
        WSAIoctl(s.socket, _WSAIOW(IOC_VENDOR, 12), &report, sizeof(report), nullptr, 0, &returned, nullptr, nullptr);
#else
        fcntl(s.socket, F_SETFL, O_NONBLOCK);
#endif
        const int broadcast = 1;
        setsockopt(s.socket, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&broadcast), sizeof(broadcast));
        if (bind(s.socket, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) == 0) return true;
        fprintf(stderr, "[Net] port %d is taken\n", int(port));
        close_socket(s.socket);
        return false;
    }

    // Back to nothing, as the launcher may open and leave several rooms before playing.
    void clear() {
        s.state = State::Off;
        s.reason = Reason::None;
        s.found.clear();
        s.targets.clear();
        for (std::string& name : s.names) name.clear();
        for (Peer& peer : s.peers) peer = {};
        s.ready = false;
        s.players = 0;
        s.local = 0;
        s.id = s.seed = s.used = s.checked = s.different = 0;
        std::fill(std::begin(s.known), std::end(s.known), 0u);
        std::fill(std::begin(s.check_step), std::end(s.check_step), 0u);
        std::fill(std::begin(s.check_value), std::end(s.check_value), 0u);
        s.dirty = false;
        s.held = s.pressed = 0;
        s.stick = 0;
        s.sent = 0;
        s.started = now_ms();
    }
}

bool parse(const std::string& text, Config& config) {
    if (text.rfind("host", 0) == 0) {
        config.host = true;
        int players = 2, delay = config.delay;
        std::sscanf(text.c_str(), "host:%d:%d", &players, &delay);
        config.players = std::clamp(players, 2, kMaxPlayers);
        config.delay = std::clamp(delay, 0, 30);
        return true;
    }
    if (text.rfind("join:", 0) == 0) {
        config.host = false;
        config.address = text.substr(5);
        const size_t colon = config.address.rfind(':');
        if (colon != std::string::npos) {
            const int port = std::atoi(config.address.c_str() + colon + 1);
            if (port > 0 && port < 65536) config.port = uint16_t(port);
            config.address.resize(colon);
        }
        return !config.address.empty();
    }
    return false;
}

bool start(const Config& config) {
    if (s.running) return false;
    clear();
    s.config = config;
    s.config.name = clean_name(config.name);
    if (config.host && s.config.name.empty()) s.config.name = "P1";
    if (!open_socket(config.host ? config.port : 0)) return false;
    if (config.host) {
        std::random_device random;
        s.id = random();
        s.seed = random() | 1;
        s.state = State::Waiting;
        begin(config.players, config.delay);
    } else {
        sockaddr_in& host = s.peers[0].address;
        host.sin_family = AF_INET;
        host.sin_port = htons(config.port);
        s.state = State::Joining;
        if (inet_pton(AF_INET, config.address.c_str(), &host.sin_addr) != 1) {
            fprintf(stderr, "[Net] the address of the host isn't valid\n");
            close_socket(s.socket);
            s.state = State::Off;
            return false;
        }
    }
    s.running = true;
    s.thread = std::thread(run);
    return true;
}

bool search(const std::string& address) {
    if (s.running) return false;
    clear();
    s.config = {};
    if (!open_socket(0)) return false;
    std::vector<sockaddr_in> own;
    networks(own, s.targets);
    sockaddr_in extra{};
    extra.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    s.targets.push_back(extra);
    if (inet_pton(AF_INET, address.c_str(), &extra.sin_addr) == 1) s.targets.push_back(extra);
    for (sockaddr_in& target : s.targets) {
        target.sin_family = AF_INET;
        target.sin_port = htons(kDefaultPort);
    }
    s.state = State::Searching;
    s.running = true;
    s.thread = std::thread(run);
    return true;
}

bool begin_match() {
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.running || !s.config.host || s.ready || present_players() < 2) return false;
    // The players of the match go in a row, even if somebody left the room.
    int count = 1;
    for (int i = 1; i < s.config.players; i++) {
        if (!s.peers[i].present) continue;
        if (i != count) {
            s.peers[count] = s.peers[i];
            s.peers[i] = {};
        }
        count++;
    }
    s.config.players = count;
    begin(count, s.config.delay);
    s.state = State::Ready;
    s.ready = true;
    for (int i = 1; i < count; i++) send_welcome(i);
    fprintf(stderr, "[Net] the match starts with %d players\n", count);
    return true;
}

State state() {
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.state;
}

Reason reason() {
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.reason;
}

std::vector<Room> rooms() {
    std::lock_guard<std::mutex> lock(s.mutex);
    std::vector<Room> list;
    for (const Found& found : s.found) list.push_back(found.room);
    return list;
}

std::vector<Player> roster() {
    std::lock_guard<std::mutex> lock(s.mutex);
    std::vector<Player> list;
    if (s.state != State::Waiting && s.state != State::Ready) return list;
    for (int i = 0; i < kMaxPlayers; i++) {
        const bool local = i == s.local;
        const std::string& name = local ? s.config.name : s.config.host ? s.peers[i].name : s.names[i];
        const bool present = local || (s.config.host ? s.peers[i].present : !name.empty());
        if (present) list.push_back({ i, name, local });
    }
    return list;
}

std::vector<std::string> local_addresses() {
    std::vector<sockaddr_in> own, everybody;
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return {};
#endif
    networks(own, everybody);
#ifdef _WIN32
    WSACleanup();
#endif
    std::vector<std::string> list;
    for (const sockaddr_in& address : own) {
        // 169.254 is what a network without addresses gives.
        if (ntohl(address.sin_addr.s_addr) >> 16 != 0xA9FE) list.push_back(address_text(address));
    }
    return list;
}

std::string describe() {
    std::string text = std::to_string(int(state())) + "\t" + std::to_string(int(reason())) + "\n";
    for (const Player& player : roster()) text += "P\t" + std::to_string(player.number) + "\t" + (player.local ? "1" : "0") + "\t" + player.name + "\n";
    for (const Room& room : rooms()) {
        text += "R\t" + room.address + "\t" + std::to_string(room.players) + "\t" + std::to_string(room.limit) + "\t"
            + std::to_string(int(room.problem)) + "\t" + room.name + "\n";
    }
    return text;
}

bool wait_ready(int seconds) {
    for (const int64_t limit = now_ms() + seconds * 1000; s.running && !s.ready && state() != State::Failed;) {
        if (seconds > 0 && now_ms() > limit) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return s.ready;
}

void stop() {
    if (!s.running.exchange(false)) return;
    if (s.thread.joinable()) s.thread.join();
    // The others don't have to wait to find out. Three times, as it may get lost.
    for (int i = 0; i < 3 && s.state != State::Searching; i++) {
        for (const Peer& peer : s.peers) if (peer.present && !peer.lost) send_to(peer.address, packet(BYE));
    }
    close_socket(s.socket);
    std::lock_guard<std::mutex> lock(s.mutex);
    s.state = State::Off;
    s.ready = false;
}

uint32_t different_step() { return s.different; }
bool active() { return s.running; }
bool ready() { return s.ready; }
int players() { return s.ready ? s.players.load() : 0; }
int local_player() { return s.local; }
uint32_t seed() { return s.seed; }

void capture(uint16_t buttons, float x, float y) {
    int8_t stick_x = 0, stick_y = 0;
    convert_to_n64_range(x, y, stick_x, stick_y);
    s.held = buttons;
    s.pressed.fetch_or(buttons);
    s.stick = (uint8_t(stick_x) << 8) | uint8_t(stick_y);
}

void capture_combo(int combo) {
    s.pressed.fetch_or(combo == 1 ? Pad::kCombo1 : Pad::kCombo2);
}

void push_local(uint32_t step) {
    Pad pad;
    pad.buttons = uint16_t(s.pressed.exchange(0) | s.held);
    const int stick = s.stick;
    pad.x = int8_t(stick >> 8);
    pad.y = int8_t(stick);
    std::lock_guard<std::mutex> lock(s.mutex);
    const uint32_t target = step + uint32_t(s.config.delay);
    if (s.known[s.local] != target) return;
    s.pads[s.local][target % kHistory] = pad;
    s.known[s.local]++;
    if (s.config.host) {
        // The host presses nothing for the ones that left, and the others get that like any other buttons.
        for (int player = 1; player < s.players; player++) {
            for (; s.peers[player].lost && s.known[player] <= target; s.known[player]++) s.pads[player][s.known[player] % kHistory] = {};
        }
    }
    send_all();
}

bool read(uint32_t step, Pad pads[kMaxPlayers]) {
    std::lock_guard<std::mutex> lock(s.mutex);
    s.used = step;
    for (int player = 0; player < s.players; player++) {
        if (step < uint32_t(s.config.delay)) {
            pads[player] = {};
        } else if (step < s.known[player]) {
            pads[player] = s.pads[player][step % kHistory];
        } else if (!s.config.host && s.peers[0].lost && player != s.local) {
            pads[player] = {};
        } else {
            return false;
        }
    }
    return true;
}

void check(uint32_t step, uint32_t fingerprint) {
    std::lock_guard<std::mutex> lock(s.mutex);
    s.check_step[s.local] = step;
    s.check_value[s.local] = fingerprint;
    for (int player = 0; player < s.players; player++) if (player != s.local) compare(player);
}
}
