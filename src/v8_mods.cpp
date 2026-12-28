// What the users make: which cars and tracks there are, how they travel to other players and how the cars become models of the game.
// Their files are read in v8_car.cpp and v8_track.cpp. The formats are explained in docs/COCHES_PROPIOS.md and docs/PISTAS_PROPIAS.md.

#include "v8_car.h"
#include "v8_hooks.h"
#include "v8_net.h"
#include "v8_track.h"

#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>

namespace {
    using namespace v8::car;
    using v8::mods::Car;
    using Ready = std::shared_ptr<const Loaded>;

    // Every car and track that can be used now, by the fingerprint of its package: the ones of this device and the ones that other players
    // have shared. The network has its own thread.
    struct Known { Ready car; v8::track::Ready track; std::filesystem::path folder; std::vector<std::string> files; uint32_t size = 0; };
    std::mutex g_mutex;
    std::map<uint64_t, Known> g_known;
    std::vector<uint64_t> g_own;      // In the order of the selector
    std::filesystem::path g_cache;

    std::vector<Ready> g_loaded;      // The ones of the selector
    std::vector<Car> g_cars;
    int g_chosen[4] = { -1, -1, -1, -1 };
    bool g_forced = false; // By V8_CAR

    // A car or a track is its files, and only the ones that its reader asks for. That is what travels to the other devices, in a
    // package: V8CAR or V8TRK and the version, its name, number of files and, for each one in order, its name and its content.
    constexpr char kPackage[] = "V8CAR\1", kTrackPackage[] = "V8TRK\1";
    constexpr size_t kMost = 32, kTracks = 12; // How many can be shared, and how many of them are always for the tracks
    constexpr size_t kMaxCache = 256 * 1024 * 1024;

    std::string pack(const std::string& id, const Files& files, bool track) {
        std::string data(track ? kTrackPackage : kPackage, sizeof(kPackage) - 1);
        const auto text = [&](const std::string& t) { data += char(t.size()); data += t; };
        text(id);
        data += char(files.size());
        for (const auto& [name, content] : files) {
            text(name);
            for (int shift = 24; shift >= 0; shift -= 8) data += char(content.size() >> shift);
            data += content;
        }
        return data;
    }

    // Everything is checked, as it may come from another person.
    bool unpack(const std::string& data, std::string& id, Files& files) {
        size_t at = sizeof(kPackage) - 1;
        if (data.size() > kMaxPackage || (data.compare(0, at, kPackage, at) != 0 && data.compare(0, at, kTrackPackage, at) != 0)) return false;
        const auto take = [&](size_t size, std::string& out) {
            if (size > data.size() - at) return false;
            out.assign(data, at, size);
            at += size;
            return true;
        };
        const auto text = [&](std::string& out) { return at < data.size() && take(uint8_t(data[at++]), out); };
        if (!text(id) || !plain_name(id) || at >= data.size()) return false;
        const size_t count = uint8_t(data[at++]);
        if (count > kMaxFiles) return false;
        std::string last;
        for (size_t i = 0; i < count; i++) {
            std::string name, length, content;
            if (!text(name) || !file_name(name) || (i > 0 && name <= last) || !take(4, length)) return false;
            uint32_t size = 0;
            for (unsigned char c : length) size = size << 8 | c;
            if (size > kMaxFile || !take(size, content)) return false;
            files[name] = std::move(content);
            last = name;
        }
        return at == data.size();
    }

    // From here on, the model for the game. Its memory only has 8 MB and is full, so the cars go above.
    constexpr uint32_t kSounds = 0x808A0000;
    constexpr uint32_t kData = 0x80FF1000; // After the names of the selector
    constexpr uint32_t kRoom = 0x80B00000, kRoomSize = 0x130000; // For each player
    constexpr float kUnit = 256.0f; // The places of the pieces have 8 bits more than the points

    struct Builder {
        std::vector<uint8_t> bytes;
        uint32_t address;
        explicit Builder(uint32_t address) : address(address) {}
        uint32_t here() const { return address + uint32_t(bytes.size()); }
        void half(int value) { bytes.push_back(uint8_t(value >> 8)); bytes.push_back(uint8_t(value)); }
        void word(uint32_t value) { half(int(value >> 16)); half(int(value & 0xFFFF)); }
        void align() { while (bytes.size() % 16 != 0) bytes.push_back(0); }
        void set(uint32_t at, uint32_t value) { for (int i = 0; i < 4; i++) bytes[at - address + i] = uint8_t(value >> (24 - i * 8)); }
    };

    struct Point {
        int16_t p[3], t[2];
        int8_t n[3];
        bool operator==(const Point& o) const { return std::memcmp(p, o.p, sizeof(p)) == 0 && std::memcmp(t, o.t, sizeof(t)) == 0 && std::memcmp(n, o.n, sizeof(n)) == 0; }
    };

