#include "v8_net.h"
#include "v8_save.h"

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
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <thread>
#include <vector>

void convert_to_n64_range(float x, float y, int8_t& stick_x, int8_t& stick_y);

namespace v8::net {
namespace {
    // Raise it when the packets or the game hooks change: two different versions wouldn't compute the same match.
    constexpr uint32_t kVersion = 18;
#ifdef V8_SECOND
    constexpr uint8_t kGame = 1;
#else
    constexpr uint8_t kGame = 0;
#endif
    constexpr uint32_t kMagic = 0x5638'4E50; // "V8NP"
    constexpr uint32_t kHistory = 512;       // Own steps that the host may not have yet, a power of two
    constexpr uint32_t kMaxSteps = 48;       // Steps of one player in a packet
    constexpr int64_t kResendMs = 8, kHelloMs = 200;
    constexpr int64_t kLostMs = 2000, kRetryMs = 100;  // Without news, the match goes on without that player
    constexpr int64_t kAloneMs = 60000;                // Without news from the host, this device goes on alone
    constexpr int64_t kSearchMs = 700, kRoomMs = 3000, kAnswerMs = 6000; // Before the match starts
    constexpr size_t kNameBytes = 24, kTextBytes = 120;
    enum : uint8_t { HELLO = 1, WELCOME = 2, INPUT = 3, SEARCH = 4, ROOM = 5, REFUSED = 6, BYE = 7, ASK = 8, PART = 9 };
    // Cars that are shared before the match: how many can each player bring, how many in a match, and what they can take.
    constexpr size_t kMaxOwn = 32, kMaxItems = 64, kPartBytes = 1200;
    constexpr uint32_t kMaxItemBytes = 16 * 1024 * 1024, kMaxAllBytes = 128 * 1024 * 1024, kWindow = 64;
    constexpr int64_t kPartMs = 50;                    // Without news, the parts that are missing are asked for again

    struct Peer {
        bool present = false;
        bool away = false;                // The match goes on without it until it catches up
        bool gone = false;                // It said goodbye
        bool suspended = false;
        uint32_t messages = 0;            // How many it has
        uint8_t said = 0;                 // Last of its messages that arrived
        int64_t sent = 0;
        std::string name;
        std::vector<Item> own;            // The cars that it brings
        uint32_t complete = 0;            // Mark of the last list that it has whole
        int percent = 0;
        sockaddr_in address{};
        int64_t heard = 0;
        uint32_t acked[kMaxPlayers] = {}; // First step of each player that it still doesn't have
    };

    struct Found {
        Room room;
        uint32_t id = 0;
        int64_t heard = 0;
    };

    // A car that is arriving, in parts
    struct Download {
        Item item;
        int from = 0;
        std::string data;
        std::vector<bool> got;
        uint32_t missing = 0, bytes = 0;
        int asked = 0;                           // Parts that are on their way
        int64_t heard = 0;
    };
    enum class Known { Unknown, Missing, Here, Bad };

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
        std::string progress;                    // What the host had saved when the match started
        Library library;
        std::map<uint64_t, Known> known;         // What is known here about each car
        std::vector<Item> list;                  // The ones of the match
        std::vector<std::pair<Item, int>> wanted; // Other ones that the host is getting, and from whom
        int refused = 0, percent = 100;
        Download download;
        std::vector<std::pair<uint64_t, std::string>> served; // The last ones that were read, as they're asked for in parts
        Peer peers[kMaxPlayers];                 // The host has one for each player. The others only use the first one.
        // What everybody pressed since the start. The host decides it, also for the ones that aren't answering, and the others
        // only use what comes from it, even for their own buttons. That way, nobody can compute something else.
        std::vector<Pad> pads[kMaxPlayers];
        Pad mine[kHistory];                      // What this device pressed, until it comes back from the host
        uint32_t mine_end = 0;
        std::vector<Message> messages;
        std::vector<std::string> outbox;         // For the host
        uint8_t said = 0;
        bool behind = false;                     // The host plays without this device until it catches up
        bool alone = false;                      // The host isn't coming back
        std::atomic<bool> suspended{ false };
        uint32_t used = 0;                       // Last step that the game asked for
        int paused_by = -1;                      // Who opened the pause menu, and when. Nobody else can close it.
        uint32_t paused_step = 0;
        uint32_t check_step[kMaxPlayers] = {}, check_value[kMaxPlayers] = {};
        uint32_t checked = 0;
        std::atomic<uint32_t> different{ 0 };
        int64_t sent = 0;
        bool dirty = false;

