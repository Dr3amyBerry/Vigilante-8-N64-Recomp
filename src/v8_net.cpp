#include "v8_net.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using socket_t = SOCKET;
#define close_socket closesocket
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <fcntl.h>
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
    constexpr uint32_t kVersion = 1;
    constexpr uint32_t kMagic = 0x5638'4E50; // "V8NP"
    constexpr uint32_t kHistory = 512;       // Steps kept, a power of two
    constexpr uint32_t kMaxSteps = 48;       // Steps of one player in a packet
    constexpr int64_t kResendMs = 8, kHelloMs = 200, kTimeoutMs = 10000;
    enum : uint8_t { HELLO = 1, WELCOME = 2, INPUT = 3 };

    struct Peer {
        bool present = false, lost = false;
        sockaddr_in address{};
        int64_t heard = 0;
        uint32_t acked[kMaxPlayers] = {}; // First step of each player that it still doesn't have
    };

    struct Session {
        std::mutex mutex;
        Config config;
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
    };
    struct Reader {
        const uint8_t* data;
        size_t size, at = 0;
        bool good = true;
        uint8_t u8() { if (at >= size) { good = false; return 0; } return data[at++]; }
        uint16_t u16() { const uint16_t high = u8(); return uint16_t(high << 8 | u8()); }
        uint32_t u32() { const uint32_t high = u16(); return high << 16 | u16(); }
    };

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
        send_to(s.peers[player].address, w);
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
        if (!s.config.host || r.u32() != kVersion || !r.good) return;
        int player = 0;
        for (int i = 1; i < s.config.players; i++) if (s.peers[i].present && same(s.peers[i].address, from)) player = i;
        for (int i = 1; player == 0 && i < s.config.players && !s.ready; i++) {
            if (s.peers[i].present) continue;
            s.peers[i].present = true;
            s.peers[i].address = from;
            player = i;
            fprintf(stderr, "[Net] player %d arrived\n", i + 1);
        }
        if (player == 0) return;
        s.peers[player].heard = now_ms();
        bool all = true;
        for (int i = 1; i < s.config.players; i++) all = all && s.peers[i].present;
        if (all && !s.ready.exchange(true)) fprintf(stderr, "[Net] all the players are here\n");
        send_welcome(player);
    }

    void receive_welcome(uint32_t id, Reader& r) {
        const uint32_t version = r.u32();
        const int player = r.u8(), players = r.u8(), delay = r.u8();
        const uint32_t seed = r.u32();
        const bool ready = r.u8() != 0;
        if (s.config.host || s.ready || !r.good || version != kVersion || players < 2 || players > kMaxPlayers || player < 1 || player >= players || delay > 30) return;
        s.id = id;
        s.seed = seed;
        s.local = player;
        s.peers[0].present = true;
        s.peers[0].heard = now_ms();
        begin(players, delay);
        if (ready) {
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

    void receive(const uint8_t* data, size_t size, const sockaddr_in& from) {
        Reader r{ data, size };
        if (r.u32() != kMagic) return;
        const uint8_t type = r.u8();
        const int sender = r.u8();
        const uint32_t id = r.u32();
        if (!r.good) return;
        std::lock_guard<std::mutex> lock(s.mutex);
        if (type == HELLO) receive_hello(from, r);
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
                if (!s.config.host && now - s.sent >= kHelloMs) {
                    s.sent = now;
                    Writer w = packet(HELLO);
                    w.u32(kVersion);
                    send_to(s.peers[0].address, w);
                }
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
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
#endif
    s.config = config;
    s.socket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s.socket == INVALID_SOCKET) return false;
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    local.sin_port = htons(config.host ? config.port : 0);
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
    if (bind(s.socket, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) != 0) {
        fprintf(stderr, "[Net] port %d is taken\n", int(config.port));
        close_socket(s.socket);
        return false;
    }
    if (config.host) {
        std::random_device random;
        s.id = random();
        s.seed = random() | 1;
        s.local = 0;
        begin(config.players, config.delay);
    } else {
        sockaddr_in& host = s.peers[0].address;
        host.sin_family = AF_INET;
        host.sin_port = htons(config.port);
        if (inet_pton(AF_INET, config.address.c_str(), &host.sin_addr) != 1) {
            fprintf(stderr, "[Net] the address of the host isn't valid\n");
            close_socket(s.socket);
            return false;
        }
    }
    s.running = true;
    s.thread = std::thread(run);
    return true;
}

bool wait_ready(int seconds) {
    for (const int64_t limit = now_ms() + seconds * 1000; s.running && !s.ready;) {
        if (seconds > 0 && now_ms() > limit) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return s.ready;
}

void stop() {
    if (!s.running.exchange(false)) return;
    if (s.thread.joinable()) s.thread.join();
    close_socket(s.socket);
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