    // A model with its list for the graphics chip, and copies of it that only change the colors. Returns their addresses.
    // Each entry of colors has the ones of all the tiles.
    std::vector<uint32_t> build_model(Builder& out, const std::vector<Drawn>& faces, const std::vector<uint32_t>& pixels, const std::vector<std::vector<uint32_t>>& colors, float scale, Vec move) {
        struct Command { uint32_t a, b; int tile = -1; };
        std::vector<Command> list = { { 0xE7000000, 0 }, { 0xE200001C, 0x00553078 }, { 0xE3000A01, 0 }, { 0xD9FBFFFF, 0 }, { 0xD9FFFFFF, 0x00020400 }, { 0xFC127E24, 0xFFFFF3F9 }, { 0xD7000002, 0xFFFFFFFF } };
        std::vector<Point> points;
        size_t batch = 0; // First point of the group that is being filled
        std::vector<int> corners;
        float radius = 0.0f;
        const auto flush = [&] {
            const uint32_t count = uint32_t(points.size() - batch);
            if (count > 0) list.push_back({ 0x01000000 | count << 12 | count << 1, 0x01000000 | uint32_t(batch * 16) });
            const auto three = [&](size_t i) { return uint32_t(corners[i] * 2 << 16 | corners[i + 1] * 2 << 8 | corners[i + 2] * 2); };
            size_t i = 0;
            for (; i + 6 <= corners.size(); i += 6) list.push_back({ 0x06000000 | three(i), three(i + 3) });
            if (i < corners.size()) list.push_back({ 0x05000000 | three(i), 0 });
            corners.clear();
            batch = points.size();
        };
        int tile = -1;
        for (const Drawn& face : faces) {
            if (face.tile != tile) {
                flush();
                tile = face.tile;
                list.insert(list.end(), { { 0xE7000000, 0 }, { 0xFD100000, 0, tile }, { 0xE8000000, 0 }, { 0xF5000100, 0x07000000 }, { 0xE6000000, 0 }, { 0xF0000000, 0x0703C000 }, { 0xE7000000, 0 }, { 0xE3001001, 0x8000 },
                    { 0xFD500000, pixels[tile] & 0xFFFFFF }, { 0xF5500000, 0x07098260 }, { 0xE6000000, 0 }, { 0xF3000000, 0x073FF200 }, { 0xE7000000, 0 }, { 0xF5400800, 0x00098260 }, { 0xF2000000, 0x000FC0FC } });
            }
            Point made[3];
            for (int k = 0; k < 3; k++) {
                const Corner& c = face.c[k];
                const Vec p = c.p * scale + move, n = unit(c.n) * 127.0f;
                const auto shorter = [](float v) { return int16_t(std::clamp(std::lround(v), -32000L, 32000L)); };
                made[k] = { { shorter(p.x), shorter(p.y), shorter(p.z) }, { shorter(c.u * 32.0f - 16.0f), shorter(c.v * 32.0f - 16.0f) }, { int8_t(n.x), int8_t(n.y), int8_t(n.z) } };
                radius = std::max(radius, std::sqrt(dot(p, p)));
            }
            int index[3];
            for (int attempt = 0; attempt < 2; attempt++) {
                const size_t before = points.size();
                for (int k = 0; k < 3; k++) {
                    const auto it = std::find(points.begin() + batch, points.end(), made[k]);
                    index[k] = int(it - (points.begin() + batch));
                    if (it == points.end()) points.push_back(made[k]);
                }
                if (points.size() - batch <= 32) break;
                points.resize(before);
                flush();
            }
            corners.insert(corners.end(), index, index + 3);
        }
        flush();
        list.push_back({ 0xE7000000, 0 });
        list.push_back({ 0xDF000000, 0 });

        if (points.empty()) points.resize(3); // The game could look for one of them
        out.align();
        const uint32_t first_point = out.here();
        for (const Point& point : points) {
            for (int16_t v : point.p) out.half(v);
            out.half(0);
            for (int16_t v : point.t) out.half(v);
            for (int8_t v : point.n) out.bytes.push_back(uint8_t(v));
            out.bytes.push_back(255);
        }
        std::vector<uint32_t> made;
        for (const auto& own : colors) {
            out.align();
            made.push_back(out.here());
            out.word(uint32_t(points.size()));
            out.word(first_point);
            out.word(out.here() + 16);
            out.word(0);
            out.word(0);
            out.word(0x08000000 | std::min(uint32_t(radius), 0xFFFFu));
            for (const Command& command : list) { out.word(command.a); out.word(command.tile < 0 ? command.b : own[command.tile] & 0xFFFFFF); }
        }
        return made;
    }

    int g_shot_piece[4] = { -1, -1, -1, -1 };

    gpr place(uint32_t address) { return (gpr)(int32_t)address; }