        std::atomic<uint32_t> held{ 0 }, pressed{ 0 };
        std::atomic<int> combo{ 0 };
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
        void u64(uint64_t v) { u32(uint32_t(v >> 32)); u32(uint32_t(v)); }
        void text(const std::string& v) { u8(uint8_t(v.size())); data.insert(data.end(), v.begin(), v.end()); }
    };
    struct Reader {
        const uint8_t* data;
        size_t size, at = 0;
        bool good = true;
        uint8_t u8() { if (at >= size) { good = false; return 0; } return data[at++]; }
        uint16_t u16() { const uint16_t high = u8(); return uint16_t(high << 8 | u8()); }
        uint32_t u32() { const uint32_t high = u16(); return high << 16 | u16(); }
        uint64_t u64() { const uint64_t high = u32(); return high << 32 | u32(); }
        std::string text() {
            const size_t length = u8();
            if (length > size - at) { good = false; return {}; }
            at += length;
            return std::string(reinterpret_cast<const char*>(data + at - length), length);
        }
    };

    // Short, in one line, and without half of a character at the end.
    std::string clean_name(const std::string& text, size_t limit = kNameBytes) {
        std::string name;
        for (const char c : text) if (uint8_t(c) >= 0x20 && c != 0x7F) name += c;
        if (name.size() > limit) {
            size_t end = limit;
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

    // Test switch: V8_NET_CUT="step:milliseconds" loses the signal for that long from that step of the match.
    bool signal_cut() {
        static const char* text = std::getenv("V8_NET_CUT");
        if (text == nullptr) return false;
        static unsigned step = 0, length = 0;
        static const bool valid = std::sscanf(text, "%u:%u", &step, &length) == 2;
        static int64_t since = 0;
        if (valid && since == 0 && s.ready && s.used >= step) since = now_ms();
        return since != 0 && now_ms() - since < int64_t(length);
    }

    void send_to(const sockaddr_in& address, const Writer& w) {
        if (signal_cut()) return;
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

    uint32_t known(int player) { return uint32_t(s.pads[player].size()); }

    std::string name_of(int player) {
        return player == s.local ? s.config.name : s.config.host ? s.peers[player].name : s.names[player];
    }

    void add_message(Message::Kind kind, int player, const std::string& text = {}) {
        static const char* const names[] = { "says", "left", "lost the connection", "is away", "is back", "has a different match", "paused the match" };
        fprintf(stderr, "[Net] player %d %s\n", player + 1, names[int(kind)]);
        fflush(stderr);
        s.messages.push_back({ kind, player, text });
        s.dirty = true;
    }

    void write_pad(Writer& w, const Pad& pad) {
        w.u16(pad.buttons);
        w.u8(uint8_t(pad.x));
        w.u8(uint8_t(pad.y));
    }

    void send_inputs(const Peer& peer) {
        Writer w = packet(INPUT);
        for (int player = 0; player < kMaxPlayers; player++) w.u32(known(player));
        w.u8(uint8_t((s.suspended ? 1 : 0) | (peer.away ? 2 : 0)));
        w.u32(s.check_step[s.local]);
        w.u32(s.check_value[s.local]);
        // The host says the number of the first message that it sends, and the others how many they have.
        w.u32(s.config.host ? peer.messages : uint32_t(s.messages.size()));
        if (s.config.host) {
            // The messages that it doesn't have, in order. The rest go in the next packets.
            w.u8(peer.said);
            const size_t count = std::min<size_t>(s.messages.size() - std::min<size_t>(peer.messages, s.messages.size()), 3);
            w.u8(uint8_t(count));
            for (size_t i = 0; i < count; i++) {
                const Message& message = s.messages[peer.messages + i];
                w.u8(uint8_t(message.kind));
                w.u8(uint8_t(message.player));
                w.text(message.text);
            }
            for (int player = 0; player < s.players; player++) {
                const uint32_t from = peer.acked[player];
                const uint32_t count = std::min(known(player) - std::min(from, known(player)), kMaxSteps);
                if (count == 0) continue;
                w.u8(uint8_t(player));
                w.u8(uint8_t(count));
                w.u32(from);
                for (uint32_t i = 0; i < count; i++) write_pad(w, s.pads[player][from + i]);
            }
        } else {
            w.u8(s.said);
            w.u8(s.outbox.empty() ? 0 : 1);
            if (!s.outbox.empty()) w.text(s.outbox.front());
            const uint32_t from = known(s.local);
            const uint32_t count = std::min(s.mine_end - std::min(from, s.mine_end), kMaxSteps);
            if (count > 0) {
                w.u8(uint8_t(s.local.load()));
                w.u8(uint8_t(count));
                w.u32(from);
                for (uint32_t i = 0; i < count; i++) write_pad(w, s.mine[(from + i) % kHistory]);
            }
        }
        send_to(peer.address, w);
    }

    bool same(const sockaddr_in& a, const sockaddr_in& b) {
        return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
    }

    void write_items(Writer& w, const std::vector<Item>& items) {
        w.u8(uint8_t(items.size()));
        for (const Item& item : items) {
            w.u64(item.id);
            w.u32(item.size);
        }
    }

    std::vector<Item> read_items(Reader& r, size_t limit) {
        const size_t count = r.u8();
        std::vector<Item> items;
        if (count > limit) r.good = false;
        for (size_t i = 0; i < count && r.good; i++) {
            const uint64_t id = r.u64();
            items.push_back({ id, r.u32() });
        }
        return items;
    }

    // A list of cars in a number, so that a player can say which one it has. Never 0.
    uint32_t mark_of(const std::vector<Item>& items) {
        uint32_t mark = 0x811C9DC5;
        for (const Item& item : items) for (int shift = 0; shift < 64; shift += 8) mark = (mark ^ uint8_t(item.id >> shift)) * 0x01000193;
        return mark | 1;
    }

    bool list_here() {
        return std::all_of(s.list.begin(), s.list.end(), [](const Item& item) { return s.known[item.id] == Known::Here; });
    }

    // The host puts together the cars of everybody who is in the room.
    void gather() {
        std::vector<Item> list;
        s.wanted.clear();
        s.refused = 0;
        uint64_t total = 0;
        std::set<uint64_t> seen;
        const auto add = [&](const Item& item, int from) {
            if (!seen.insert(item.id).second) return;
            const Known known = s.known[item.id];
            if (known == Known::Bad || item.size == 0 || item.size > kMaxItemBytes || total + item.size > kMaxAllBytes || list.size() + s.wanted.size() >= kMaxItems) {
                s.refused++;
                return;
            }
            total += item.size;
            if (known == Known::Here) list.push_back(item);
            else s.wanted.push_back({ item, from });
        };
        for (const Item& item : s.library.own) add(item, 0);
        for (int i = 1; i < s.config.players; i++) if (s.peers[i].present) for (const Item& item : s.peers[i].own) add(item, i);
        s.list = std::move(list);
    }

    // How much of the cars this device has
    int own_percent() {
        uint64_t total = 0, here = s.download.bytes;
        const auto add = [&](const Item& item) {
            total += item.size;
            if (s.known[item.id] == Known::Here) here += item.size;
        };
        for (const Item& item : s.list) add(item);
        for (const auto& [item, from] : s.wanted) add(item);
        const bool whole = s.wanted.empty() && list_here();
        return whole ? 100 : total == 0 ? 0 : int(std::min<uint64_t>(here * 100 / total, 99));
    }

    // Everybody has all the cars. Only the host knows.
    bool shared() {
        if (!s.wanted.empty()) return false;
        for (int i = 1; i < s.config.players; i++) if (s.peers[i].present && s.peers[i].complete != mark_of(s.list)) return false;
        return true;
    }

    // Asks for the first parts that are missing, all at once. Without an answer, it does it again.
    void ask_parts(int64_t now) {
        Download& d = s.download;
        const uint32_t count = uint32_t(d.got.size());
        uint32_t first = 0;
        while (first < count && d.got[first]) first++;
        uint64_t mask = 0;
        d.asked = 0;
        for (uint32_t i = 0; i < kWindow && first + i < count; i++) {
            if (d.got[first + i]) continue;
            mask |= uint64_t(1) << i;
            d.asked++;
        }
        d.heard = now;
        Writer w = packet(ASK);
        w.u64(d.item.id);
        w.u32(first);
        w.u64(mask);
        send_to(s.peers[d.from].address, w);
    }

    void get_cars(int64_t now) {
        Download& d = s.download;
        const auto wants = [&](const Item& item, int from) { return s.known[item.id] == Known::Missing && s.peers[from].present; };
        std::vector<std::pair<Item, int>> wanted = s.wanted;
        if (!s.config.host) for (const Item& item : s.list) wanted.push_back({ item, 0 });
        const auto current = std::find_if(wanted.begin(), wanted.end(), [&](const auto& w) { return w.first.id == d.item.id && w.first.size == d.item.size && w.second == d.from; });
        if (d.item.size != 0 && (current == wanted.end() || !wants(d.item, d.from))) d = {};
        if (d.item.size == 0) {
            for (const auto& [item, from] : wanted) {
                if (!wants(item, from) || item.size == 0 || item.size > kMaxItemBytes) continue;
                d.item = item;
                d.from = from;
                d.data.resize(item.size);
                d.missing = uint32_t((item.size + kPartBytes - 1) / kPartBytes);
                d.got.assign(d.missing, false);
                break;
            }
            if (d.item.size == 0) return;
        }
        if (d.missing > 0 && (d.asked <= 0 || now - d.heard >= kPartMs)) ask_parts(now);
    }

    void receive_part(const sockaddr_in& from, Reader& r) {
        Download& d = s.download;
        const uint64_t id = r.u64();
        const uint32_t part = r.u32();
        if (!r.good || d.item.size == 0 || id != d.item.id || !same(from, s.peers[d.from].address) || part >= d.got.size() || d.got[part]) return;
        const size_t at = size_t(part) * kPartBytes, length = std::min<size_t>(kPartBytes, d.item.size - at);
        if (r.size - r.at != length) return;
        std::memcpy(d.data.data() + at, r.data + r.at, length);
        d.got[part] = true;
        d.missing--;
        d.asked--;
        d.bytes += uint32_t(length);
        d.heard = now_ms();
        if (d.missing > 0 && d.asked <= 0) ask_parts(d.heard);
    }

    void send_parts(const sockaddr_in& to, Reader& r) {
        const uint64_t id = r.u64();
        const uint32_t first = r.u32();
        const uint64_t mask = r.u64();
        bool friendly = false;
        for (const Peer& peer : s.peers) friendly |= peer.present && same(peer.address, to);
        if (!r.good || !friendly) return;
        auto file = std::find_if(s.served.begin(), s.served.end(), [&](const auto& f) { return f.first == id; });
        if (file == s.served.end()) {
            const auto offered = [&](const std::vector<Item>& items) { return std::any_of(items.begin(), items.end(), [&](const Item& item) { return item.id == id; }); };
            std::string data;
            if (!offered(s.list) && !offered(s.library.own)) return;
            if (!s.library.read || !s.library.read(id, data)) {
                // It has changed since it was announced.
                s.known[id] = Known::Bad;
                std::erase_if(s.library.own, [&](const Item& item) { return item.id == id; });
                return;
            }
            if (s.served.size() >= 4) s.served.erase(s.served.begin());
            s.served.push_back({ id, std::move(data) });
            file = s.served.end() - 1;
        }
        const std::string& data = file->second;
        for (uint32_t i = 0; i < kWindow; i++) {
            const size_t at = (size_t(first) + i) * kPartBytes;
            if ((mask >> i & 1) == 0 || at >= data.size()) continue;
            Writer w = packet(PART);
            w.u64(id);
            w.u32(first + i);
            w.data.insert(w.data.end(), data.begin() + at, data.begin() + std::min(at + kPartBytes, data.size()));
            send_to(to, w);
        }
    }

    // One of the slow tasks: looking for a car in this device, or checking the one that has just arrived. Without the lock, so
    // that the rest goes on.
    void check_car(std::unique_lock<std::mutex>& lock) {
        uint64_t id = 0;
        std::string data;
        if (s.download.item.size != 0 && s.download.missing == 0) {
            id = s.download.item.id;
            data = std::move(s.download.data);
        } else {
            const auto unknown = [&](const Item& item) { if (id == 0 && s.known[item.id] == Known::Unknown) id = item.id; };
            for (const Item& item : s.list) unknown(item);
            for (const auto& [item, from] : s.wanted) unknown(item);
            if (id == 0) return;
        }
        const auto has = s.library.has;
        const auto add = s.library.add;
        const int64_t start = now_ms();
        lock.unlock();
        const Known known = !data.empty() ? (add && add(id, data) ? Known::Here : Known::Bad) : has && has(id) ? Known::Here : Known::Missing;
        lock.lock();
        s.known[id] = known;
        if (!data.empty()) s.download = {};
        // What it took isn't the fault of the others.
        for (Peer& peer : s.peers) if (peer.present) peer.heard += now_ms() - start;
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
        w.u8(uint8_t(s.percent));
        w.u8(uint8_t(std::min(s.refused, 255)));
        write_items(w, s.list);
        w.text(s.progress);
        send_to(s.peers[player].address, w);
    }

    void refuse(const sockaddr_in& to, Reason reason) {
        Writer w = packet(REFUSED);
        w.u8(uint8_t(reason));
        send_to(to, w);
    }

    // The place of a player that isn't answering is kept for the one that comes back with the same name.
    int place_to_return(const std::string& name) {
        for (int i = 1; s.ready && i < s.players; i++) if ((s.peers[i].away || s.peers[i].gone) && s.peers[i].name == name) return i;
        return 0;
    }

    void answer_search(const sockaddr_in& to, Reader& r) {
        if (!s.config.host) return;
        const uint32_t version = r.u32();
        const std::string name = version == kVersion ? clean_name(r.text()) : std::string();
        Writer w = packet(ROOM);
        w.u32(kVersion);
        w.u8(uint8_t(present_players()));
        w.u8(uint8_t(s.config.players));
        w.u8(!s.ready ? 0 : place_to_return(name) != 0 ? 2 : 1);
        w.text(s.config.name);
        w.u8(kGame); // At the end: other versions read the rest
        send_to(to, w);
    }

    void receive_room(uint32_t id, const sockaddr_in& from, Reader& r) {
        Found found;
        const uint32_t version = r.u32();
        found.room.players = r.u8();
        found.room.limit = r.u8();
        const int playing = r.u8();
        found.room.name = clean_name(r.text());
        if (!r.good) return;
        if (version == kVersion) found.room.game = std::min<int>(r.u8(), 1);
        found.room.address = address_text(from);
        if (found.room.name.empty()) found.room.name = found.room.address;
        found.room.problem = version != kVersion ? Reason::OtherVersion : playing == 2 ? Reason::Return : playing ? Reason::Playing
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
        for (std::vector<Pad>& pads : s.pads) pads.assign(size_t(delay), Pad{});
        s.mine_end = uint32_t(delay);
        for (Peer& peer : s.peers) std::fill(std::begin(peer.acked), std::end(peer.acked), uint32_t(delay));
    }

    void receive_hello(const sockaddr_in& from, Reader& r) {
        if (!s.config.host) return;
        if (r.u32() != kVersion) {
            refuse(from, Reason::OtherVersion);
            return;
        }
        if (r.u8() != kGame) {
            refuse(from, Reason::OtherGame);
            return;
        }
        const std::string name = clean_name(r.text());
        const std::vector<Item> own = read_items(r, kMaxOwn);
        const uint32_t complete = r.u32();
        const int percent = std::min<int>(r.u8(), 100);
        std::vector<uint64_t> bad(std::min<size_t>(r.u8(), kMaxItems));
        for (uint64_t& id : bad) id = r.u64();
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
        if (const int place = player == 0 ? place_to_return(name) : 0; place != 0) {
            // It starts from the beginning: it computes the whole match again until it reaches the others.
            Peer& peer = s.peers[place];
            peer.address = from;
            peer.gone = peer.suspended = false;
            peer.away = true;
            peer.messages = 0;
            peer.said = 0;
            std::fill(std::begin(peer.acked), std::end(peer.acked), uint32_t(s.config.delay));
            player = place;
            fprintf(stderr, "[Net] player %d is coming back\n", place + 1);
        }
        if (player == 0) {
            refuse(from, s.ready ? Reason::Playing : Reason::Full);
            return;
        }
        s.peers[player].heard = now_ms();
        s.peers[player].own = own;
        s.peers[player].complete = complete;
        s.peers[player].percent = percent;
        if (!s.ready) {
            // What isn't valid for one isn't for anybody.
            for (const uint64_t id : bad) s.known[id] = Known::Bad;
            gather();
        }
        s.peers[player].name = name.empty() ? "P" + std::to_string(player + 1) : name;
        if (!s.config.room && present_players() == s.config.players && shared() && !s.ready.exchange(true)) {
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
        const int percent = std::min<int>(r.u8(), 100), refused = r.u8();
        std::vector<Item> list = read_items(r, kMaxItems);
        const std::string progress = r.text();
        if (s.config.host || s.ready || s.state == State::Failed || !r.good || version != kVersion || players < 2 || players > kMaxPlayers || player < 1 || player >= players || delay > 30) return;
        s.id = id;
        s.seed = seed;
        s.local = player;
        s.percent = percent;
        s.refused = refused;
        s.list = std::move(list);
        s.peers[0].present = true;
        s.peers[0].heard = now_ms();
        std::copy(std::begin(names), std::end(names), std::begin(s.names));
        s.state = State::Waiting;
        begin(players, delay);
        // Coming back to a match, the cars may not be here yet.
        if (ready && list_here()) {
            v8::save::borrow(progress);
            s.state = State::Ready;
            s.ready = true;
            fprintf(stderr, "[Net] joined as player %d of %d, delay %d, %zu shared cars\n", player + 1, players, delay, s.list.size());
        }
    }

    void compare(int player) {
        const uint32_t step = s.check_step[s.local];
        if (step == 0 || step != s.check_step[player] || step <= s.checked) return;
        s.checked = step;
        const bool equal = s.check_value[s.local] == s.check_value[player];
        if (!equal) {
            s.different = step;
            static uint32_t told = 0;
            if (s.config.host && told == 0) add_message(Message::Kind::Different, player);
            told = step;
        }
        if (!equal || step % 600 == 0) {
            fprintf(stderr, "[Net] step %u: %s\n", step, equal ? "same match" : "THE MATCHES ARE DIFFERENT");
            fflush(stderr);
        }
    }

    // What a player that isn't answering presses: nothing. If it left the pause menu open, START closes it, or the match would be over.
    Pad absent_pad(int player, uint32_t step) {
        Pad pad;
        if (s.paused_by == player && step > s.paused_step + 60 && step % 60 < 6) pad.buttons = 0x1000;
        return pad;
    }

    void fill_away(uint32_t end) {
        for (int player = 1; player < s.players; player++) {
            if (!s.peers[player].away && !s.peers[player].gone) continue;
            for (; known(player) < end; s.dirty = true) s.pads[player].push_back(absent_pad(player, known(player)));
        }
    }

    void receive_input(int sender, const sockaddr_in& from, Reader& r) {
        const int index = s.config.host ? sender : 0;
        if (sender < 0 || sender >= s.players || (!s.config.host && sender != 0) || (s.config.host && sender == 0)) return;
        Peer& peer = s.peers[index];
        if (!peer.present || peer.gone) return;
        if (!same(peer.address, from)) {
            // The network may give it another address when the signal is back. Only who was in the match knows its number.
            if (!s.config.host || !peer.away) return;
            peer.address = from;
        }
        uint32_t acked[kMaxPlayers];
        for (uint32_t& step : acked) step = r.u32();
        const uint8_t flags = r.u8();
        const uint32_t check_step = r.u32(), check_value = r.u32(), messages = r.u32();
        const uint8_t said = r.u8(), count = r.u8();
        if (!r.good) return;
        peer.heard = now_ms();
        peer.suspended = (flags & 1) != 0;
        if (!s.config.host) s.behind = (flags & 2) != 0;
        for (int player = 0; player < s.players; player++) {
            // Packets may arrive in any order: never go back.
            if (acked[player] > peer.acked[player] && acked[player] <= known(player)) peer.acked[player] = acked[player];
        }
        if (check_step > s.check_step[sender]) {
            s.check_step[sender] = check_step;
            s.check_value[sender] = check_value;
            compare(sender);
        }
        if (s.config.host) {
            if (messages > peer.messages && messages <= s.messages.size()) peer.messages = messages;
            if (count > 0) {
                const std::string text = clean_name(r.text(), kTextBytes);
                if (!r.good) return;
                if (said == peer.said && !text.empty()) {
                    peer.said++;
                    add_message(Message::Kind::Text, sender, text);
                }
            }
        } else {
            // The host has one more of the messages of this device.
            if (said == uint8_t(s.said + 1) && !s.outbox.empty()) {
                s.outbox.erase(s.outbox.begin());
                s.said++;
            }
            for (int i = 0; i < count; i++) {
                const uint8_t kind = r.u8(), player = r.u8();
                const std::string text = clean_name(r.text(), kTextBytes);
                if (!r.good || kind > uint8_t(Message::Kind::Paused) || player >= s.players) return;
                if (size_t(messages) + size_t(i) == s.messages.size()) s.messages.push_back({ Message::Kind(kind), player, text });
            }
        }
        while (r.at < r.size) {
            const int player = r.u8();
            const uint32_t steps = r.u8(), first = r.u32();
            if (!r.good || player >= s.players || steps > kMaxSteps || (s.config.host && player != sender)) return;
            for (uint32_t i = 0; i < steps; i++) {
                Pad pad;
                pad.buttons = r.u16();
                pad.x = int8_t(r.u8());
                pad.y = int8_t(r.u8());
                if (!r.good) return;
                // In order and without holes. The host doesn't need more than a few steps ahead.
                if (first + i != known(player) || (s.config.host && known(player) >= s.used + kHistory / 2)) continue;
                s.pads[player].push_back(pad);
                s.dirty = true;
                if (s.config.host && peer.away && !peer.suspended) {
                    peer.away = false;
                    add_message(Message::Kind::Back, sender);
                }
            }
        }
    }

    void receive_bye(uint32_t id, const sockaddr_in& from) {
        if (id != s.id) return;
        for (int i = s.config.host ? 1 : 0; i < (s.config.host ? s.config.players : 1); i++) {
            Peer& peer = s.peers[i];
            if (!peer.present || peer.gone || !same(peer.address, from)) continue;
            if (!s.ready) {
                fprintf(stderr, "[Net] player %d left\n", i + 1);
                if (s.config.host) peer = {};
                else fail(Reason::Closed);
                continue;
            }
            peer.gone = true;
            if (!s.config.host) s.alone = true;
            add_message(Message::Kind::Left, i);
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
        else if (type == SEARCH) answer_search(from, r);
        else if (type == BYE) receive_bye(id, from);
        else if (type == REFUSED && s.state == State::Joining && s.config.room && same(from, s.peers[0].address)) fail(Reason(r.u8()));
        else if (type == HELLO) receive_hello(from, r);
        else if (type == WELCOME && !s.config.host && same(from, s.peers[0].address)) receive_welcome(id, r);
        else if (type == ASK && id == s.id) send_parts(from, r);
        else if (type == PART && id == s.id && !s.ready) receive_part(from, r);
        else if (type == INPUT && id == s.id && s.ready) receive_input(sender, from, r);
    }

    void send_all() {
        const int64_t now = now_ms();
        s.sent = now;
        s.dirty = false;
        for (int i = s.config.host ? 1 : 0; i < (s.config.host ? s.players.load() : 1); i++) {
            Peer& peer = s.peers[i];
            // Without an answer, it's enough to try from time to time.
            const bool silent = now - peer.heard >= kLostMs;
            if (!peer.present || peer.gone || (silent && now - peer.sent < kRetryMs)) continue;
            peer.sent = now;
            send_inputs(peer);
        }
    }

    void watch_peers(int64_t now) {
        if (!s.config.host) {
            if (s.alone || now - s.peers[0].heard < kAloneMs) return;
            s.alone = true;
            add_message(Message::Kind::Left, 0);
            return;
        }
        for (int i = 1; i < s.players; i++) {
            Peer& peer = s.peers[i];
            const bool silent = now - peer.heard >= kLostMs;
            if (peer.away || peer.gone || (!silent && !peer.suspended)) continue;
            peer.away = true;
            add_message(silent ? Message::Kind::Lost : Message::Kind::Suspended, i);
        }
        fill_away(s.used + uint32_t(s.config.delay) + 1);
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
            w.text(s.config.name);
            for (const sockaddr_in& target : s.targets) send_to(target, w);
        } else if (s.config.host) {
            for (int i = 1; s.config.room && i < s.config.players; i++) {
                if (!s.peers[i].present || now - s.peers[i].heard < kRoomMs) continue;
                fprintf(stderr, "[Net] player %d is gone\n", i + 1);
                s.peers[i] = {};
            }
            gather();
            s.percent = own_percent();
            for (int i = 1; i < s.config.players; i++) {
                const Peer& peer = s.peers[i];
                if (peer.present && peer.complete != mark_of(s.list)) s.percent = std::min({ s.percent, peer.percent, 99 });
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
            w.u8(kGame);
            w.text(s.config.name);
            write_items(w, s.library.own);
            w.u32(s.peers[0].present && list_here() ? mark_of(s.list) : 0);
            w.u8(uint8_t(own_percent()));
            std::vector<uint64_t> bad;
            for (const Item& item : s.list) if (s.known[item.id] == Known::Bad) bad.push_back(item.id);
            w.u8(uint8_t(bad.size()));
            for (const uint64_t id : bad) w.u64(id);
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
            if (size > 0 && !signal_cut()) receive(buffer, size_t(size), from);

            std::unique_lock<std::mutex> lock(s.mutex);
            const int64_t now = now_ms();
            if (!s.ready) {
                before_match(now);
                if (s.state != State::Searching && s.state != State::Failed) {
                    get_cars(now);
                    check_car(lock);
                }
                continue;
            }
            watch_peers(now);
            // What arrives goes back at once, because everybody waits for it. The rest is repeated in case it was lost.
            if ((s.config.host && s.dirty) || now - s.sent >= kResendMs) send_all();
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
        const int room = 1024 * 1024; // The parts of a car arrive all at once
        setsockopt(s.socket, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&room), sizeof(room));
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
        s.known.clear();
        s.list.clear();
        s.wanted.clear();
        s.served.clear();
        s.download = {};
        s.refused = 0;
        s.percent = 100;
        s.id = s.seed = s.used = s.checked = s.different = 0;
        for (std::vector<Pad>& pads : s.pads) pads.clear();
        s.mine_end = 0;
        s.messages.clear();
        s.outbox.clear();
        s.said = 0;
        s.alone = s.behind = false;
        s.paused_by = -1;
        s.suspended = false;
        std::fill(std::begin(s.check_step), std::end(s.check_step), 0u);
        std::fill(std::begin(s.check_value), std::end(s.check_value), 0u);
        s.dirty = false;
        s.held = s.pressed = 0;
        s.combo = 0;
        s.stick = 0;
        s.sent = 0;
        s.started = now_ms();
    }
}

bool parse(const std::string& text, Config& config) {
    if (const char* name = std::getenv("V8_NAME")) config.name = name;
    if (text.rfind("host", 0) == 0) {
        config.host = true;
        int players = 2, delay = config.delay, port = config.port;
        std::sscanf(text.c_str(), "host:%d:%d:%d", &players, &delay, &port);
        if (port > 0 && port < 65536) config.port = uint16_t(port);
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
        for (const Item& item : s.library.own) s.known[item.id] = Known::Here;
        std::random_device random;
        s.id = random();
        s.seed = random() | 1;
        s.progress = v8::save::data();
        s.state = State::Waiting;
        begin(config.players, config.delay);
    } else {
        for (const Item& item : s.library.own) s.known[item.id] = Known::Here;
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

bool search(const std::string& name) {
    if (s.running) return false;
    clear();
    s.config = {};
    s.config.name = clean_name(name);
    if (!open_socket(0)) return false;
    std::vector<sockaddr_in> own;
    networks(own, s.targets);
    sockaddr_in extra{};
    extra.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    s.targets.push_back(extra);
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
    gather();
    if (!shared()) return false;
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
    for (int i = 1; i < count; i++) {
        s.peers[i].heard = now_ms();
        send_welcome(i);
    }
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
    const Sharing cars = sharing();
    text += "S\t" + std::to_string(cars.percent) + "\t" + std::to_string(cars.items) + "\t" + std::to_string(cars.refused) + "\n";
    for (const Player& player : roster()) text += "P\t" + std::to_string(player.number) + "\t" + (player.local ? "1" : "0") + "\t" + player.name + "\n";
    for (const Room& room : rooms()) {
        text += "R\t" + room.address + "\t" + std::to_string(room.players) + "\t" + std::to_string(room.limit) + "\t"
            + std::to_string(int(room.problem)) + "\t" + std::to_string(room.game) + "\t" + room.name + "\n";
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
        for (const Peer& peer : s.peers) if (peer.present && !peer.gone) send_to(peer.address, packet(BYE));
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

void set_library(Library library) {
    std::lock_guard<std::mutex> lock(s.mutex);
    if (library.own.size() > kMaxOwn) library.own.resize(kMaxOwn);
    s.library = std::move(library);
}

std::vector<uint64_t> items() {
    std::lock_guard<std::mutex> lock(s.mutex);
    std::vector<uint64_t> list;
    for (const Item& item : s.list) list.push_back(item.id);
    return list;
}

Sharing sharing() {
    std::lock_guard<std::mutex> lock(s.mutex);
    return { s.percent, int(s.list.size() + s.wanted.size()), s.refused };
}

uint32_t seed() { return s.seed; }

void capture(uint16_t buttons, float x, float y) {
    int8_t stick_x = 0, stick_y = 0;
    convert_to_n64_range(x, y, stick_x, stick_y);
    s.held = buttons;
    s.pressed.fetch_or(buttons);
    s.stick = (uint8_t(stick_x) << 8) | uint8_t(stick_y);
}

void capture_combo(int combo) {
    s.combo = combo;
}

void push_local(uint32_t step) {
    Pad pad;
    pad.buttons = uint16_t(s.pressed.exchange(0) | s.held | uint32_t(s.combo.exchange(0)) << Pad::kComboShift);
    const int stick = s.stick;
    pad.x = int8_t(stick >> 8);
    pad.y = int8_t(stick);
    std::lock_guard<std::mutex> lock(s.mutex);
    const uint32_t target = step + uint32_t(s.config.delay);
    s.used = step;
    if (s.config.host) {
        if (known(0) != target) return;
        s.pads[0].push_back(pad);
        fill_away(target + 1);
    } else {
        s.mine[target % kHistory] = pad;
        s.mine_end = target + 1;
        for (; s.alone && known(s.local) <= target;) s.pads[s.local].push_back(known(s.local) == target ? pad : Pad{});
    }
    send_all();
}

bool read(uint32_t step, Pad pads[kMaxPlayers]) {
    std::lock_guard<std::mutex> lock(s.mutex);
    s.used = step;
    for (int player = 0; player < s.players; player++) {
        if (s.alone) while (known(player) <= step) s.pads[player].push_back(absent_pad(player, known(player)));
        if (step >= known(player)) return false;
        pads[player] = s.pads[player][step];
    }
    return true;
}

void set_paused(int player) {
    std::lock_guard<std::mutex> lock(s.mutex);
    if (player >= s.players || player == s.paused_by) return; // The second game says it on every frame
    s.paused_by = player;
    s.paused_step = s.used;
    if (player >= 0 && (s.config.host || s.alone)) add_message(Message::Kind::Paused, player);
}

uint32_t pending(uint32_t step) {
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.config.host || s.alone || !s.behind || !s.ready) return 0;
    uint32_t end = UINT32_MAX;
    for (int player = 0; player < s.players; player++) end = std::min(end, known(player));
    return end > step ? end - step : 0;
}

void set_suspended(bool suspended) {
    s.suspended = suspended;
}

void say(const std::string& text) {
    const std::string line = clean_name(text, kTextBytes);
    std::lock_guard<std::mutex> lock(s.mutex);
    if (line.empty() || !s.ready) return;
    if (s.config.host || s.alone) add_message(Message::Kind::Text, s.local, line);
    else if (s.outbox.size() < 16) s.outbox.push_back(line);
}

std::vector<Message> messages(size_t from) {
    std::lock_guard<std::mutex> lock(s.mutex);
    return from < s.messages.size() ? std::vector<Message>(s.messages.begin() + ptrdiff_t(from), s.messages.end()) : std::vector<Message>();
}

std::string player_name(int player) {
    std::lock_guard<std::mutex> lock(s.mutex);
    return player >= 0 && player < s.players ? name_of(player) : std::string();
}

int trouble() {
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.ready || s.config.host || s.alone) return 0;
    return now_ms() - s.peers[0].heard >= kLostMs ? 1 : s.peers[0].suspended ? 2 : s.behind ? 3 : 0;
}

std::string describe_match(size_t from) {
    std::string text = std::to_string(ready() ? trouble() : -1) + "\n";
    for (const Message& message : messages(from)) text += std::to_string(int(message.kind)) + "\t" + (message.player == s.local ? "1" : "0") + "\t" + player_name(message.player) + "\t" + message.text + "\n";
    return text;
}

void check(uint32_t step, uint32_t fingerprint) {
    std::lock_guard<std::mutex> lock(s.mutex);
    s.check_step[s.local] = step;
    s.check_value[s.local] = fingerprint;
    for (int player = 0; player < s.players; player++) if (player != s.local) compare(player);
}
}