    // The car of the base with another body. Everything that isn't the body stays: the wheels, the places of the weapons and the special one.
    bool build(uint8_t* rdram, const Loaded& car, uint32_t room, gpr model) {
        const gpr file = MEM_W(0, model);
        const int models = MEM_W(0, file), pieces = MEM_W(0x18, file);
        if (models <= 0 || models > 500 || pieces <= 0 || pieces > 500) return false;
        constexpr int kSize = 28;
        const auto piece = [&](int i) { return file + 0x1C + i * kSize; };
        const auto kind = [&](int i) { return MEM_HU(0, piece(i)); };
        const auto next = [&](int i) { const int n = MEM_HU(0x18, piece(i)); return n < pieces ? n : -1; };
        const auto child = [&](int i) { const int n = MEM_HU(0x1A, piece(i)); return n < pieces ? n : -1; };
        const int kBody = models, kDamaged = models + 1, kBurnt = models + 2, kEmpty = models + 3;

        // What each piece draws now: -1, the same.
        std::vector<int> other(pieces, -1);
        Vec low{ 1e9f, 1e9f, 1e9f }, high{ -1e9f, -1e9f, -1e9f };
        int front_piece = -1, anchors[4] = { -1, -1, -1, -1 };
        const auto where = [&](int i) { return Vec{ MEM_W(4, piece(i)) / kUnit, MEM_W(8, piece(i)) / kUnit, MEM_W(12, piece(i)) / kUnit }; };
        const auto measure = [&](int i) {
            const int number = kind(i) & 0x7FF;
            if (number >= models) return;
            const gpr drawn = MEM_W(number * 4, MEM_W(4, file)), points = MEM_W(4, drawn);
            const Vec at = where(i);
            // Each model has its own scale. Ours use 8 bits.
            const float unit = std::ldexp(1.0f, 8 - (MEM_BU(0x14, drawn) & 31));
            for (int k = 0; k < MEM_W(0, drawn); k++) {
                const Vec p = at + Vec{ float(MEM_H(k * 16, points)), float(MEM_H(k * 16 + 2, points)), float(MEM_H(k * 16 + 4, points)) } * unit;
                low = { std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z) };
                high = { std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z) };
            }
        };
        // The one of the menu is simpler: the body is the first piece, and the others hang from it.
        const bool menu = kind(0) < models;
        if (menu) {
            measure(0);
            low = low - where(0);
            high = high - where(0);
            front_piece = 0;
            other[0] = kBody;
        }
        int limit = pieces;
        for (int i = child(0); i >= 0 && limit-- > 0; i = next(i)) {
            const int type = kind(i) >> 12, id = MEM_HU(0x16, piece(i));
            if (kind(i) >= 0x8000 && kind(i) <= 0x8003 && anchors[kind(i) & 3] < 0) anchors[kind(i) & 3] = i;
            if (type == 0xC) other[i] = kBody;  // Seen from far away
            if (type == 0xF) other[i] = kBurnt; // What is left of it, with the places where its pieces jump
            if (menu && kind(i) < models) other[i] = kEmpty;
            if (menu || type != 0 || id > 2 || (kind(i) & 0x7FF) >= models) continue;
            // One of the three parts of the body: all of ours goes in the first one.
            measure(i);
            const bool first = id == 0 && front_piece < 0;
            if (first) front_piece = i;
            other[i] = first ? kBody : kEmpty;
            std::vector<int> below;
            if (child(i) >= 0) below.push_back(child(i));
            for (int turns = 0; !below.empty() && turns < pieces; turns++) {
                const int k = below.back();
                below.pop_back();
                const int below_type = kind(k) >> 12;
                if (below_type == 0 || below_type == 0xF) other[k] = first && below_type == 0xF ? kDamaged : kEmpty;
                if (next(k) >= 0) below.push_back(next(k));
                if (child(k) >= 0) below.push_back(child(k));
            }
        }
        if (front_piece < 0) return false;

        const Shape& shape = car.shape;
        Base base{ low, high };
        for (int k = 0; k < 4; k++) if (anchors[k] >= 0) base.wheel[k] = where(anchors[k]);
        const auto mount = [&](int i) { return kind(i) == 0x801F ? 6 : kind(i) >= 0x8010 && kind(i) <= 0x8015 ? kind(i) - 0x8010 : -1; };
        limit = pieces;
        for (int i = child(0); i >= 0 && limit-- > 0; i = next(i)) if (mount(i) >= 0) base.mount[mount(i)] = where(i);
        const Placement placed = place(shape, base);

        Builder out(room + 16);
        for (int i = 0; i < 0x1C + pieces * kSize; i += 4) out.word(uint32_t(MEM_W(i, file)));
        const uint32_t start = room + 16;
        // Two more pieces: the special weapon with its own shape, that takes the place of the one of the base, and its shot
        const bool more = !menu && (car.info.gun || car.info.shot);
        const int kGun = pieces, kShot = pieces + 1, kGunShape = kEmpty + 1, kShotShape = kEmpty + 2;
        if (more) {
            for (int i = 0; i < 2; i++) {
                out.word(uint32_t(kGunShape + i) << 16 | 0xFFFF); // Nothing collides with it
                for (int k = 0; k < 5; k++) out.word(0);
                out.word(0xFFFFFFFF); // No next one and no children
            }
            out.set(start + 0x18, uint32_t(pieces + 2));
        }
        for (int i = 0; i < pieces; i++) {
            if (other[i] < 0) continue;
            const uint32_t at = start + 0x1C + i * kSize;
            if (other[i] == kBurnt || (other[i] == kBody && i != front_piece)) {
                // The body is made for the place of the front piece.
                for (int k = 4; k < 16; k += 4) out.set(at + k, uint32_t(MEM_W(k, piece(front_piece))));
                out.set(at + 16, 0);
                out.set(at + 20, uint32_t(MEM_HU(0x16, piece(i))));
            }
            out.set(at, uint32_t((kind(i) & 0xF800) | other[i]) << 16 | uint32_t(MEM_HU(2, piece(i))));
        }
        const auto put = [&](int i, Vec p) {
            const uint32_t at = start + 0x1C + i * kSize;
            out.set(at + 4, uint32_t(int32_t(p.x * kUnit)));
            out.set(at + 8, uint32_t(int32_t(p.y * kUnit)));
            out.set(at + 12, uint32_t(int32_t(p.z * kUnit)));
        };
        for (int k = 0; k < 4; k++) if (anchors[k] >= 0) put(anchors[k], placed.wheel[k]);
        limit = pieces;
        for (int i = child(0); i >= 0 && limit-- > 0; i = next(i)) if (mount(i) >= 0) {
            put(i, placed.mount[mount(i)]);
            if (mount(i) != 6 || !more || !car.info.gun) continue;
            const uint32_t at = start + 0x1C + i * kSize;
            out.set(at + 16, 0); // Straight
            out.set(at + 20, uint32_t(MEM_HU(0x16, piece(i))));
            out.set(at + 24, uint32_t(MEM_HU(0x18, piece(i))) << 16 | uint32_t(kGun));
        }
        const uint32_t table = out.here();
        for (int i = 0; i < models; i++) out.word(uint32_t(MEM_W(i * 4, MEM_W(4, file))));
        const int shapes = more ? kShotShape + 1 : kEmpty + 1;
        for (int i = models; i < shapes; i++) out.word(0);
        out.set(start, uint32_t(shapes));
        out.set(start + 4, table);
        std::vector<uint32_t> pixels;
        std::vector<std::vector<uint32_t>> colors(3); // As new, damaged and burnt
        for (const Tile& tile : shape.tiles) {
            out.align();
            for (int state = 0; state < 3; state++) {
                colors[state].push_back(out.here());
                for (uint16_t color : tile.colors) {
                    int c[3] = { color >> 11, color >> 6 & 31, color >> 1 & 31 };
                    const int grey = (c[0] * 2 + c[1] * 5 + c[2]) / 8;
                    for (int& v : c) v = state == 0 ? v : state == 1 ? (v * 2 + grey) / 4 : grey / 4;
                    out.half(c[0] << 11 | c[1] << 6 | c[2] << 1 | 1);
                }
            }
            out.align();
            pixels.push_back(out.here());
            out.bytes.insert(out.bytes.end(), std::begin(tile.pixels), std::end(tile.pixels));
        }
        const auto bodies = build_model(out, shape.faces, pixels, colors, placed.scale, menu ? placed.body : placed.body - where(front_piece));
        for (int i = 0; i < 3; i++) out.set(table + (models + i) * 4, bodies[i]);
        out.set(table + kEmpty * 4, build_model(out, {}, {}, { {} }, 1.0f, {})[0]);
        // The animations are found by the number of the piece, so the new ones need a place in that table too.
        uint32_t animations = uint32_t(MEM_W(4, model));
        if (more) {
            const std::vector<std::vector<uint32_t>> as_new = { colors[0] };
            out.set(table + kGunShape * 4, build_model(out, shape.gun, pixels, as_new, placed.scale, shape.gun_at * -placed.scale)[0]);
            out.set(table + kShotShape * 4, build_model(out, shape.shot, pixels, as_new, placed.scale, shape.shot_at * -placed.scale)[0]);
            if (animations != 0) {
                const gpr old = MEM_W(4, model);
                const uint32_t made = out.here();
                out.word(uint32_t(MEM_W(0, old)));
                for (int i = 0; i < pieces; i++) { const uint32_t entry = uint32_t(MEM_W(4 + i * 4, old)); out.word(entry != 0 ? animations + entry - made : 0); }
                out.word(0);
                out.word(0);
                animations = made;
            }
        }
        if (out.bytes.size() + 16 > kRoomSize) return false;

        for (size_t i = 0; i < out.bytes.size(); i++) MEM_B(i, place(start)) = int8_t(out.bytes[i]);
        // The animations and the sound of the base
        MEM_W(0, place(room)) = int32_t(start);
        MEM_W(4, place(room)) = int32_t(animations);
        g_shot_piece[(room - kRoom) / kRoomSize] = more && car.info.shot ? kShot : -1;
        MEM_W(8, place(room)) = MEM_W(8, model);
        return true;
    }
}

namespace v8::mods {
    // For tests: V8_CAR=name,name chooses the ones of the first players.
    static void force_cars() {
        std::string wanted;
        if (const char* text = std::getenv("V8_CAR")) wanted = text;
#ifdef __ANDROID__
        char prop[PROP_VALUE_MAX] = {};
        if (__system_property_get("debug.v8.car", prop) > 0) wanted = prop;
#endif
        std::istringstream names(wanted);
        std::string name;
        g_forced = false;
        for (int player = 0; std::getline(names, name, ','); player++) choose(player, find(name));
        g_forced = !wanted.empty();
    }

    // Reads and checks a car or a track. Returns an explanation if it can't be used.
    static std::string prepare(Source& source, const std::string& id, bool is_track, Known& known, uint64_t& mark, std::string& data) {
        auto car = is_track ? nullptr : std::make_shared<Loaded>();
        auto track = is_track ? std::make_shared<track::Track>() : nullptr;
        (is_track ? track->id : car->info.id) = id;
        try {
            if (!plain_name(id)) return "the name of the folder isn't valid";
            if (const std::string problem = is_track ? track::read_track(source, *track) : read_car(source, *car); !problem.empty()) return problem;
        } catch (const std::exception& e) {
            return e.what();
        }
        data = pack(id, source.used, is_track);
        if (data.size() > kMaxPackage) return "its files take more than " + std::to_string(kMaxPackage >> 20) + " MB";
        for (const auto& [name, content] : source.used) known.files.push_back(name);
        mark = fingerprint(data);
        known.size = uint32_t(data.size());
        known.car = std::move(car);
        known.track = std::move(track);
        return {};
    }

    static void show(const std::vector<uint64_t>& list) {
        g_loaded.clear();
        g_cars.clear();
        std::fill(std::begin(g_chosen), std::end(g_chosen), -1);
        std::vector<track::Ready> tracks;
        for (const uint64_t mark : list) {
            const auto it = g_known.find(mark);
            if (it == g_known.end()) continue;
            if (it->second.track != nullptr) { tracks.push_back(it->second.track); continue; }
            g_loaded.push_back(it->second.car);
            g_cars.push_back(it->second.car->info);
        }
        track::show(std::move(tracks));
        force_cars();
        fflush(stderr);
    }

    void load(const std::filesystem::path& folder) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_known.clear();
        g_own.clear();
        g_cache = folder / "cars_cache";
        const auto start = std::chrono::steady_clock::now();
        for (const bool is_track : { false, true }) {
            std::error_code error;
            std::vector<std::pair<std::string, std::filesystem::path>> folders;
            for (std::filesystem::directory_iterator it(folder / (is_track ? "tracks" : "cars"), error), end; !error && it != end; it.increment(error)) {
                const auto id = it->path().filename().u8string(); // char8_t in C++20
                std::error_code other; // One folder that can't be read doesn't hide the next ones
                if (it->is_directory(other)) folders.push_back({ std::string(id.begin(), id.end()), it->path() });
                else if (other) fprintf(stderr, "[Mods] %s can't be read: %s\n", std::string(id.begin(), id.end()).c_str(), other.message().c_str());
            }
            std::sort(folders.begin(), folders.end());
            for (const auto& [id, path] : folders) {
                Source source{ path };
                Known known;
                known.folder = path;
                uint64_t mark = 0;
                std::string data;
                if (const std::string problem = prepare(source, id, is_track, known, mark, data); !problem.empty()) {
                    fprintf(stderr, "[Mods] %s: %s\n", id.c_str(), problem.c_str());
                    continue;
                }
                if (is_track) {
                    const track::Track& track = *known.track;
                    fprintf(stderr, "[Mods] track %s: \"%s\", %d x %d cells, %zu kinds of ground, base %s\n", id.c_str(), track.name.c_str(), track.width, track.height, track.grounds.size(), track::kBases[track.base]);
                } else {
                    const Loaded& car = *known.car;
                    fprintf(stderr, "[Mods] %s: \"%s\", base %s, %d triangles, %zu textures, color %06X%s%s\n", id.c_str(), car.info.name.c_str(), kBases[car.info.base],
                            car.info.triangles, car.shape.tiles.size(), car.info.color, car.shape.wheels ? ", with places for the wheels" : "", car.info.script ? ", with its own special weapon" : "");
                }
                if (g_known.emplace(mark, std::move(known)).second) g_own.push_back(mark);
            }
        }
        if (!g_own.empty()) {
            const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
            fprintf(stderr, "[Mods] %zu cars and tracks read in %d ms\n", g_own.size(), int(time.count()));
        }
        show(g_own);
    }

    void use(const std::vector<uint64_t>& list) {
        std::lock_guard<std::mutex> lock(g_mutex);
        show(list);
        fprintf(stderr, "[Mods] %zu cars and %zu tracks in this match\n", g_cars.size(), track::tracks().size());
    }

    // Package that another player has shared. It only becomes a car if it is what it says and has nothing else inside.
    static std::string accept(uint64_t mark, const std::string& data) {
        std::string id, again;
        Files files;
        const bool is_track = data.compare(0, sizeof(kTrackPackage) - 1, kTrackPackage, sizeof(kTrackPackage) - 1) == 0;
        if (fingerprint(data) != mark || !unpack(data, id, files)) return "the package isn't valid";
        Source source;
        source.files = &files;
        Known known;
        uint64_t same = 0;
        if (std::string problem = prepare(source, id, is_track, known, same, again); !problem.empty()) return problem;
        if (same != mark) return "it has files that it doesn't use";
        fprintf(stderr, "[Mods] shared %s: %s, %u KB\n", is_track ? "track" : "car", id.c_str(), known.size / 1024);
        std::lock_guard<std::mutex> lock(g_mutex);
        g_known.emplace(mark, std::move(known));
        return {};
    }

    static std::filesystem::path cached(uint64_t mark) {
        char name[32];
        std::snprintf(name, sizeof(name), "%016llx.v8car", static_cast<unsigned long long>(mark));
        return g_cache / name;
    }

    // Makes room for a new package, starting with the ones that haven't been used for the longest time.
    static void trim_cache(size_t coming) {
        struct Old { std::filesystem::file_time_type time; std::filesystem::path path; uint64_t size; };
        std::vector<Old> files;
        uint64_t total = coming;
        std::error_code error;
        for (std::filesystem::directory_iterator it(g_cache, error), end; !error && it != end; it.increment(error)) {
            std::error_code e;
            if (it->path().extension() != ".v8car" || !it->is_regular_file(e)) continue;
            files.push_back({ it->last_write_time(e), it->path(), uint64_t(it->file_size(e)) });
            total += files.back().size;
        }
        std::sort(files.begin(), files.end(), [](const Old& a, const Old& b) { return a.time < b.time; });
        for (const Old& file : files) {
            if (total <= kMaxCache) break;
            if (std::filesystem::remove(file.path, error)) total -= file.size;
        }
    }

    std::vector<Shared> shared() {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::vector<Shared> list;
        size_t tracks = 0, all = 0;
        for (const uint64_t mark : g_own) tracks += g_known[mark].track != nullptr;
        const size_t cars = g_own.size() - tracks, room = std::max(kTracks, kMost - std::min(kMost, cars)); // For the tracks
        const size_t most[2] = { kMost - std::min(room, tracks), room };
        size_t count[2] = {};
        for (const uint64_t mark : g_own) {
            const Known& known = g_known[mark];
            if (size_t& own = count[known.track != nullptr]; own < most[known.track != nullptr]) { own++; list.push_back({ mark, known.size }); }
            else all++;
        }
        if (all > 0) fprintf(stderr, "[Mods] %zu aren't shared: a player can bring %zu\n", all, kMost);
        return list;
    }

    bool has(uint64_t mark) {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_known.count(mark) != 0) return true;
        }
        std::string data;
        if (g_cache.empty() || !read_whole(cached(mark), kMaxPackage, data) || !accept(mark, data).empty()) return false;
        std::error_code error;
        std::filesystem::last_write_time(cached(mark), std::filesystem::file_time_type::clock::now(), error);
        return true;
    }

    bool package(uint64_t mark, std::string& data) {
        std::string id;
        std::vector<std::string> files;
        std::filesystem::path folder;
        bool is_track = false;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            const auto it = g_known.find(mark);
            if (it == g_known.end()) return false;
            folder = it->second.folder;
            files = it->second.files;
            id = it->second.track != nullptr ? it->second.track->id : it->second.car->info.id;
            is_track = it->second.track != nullptr;
        }
        if (folder.empty()) {
            if (!read_whole(cached(mark), kMaxPackage, data)) return false;
        } else {
            Source source{ folder };
            for (const std::string& name : files) if (std::string content; !source.read(name, content)) return false;
            data = pack(id, source.used, is_track);
        }
        return fingerprint(data) == mark; // Somebody may have changed its files
    }

    bool receive(uint64_t mark, const std::string& data) {
        const std::string problem = accept(mark, data);
        if (!problem.empty()) {
            fprintf(stderr, "[Mods] something shared was refused: %s\n", problem.c_str());
            return false;
        }
        std::error_code error;
        std::filesystem::create_directories(g_cache, error);
        trim_cache(data.size());
        // It only gets its name once it's complete.
        const std::filesystem::path path = cached(mark);
        std::filesystem::path part = path;
        part += ".part";
        std::ofstream(part, std::ios::binary).write(data.data(), std::streamsize(data.size()));
        std::filesystem::rename(part, path, error);
        return true;
    }

    void offer(const std::filesystem::path& folder) {
        load(folder);
        net::Library library;
        for (const Shared& item : shared()) library.own.push_back({ item.mark, item.size });
        library.has = has;
        library.read = package;
        library.add = receive;
        net::set_library(std::move(library));
    }

    const std::vector<Car>& cars() { return g_cars; }

    const std::string& script(int car) {
        static const std::string none;
        return car >= 0 && car < int(g_loaded.size()) ? g_loaded[car]->script : none;
    }

    int find(const std::string& id) {
        for (size_t i = 0; i < g_cars.size(); i++) if (g_cars[i].id == id) return int(i);
        return -1;
    }

    void choose(int player, int car) { if (!g_forced && player >= 0 && player < 4) g_chosen[player] = car < int(g_cars.size()) ? car : -1; }
    int chosen(int player) { return player >= 0 && player < 4 ? g_chosen[player] : -1; }

    uint32_t build_car(uint8_t* rdram, int car, int place, uint64_t model) {
        if (car < 0 || car >= int(g_loaded.size()) || place < 0 || place >= 4) return 0;
        const uint32_t room = kRoom + uint32_t(place) * kRoomSize;
        return build(rdram, *g_loaded[car], room, model) ? room : 0;
    }

    // The game copies this data to the car when it creates it: +0x0C, a bit for each wheel with engine; +0x0E, the engine; +0x10, what
    // the air holds the car back; +0x1A, the weight in the crashes; +0x1C, what each of its three parts resists. Measured in a match,
    // the top speed is the square root of 2100000000 * push / air.
    uint32_t build_data(uint8_t* rdram, int car, int place, uint64_t data) {
        if (car < 0 || car >= int(g_loaded.size()) || place < 0 || place >= 4) return uint32_t(data);
        const Car& info = g_loaded[car]->info;
        if (std::all_of(std::begin(info.traits), std::end(info.traits), [](int trait) { return trait == 0; })) return uint32_t(data);
        const uint32_t start = kData + uint32_t(place) * 64;
        const gpr own = static_cast<gpr>(static_cast<int32_t>(start));
        for (int i = 0; i < 36; i++) MEM_B(i, own) = MEM_B(i, data);
        if (info.traits[SPEED] != 0 || info.traits[ACCELERATION] != 0 || info.traits[DRIVE] != 0) {
            const int drive = trait_of(info, DRIVE), speed = 9000 + 215 * trait_of(info, SPEED);
            const Engine engine = engine_of(info, v8::car::place(g_loaded[car]->shape, kMeasures[info.base]));
            MEM_B(0xC, own) = int8_t(drive == FRONT_DRIVE ? 0x3 : drive == REAR_DRIVE ? 0xC : 0xF);
            MEM_B(0xE, own) = int8_t(engine.each);
            MEM_W(0x10, own) = int32_t(2100000000LL * engine.push / (int64_t(speed) * speed));
        }
        if (const int armor = info.traits[ARMOR]; armor != 0) MEM_H(0x1C, own) = int16_t(235 + 33 * armor);
        if (const int steering = info.traits[STEERING]; steering != 0) {
            MEM_B(0x1E, own) = int8_t(steering * 2);
            MEM_B(0x1F, own) = int8_t(-steering * 3 / 5); // Less at high speed
        }
        if (const int weight = info.traits[WEIGHT]; weight != 0) MEM_H(0x1A, own) = int16_t(3072 + 700 * (weight - 1));
        if (const int suspension = info.traits[SUSPENSION]; suspension != 0) for (int i = 0; i < 4; i += 2) {
            MEM_H(0x4 + i, own) = int16_t(32 + (suspension - 1) * 68 / 19);
            MEM_H(0x8 + i, own) = 200;
        }
        return start;
    }

    int shot_piece(int place) { return place >= 0 && place < 4 ? g_shot_piece[place] : -1; }

    uint32_t sound_bank(int place) { return kSounds + uint32_t(place) * kSoundsSize; }

    // The sound library of the game (libmus) finds everything through the header of a bank: which orders each sound has, and which
    // wave they use. These ones have the same orders as the original ones, with waves without compression.
    void build_sounds(uint8_t* rdram, int car, int place) {
        if (car < 0 || car >= int(g_loaded.size()) || place < 0 || place >= 4) return;
        const uint32_t bank = sound_bank(place), waves = bank + 0x40, table = bank + 0x80, tones = bank + 0x90, list = bank + 0xA0, wave = bank + 0xB0, loop = bank + 0x100, orders = bank + 0x140;
        const auto at = [](uint32_t address) { return static_cast<gpr>(static_cast<int32_t>(address)); };
        const auto set = [&](uint32_t address, uint32_t value) { MEM_W(0, at(address)) = int32_t(value); };
        for (uint32_t i = 0; i < kSoundsStart; i += 4) set(bank + i, 0);
        const uint32_t header[] = { 3, 3, 3, 1, waves, table };
        for (int i = 0; i < 6; i++) set(bank + i * 4, header[i]);
        const char name[] = "N64 PtrTablesV2";
        for (int i = 0; i < 16; i++) MEM_B(i, at(waves)) = name[i];
        set(waves + 0x10, 0x80000000);
        set(waves + 0x20, 3);
        set(waves + 0x24, tones + 0xC); // Not used: the notes of a keyboard
        set(waves + 0x28, tones);
        set(waves + 0x2C, list);
        uint32_t data = bank + kSoundsStart;
        for (int i = 0; i < 3; i++) {
            const Wave& own = g_loaded[car]->sounds[i];
            MEM_H(i * 2, at(table)) = int16_t(i);
            set(bank + 0x18 + i * 8, orders + i * 0x20);
            set(bank + 0x1C + i * 8, 100); // Priority
            set(list + i * 4, wave + i * 0x18);
            if (own.samples.empty()) continue;
            // The orders play the note 48, and the game runs at 22050 Hz.
            const float tone = float(12.0 * std::log2(own.rate / 22050.0) - 48.0);
            uint32_t raw = 0;
            std::memcpy(&raw, &tone, 4);
            set(tones + i * 4, raw);
            const uint32_t size = uint32_t(own.samples.size());
            set(wave + i * 0x18, data);
            set(wave + i * 0x18 + 4, size * 2);
            set(wave + i * 0x18 + 8, 0x01010000); // Without compression
            if (i == ENGINE) {
                set(wave + i * 0x18 + 12, loop);
                set(loop + 4, size);
                set(loop + 8, 0xFFFFFFFF);
            }
            const int length = i == ENGINE ? 0x7FFF : int(double(size) / own.rate * 96.0) + 2; // 96 steps per second
            const uint8_t sequence[] = { 0x81, uint8_t(i), 0x84, 1, 0x7F, 1, 0x7F, 1, 0x7F, 1, 48, uint8_t(0x80 | length >> 8), uint8_t(length), 0x80 };
            for (size_t k = 0; k < sizeof(sequence); k++) MEM_B(k, at(orders + i * 0x20)) = int8_t(sequence[k]);
            for (uint32_t k = 0; k < size; k++) MEM_H(k * 2, at(data)) = own.samples[k];
            data += (size * 2 + 31) & ~15u;
        }
    }

    void paint_photo(uint8_t* rdram, int car, uint64_t image) {
        if (car < 0 || car >= int(g_loaded.size()) || g_loaded[car]->photo.pixels.empty() || image == 0) return;
        const Photo& photo = g_loaded[car]->photo;
        // The game keeps the photos in squares of 16 pixels, one after the other.
        const int width = MEM_HU(4, image), height = MEM_HU(6, image), across = (width + 15) / 16;
        if (width < 1 || height < 1 || width > 640 || height > 480) return;
        // It fills the space, and what is left over is cut.
        const float scale = std::min(float(photo.width) / width, float(photo.height) / height);
        const float left = (photo.width - width * scale) / 2, top = (photo.height - height * scale) / 2;
        // Two pixels share their color: U, light of the first one, V, light of the second one.
        const auto byte = [](float v) { return int8_t(uint8_t(std::clamp(v, 0.0f, 255.0f) + 0.5f)); };
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x += 2) {
            Vec color[2];
            float light[2];
            for (int k = 0; k < 2; k++) {
                const auto c = average(photo.pixels.data(), photo.width, photo.height, int(left + (x + k) * scale), int(top + y * scale), int(left + (x + k + 1) * scale), int(top + (y + 1) * scale));
                color[k] = { float(c[0]), float(c[1]), float(c[2]) };
                light[k] = dot(color[k], { 0.299f, 0.587f, 0.114f });
            }
            const Vec both = (color[0] + color[1]) * 0.5f;
            const float middle = (light[0] + light[1]) * 0.5f;
            const int place = 8 + ((y / 16 * across + x / 16) * 256 + (y % 16) * 16 + x % 16) * 2;
            MEM_B(place, image) = byte((both.z - middle) * 0.564f + 128.0f);
            MEM_B(place + 1, image) = byte(light[0]);
            MEM_B(place + 2, image) = byte((both.x - middle) * 0.713f + 128.0f);
            MEM_B(place + 3, image) = byte(light[1]);
        }
    }
}
