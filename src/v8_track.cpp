// Reads the files of a track and makes with them an arena of the game. Everything may come from another person, so it's all checked.
// Both formats, the one of the tracks and the one of the game, are explained in docs/PISTAS_PROPIAS.md.

#include "v8_track.h"
#include "v8_i18n.h"
#include "json/json.hpp"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#endif
#include "stb/stb_image_write.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif

#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

namespace v8::track {
    using namespace v8::car;

    const char* const kKinds[KINDS] = { "start", "enemy", "any", "weapon", "power", "cannon", "rocket", "missile", "mortar", "mines", "special", "health", "shield", "jammer", "upgrade" };

    constexpr int kZone = 64;         // Cells of each side of a zone. There can be 63, besides the one that is outside of all of them.
    constexpr int kDeepest = 1535;    // Height of the lowest ground. It decreases when going up.
    constexpr float kStep = 0.125f;   // Metres of each unit of height
    constexpr int kMargin = 8;        // Cells of wall around the map
    constexpr int kPixels = 32;       // Of each side of the picture of a cell
    constexpr int kAcross = 10, kDown = 4; // Pictures that fit in the image of the ground
    constexpr float kSteep = 2.0f;    // Metres that a cell can go up for the other cars to use it

    std::string unpack_file(const std::string& data) {
        if (data.size() < 8 || data.compare(0, 4, "LZSS") != 0) return data;
        const auto byte = [&](size_t i) { return i < data.size() ? uint8_t(data[i]) : uint8_t(0); };
        const size_t size = byte(4) | byte(5) << 8 | byte(6) << 16;
        std::string out, ring(0x800, '\0');
        out.reserve(size);
        size_t at = 8, place = 0;
        int mask = 0, flags = 0;
        const auto put = [&](char c) { out += c; ring[place] = c; place = (place + 1) & 0x7FF; };
        while (out.size() < size && at < data.size()) {
            mask >>= 1;
            if (mask == 0) { mask = 0x80; flags = byte(at++); }
            if ((flags & mask) != 0) { put(char(byte(at++))); continue; }
            const int value = byte(at) | byte(at + 1) << 8;
            at += 2;
            for (int i = 0, from = value >> 5; i < (value & 31) + 2 && out.size() < size; i++, from = (from + 1) & 0x7FF) put(ring[from]);
        }
        return out.size() == size ? out : std::string();
    }

    static uint32_t color_of(const std::string& text) {
        if (text.size() != 7 || text[0] != '#' || text.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos) return 0xFFFFFFFF;
        return uint32_t(std::stoul(text.substr(1), nullptr, 16));
    }

    // Fills the new size: what is left over is cut.
    static Image shrink(const Image& image, int width, int height, bool cut = false) {
        const float across = float(image.width) / width, down = float(image.height) / height, scale = std::min(across, down);
        const float sx = cut ? scale : across, sy = cut ? scale : down, left = (image.width - width * sx) / 2, top = (image.height - height * sy) / 2;
        Image made;
        made.width = width;
        made.height = height;
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
            const auto c = average(image.pixels.data(), image.width, image.height, int(left + x * sx), int(top + y * sy), int(left + (x + 1) * sx), int(top + (y + 1) * sy));
            made.pixels.insert(made.pixels.end(), c.begin(), c.end());
        }
        return made;
    }

    static Image far_view(const Track& track, int width, int height, int fine);

    size_t memory_of(int width, int height) {
        const auto zones = [](int cells) { return size_t((cells + 2 * kMargin + kZone - 1) / kZone); };
        return zones(width) * zones(height) * kZoneMemory;
    }

    std::string read_track(Source& source, Track& track) {
        std::string text;
        nlohmann::json settings = nlohmann::json::object();
        if (source.read("track.json", text)) {
            settings = nlohmann::json::parse(text, nullptr, false, true);
            if (!settings.is_object()) return "track.json has a mistake";
        }
        const auto word = [&](const nlohmann::json& from, const char* key, const std::string& usual) {
            const auto it = from.find(key);
            return it != from.end() && it->is_string() ? it->get<std::string>() : usual;
        };
        const auto number = [&](const nlohmann::json& from, const char* key, double usual, double least, double most) {
            const auto it = from.find(key);
            const double value = it != from.end() && it->is_number() ? it->get<double>() : usual;
            return std::isfinite(value) ? std::clamp(value, least, most) : usual;
        };
        // Only the letters that the fonts of the game have
        const auto plain = [](const std::string& name, size_t most) {
            std::string text = font_text(name).substr(0, most);
            for (char& c : text) if (uint8_t(c) < 0x20 || c == 0x7F) c = ' ';
            return text;
        };
        track.name = plain(word(settings, "name", track.id), 24);
        track.place = plain(word(settings, "place", ""), 40);
        const std::string base = lower(word(settings, "base", "airgrave"));
        track.base = -1;
        for (int i = 0; i < int(std::size(kBases)); i++) if (base == kBases[i]) track.base = i;
        if (track.base < 0) return "unknown base, " + base;
        track.edge = float(number(settings, "edge", 12.0, 0.0, 60.0));
        track.weapons = int(number(settings, "weapons", 0, 0, 30));
        track.powers = int(number(settings, "powers", 0, 0, 15));

        Image image;
        if (!source.read(word(settings, "height", "height.png"), text) || !read_image(text, image)) return "the image of the heights can't be read";
        if (std::min(image.width, image.height) < kSmallest || std::max(image.width, image.height) > kLargest) return "the image of the heights must have from " + std::to_string(kSmallest) + " to " + std::to_string(kLargest) + " pixels on each side";
        track.width = image.width;
        track.height = image.height;
        const float highest = float(number(settings, "hills", 30.0, 0.0, 150.0));
        track.hills.resize(size_t(image.width) * image.height);
        for (size_t i = 0; i < track.hills.size(); i++) track.hills[i] = (image.pixels[i * 3] + image.pixels[i * 3 + 1] + image.pixels[i * 3 + 2]) * highest / 765.0f;
        // An image with 256 levels leaves steps in the gentle slopes.
        if (const int turns = int(number(settings, "smooth", 1, 0, 8)); turns > 0) for (int turn = 0; turn < turns; turn++) {
            const std::vector<float> old = track.hills;
            const auto at = [&](int x, int y) { return old[size_t(std::clamp(y, 0, track.height - 1)) * track.width + std::clamp(x, 0, track.width - 1)]; };
            for (int y = 0; y < track.height; y++) for (int x = 0; x < track.width; x++)
                track.hills[size_t(y) * track.width + x] = (at(x, y) * 4.0f + (at(x - 1, y) + at(x + 1, y) + at(x, y - 1) + at(x, y + 1)) * 2.0f + at(x - 1, y - 1) + at(x + 1, y - 1) + at(x - 1, y + 1) + at(x + 1, y + 1)) / 16.0f;
        }

        if (const auto it = settings.find("grounds"); it != settings.end() && it->is_array()) {
            if (it->size() > kMaxMaterials) return "it has more than " + std::to_string(kMaxMaterials) + " kinds of ground";
            for (const auto& entry : *it) {
                if (!entry.is_object()) return "a kind of ground has a mistake";
                Ground ground;
                ground.color = color_of(word(entry, "color", ""));
                if (ground.color == 0xFFFFFFFF) return "a kind of ground has no color, as in \"#80A040\"";
                const std::string name = word(entry, "texture", "");
                if (!name.empty() && (!source.read(name, text) || !read_image(text, ground.image))) return name + " can't be read";
                if (std::max(ground.image.width, ground.image.height) > 2 * kPixels) ground.image = shrink(ground.image, 2 * kPixels, 2 * kPixels); // It never needs more
                ground.grip = int(std::lround(number(entry, "slippery", 0, 0, 100) * 2.55));
                ground.drag = int(std::lround(number(entry, "slow", 0, 0, 100) * 2.55));
                track.grounds.push_back(std::move(ground));
            }
        }
        if (track.grounds.empty()) track.grounds.push_back({ 0x8A7A55 });
        if (const std::string wall = word(settings, "wall", ""); !wall.empty()) {
            for (size_t k = 0; k < track.grounds.size(); k++) if (track.grounds[k].color == color_of(wall)) track.wall = int(k);
            if (track.wall < 0) return "the color of the wall isn't one of the kinds of ground";
        }
        track.ground.assign(track.hills.size(), 0);
        if (source.read(word(settings, "ground", "ground.png"), text)) {
            if (!read_image(text, image)) return "the image of the ground can't be read";
            for (int y = 0; y < track.height; y++) for (int x = 0; x < track.width; x++) {
                const uint8_t* pixel = &image.pixels[(size_t(y) * image.height / track.height * image.width + size_t(x) * image.width / track.width) * 3];
                int best = 1 << 30;
                for (size_t k = 0; k < track.grounds.size(); k++) {
                    const uint32_t c = track.grounds[k].color;
                    const int r = pixel[0] - int(c >> 16), g = pixel[1] - int(c >> 8 & 255), b = pixel[2] - int(c & 255), far = r * r + g * g + b * b;
                    if (far < best) { best = far; track.ground[size_t(y) * track.width + x] = uint8_t(k); }
                }
            }
        }

        if (const auto it = settings.find("things"); it != settings.end() && it->is_array()) {
            if (it->size() > kMaxThings) return "it has more than " + std::to_string(kMaxThings) + " things";
            for (const auto& entry : *it) {
                if (!entry.is_object()) return "a thing has a mistake";
                Thing thing;
                const std::string kind = lower(word(entry, "what", ""));
                thing.kind = -1;
                for (int k = 0; k < KINDS; k++) if (kind == kKinds[k]) thing.kind = k;
                if (thing.kind < 0) return "unknown thing, " + kind;
                thing.x = float(number(entry, "x", 0, 1, track.width - 2));
                thing.y = float(number(entry, "y", 0, 1, track.height - 2));
                thing.turn = float(number(entry, "turn", 0, -360, 360));
                track.things.push_back(thing);
            }
        }

        if (const auto it = settings.find("models"); it != settings.end() && it->is_array()) {
            if (it->size() > kMaxModels) return "it has more than " + std::to_string(kMaxModels) + " models";
            size_t tiles = 0;
            for (const auto& entry : *it) {
                if (!entry.is_object()) return "a model has a mistake";
                Model model;
                model.file = word(entry, "file", "");
                model.size = float(number(entry, "size", 1.0, 0.0001, 10000.0));
                model.life = int(number(entry, "life", 100, 0, 9999));
                if (const auto solid = entry.find("solid"); solid != entry.end() && solid->is_boolean()) model.solid = solid->get<bool>();
                if (const std::string problem = read_model(source, model); !problem.empty()) return (model.file.empty() ? "a model" : model.file) + ": " + problem;
                tiles += model.tiles.size();
                track.models.push_back(std::move(model));
            }
            if (tiles > kMaxObjectTiles) return "the images of its models are too many: they take " + std::to_string(tiles) + " pieces of 64 x 64 pixels, and the limit is " + std::to_string(kMaxObjectTiles);
            track.scenery = write_models(track.models);
            const size_t ground = memory_of(track.width, track.height);
            if (!track.models.empty() && track.scenery.size() + ground > kMemory) return "its models don't fit in the memory of the console: they take " + std::to_string(track.scenery.size() / 1024) + " KB, and in a track of this size there's room for " + std::to_string((kMemory - ground) / 1024);
        }
        if (const auto it = settings.find("objects"); it != settings.end() && it->is_array()) {
            if (it->size() > kMaxObjects) return "it has more than " + std::to_string(kMaxObjects) + " objects";
            for (const auto& entry : *it) {
                if (!entry.is_object()) return "an object has a mistake";
                Object object;
                object.model = -1;
                const auto which = entry.find("model");
                if (which != entry.end() && which->is_number_integer()) object.model = int(std::clamp<int64_t>(which->get<int64_t>(), -1, 1000));
                if (which != entry.end() && which->is_string()) for (size_t k = track.models.size(); k-- > 0; ) if (lower(track.models[k].file) == lower(which->get<std::string>())) object.model = int(k);
                if (object.model < 0 || object.model >= int(track.models.size())) return "an object has a model that isn't in the list";
                object.x = float(number(entry, "x", 0, 0, track.width - 1));
                object.y = float(number(entry, "y", 0, 0, track.height - 1));
                object.turn = float(number(entry, "turn", 0, -360, 360));
                object.up = float(number(entry, "up", 0, -50, 100));
                track.objects.push_back(object);
            }
        }

        if (source.read("photo.png", text) || source.read("photo.jpg", text)) {
            if (!read_image(text, image)) return "its photo can't be read";
            image = shrink(image, kSignWidth, kSignHeight, true);
        } else image = far_view(track, kSignWidth, kSignHeight, 4);
        for (size_t i = 0; i < image.pixels.size(); i += 3) track.sign.push_back({ image.pixels[i], image.pixels[i + 1], image.pixels[i + 2] });
        if (source.read("loading.png", text) || source.read("loading.jpg", text)) {
            if (!read_image(text, image)) return "its loading picture can't be read";
            track.loading = shrink(image, kLoadingWidth, kLoadingHeight, true);
        }
        return {};
    }

    namespace {
        void half(std::string& out, int value) { out += char(value >> 8); out += char(value); }
        void word(std::string& out, uint32_t value) { half(out, int(value >> 16)); half(out, int(value & 0xFFFF)); }
        void chunk(std::string& out, const char* name, const std::string& data) {
            out += name;
            word(out, uint32_t(data.size()));
            out += data;
            if (data.size() % 2 != 0) out += '\0';
        }

        // Always the same numbers, so that every device makes the same track
        struct Chance {
            uint32_t state;
            uint32_t next() { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
            int up_to(int limit) { return int(next() % uint32_t(limit)); }
        };

        // The map as it's drawn: x goes to the east and y to the south. In the world of the game, z goes to the south and x to the west,
        // so what goes in the file is the other way around along x: flip and flip_cell.
        struct Terrain {
            const Track& track;
            int wide, tall;           // In zones
            int left, top;            // First cell of the map in the zones

            explicit Terrain(const Track& t) : track(t), wide((t.width + 2 * kMargin + kZone - 1) / kZone), tall((t.height + 2 * kMargin + kZone - 1) / kZone),
                left((wide * kZone - t.width) / 2), top((tall * kZone - t.height) / 2) {
                if (t.objects.empty()) return;
                // The cells where a car would crash into an object
                closed.assign(t.hills.size(), 0);
                for (const Object& object : t.objects) {
                    const Model& model = t.models[object.model];
                    const float floor = base(object), far = std::hypot(std::max(-model.low.x, model.high.x), std::max(-model.low.z, model.high.z)) / 4.0f + 1.0f;
                    const float angle = object.turn / 57.29578f, c = std::cos(angle), s = std::sin(angle);
                    for (int y = std::max(0, int(object.y - far)); y <= std::min(t.height - 1, int(object.y + far)); y++) for (int x = std::max(0, int(object.x - far)); x <= std::min(t.width - 1, int(object.x + far)); x++) {
                        for (int k = 0; k < 27 && closed[size_t(y) * t.width + x] == 0; k++) {
                            const float px = x + (k % 3) * 0.45f + 0.05f, py = y + (k / 3 % 3) * 0.45f + 0.05f, dx = (px - object.x) * 4.0f, dz = (py - object.y) * 4.0f;
                            const float high = kStep * (kDeepest - ground(px, py)) + 0.7f + float(k / 9) * 0.7f; // Metres, where the body of a car would be
                            const Vec p{ dx * c + dz * s, floor - high, dx * s - dz * c };
                            for (const Solid& solid : model.solids) if (solid.has(p)) closed[size_t(y) * t.width + x] = 1;
                        }
                    }
                }
            }
            std::vector<uint8_t> closed;
            // Metres of the floor of an object: the lowest ground under it, so that nothing is left in the air
            float base(const Object& object) const {
                const Model& model = track.models[object.model];
                const float angle = object.turn / 57.29578f, c = std::cos(angle), s = std::sin(angle);
                float deepest = ground(object.x, object.y);
                for (const float x : { model.low.x, model.high.x }) for (const float z : { model.low.z, model.high.z }) {
                    const float px = object.x + (x * c + z * s) / 4.0f, py = object.y + (x * s - z * c) / 4.0f;
                    if (px >= 0 && py >= 0 && px < track.width - 1 && py < track.height - 1) deepest = std::max(deepest, ground(px, py));
                }
                return kStep * (kDeepest - deepest) + object.up;
            }
            int flip(int x) const { return track.width - 1 - x; }
            int flip_cell(int x) const { return track.width - 2 - x; }
            int zone_x() const { return 16 - wide / 2; }
            int zone_y() const { return 16 - tall / 2; }
            int outside(int x, int y) const { return std::max({ -x, x - (track.width - 1), -y, y - (track.height - 1), 0 }); } // Cells to the map
            size_t near(int x, int y) const { return size_t(std::clamp(y, 0, track.height - 1)) * track.width + std::clamp(x, 0, track.width - 1); }
            float metres(int x, int y) const {
                // The wall goes up in a single cell, as in the arenas of the game: a car could climb it otherwise.
                return track.hills[near(x, y)] + (outside(x, y) > 0 ? track.edge : 0.0f);
            }
            int level(int x, int y) const { return std::clamp(kDeepest - int(std::lround(metres(x, y) / kStep)), 0, kDeepest); }
            int material(int x, int y) const { return outside(x, y) > 0 && track.wall >= 0 ? track.wall : track.ground[near(x, y)]; }
            // As the game does it, with two triangles in each cell. In units of height.
            float ground(float x, float y) const {
                const int cx = int(std::floor(x)), cy = int(std::floor(y));
                const float fx = x - cx, fy = y - cy;
                const float a = float(level(cx, cy)), b = float(level(cx + 1, cy)), c = float(level(cx, cy + 1)), d = float(level(cx + 1, cy + 1));
                return fy <= fx ? b + (a - b) * (1.0f - fx) + (d - b) * fy : c + (d - c) * fx + (a - c) * (1.0f - fy);
            }
            bool open(int x, int y) const { // Whether a car can be in a cell
                if (x < 1 || y < 1 || x >= track.width - 2 || y >= track.height - 2) return false;
                if (!closed.empty() && closed[size_t(y) * track.width + x] != 0) return false;
                const auto [low, high] = std::minmax({ metres(x, y), metres(x + 1, y), metres(x, y + 1), metres(x + 1, y + 1) });
                return high - low <= kSteep;
            }
        };

        using Picture32 = std::vector<std::array<uint8_t, 3>>;

        // The pictures of the ground. The ones of a material are pieces of its image, and there are others with the border of two of them.
        struct Grounds {
            const Track& track;
            std::vector<Picture32> pictures;
            std::vector<int> first, side;           // Of each material: its first picture, and how many cells its image takes
            std::vector<std::array<int, 5>> tiles;  // Picture, orientation, the two materials and if it's outside: what the table of the game has
            std::map<std::array<int, 4>, int> known;

            explicit Grounds(const Track& t) : track(t) {
                const int room = kAcross * kDown, count = int(t.grounds.size());
                for (int k = 0; k < count; k++) {
                    const Image& image = t.grounds[k].image;
                    // Few materials can have bigger images. There has to be room for the borders.
                    const int wanted = image.pixels.empty() ? 1 : std::max(image.width, image.height) >= 64 && count <= 4 ? 2 : 1;
                    first.push_back(int(pictures.size()));
                    side.push_back(wanted);
                    for (int row = 0; row < wanted; row++) for (int column = 0; column < wanted; column++) pictures.push_back(piece(k, column, row, wanted));
                }
                tiles.push_back({ first[0], 5, 0, 0, 1 });     // The one of everything that is outside of the map
                pairs_left = (room - int(pictures.size())) / 4;
            }

            Picture32 piece(int material, int column, int row, int across) const {
                const Ground& ground = track.grounds[material];
                Picture32 made(kPixels * kPixels);
                Chance chance{ 0x9E3779B9u ^ (uint32_t(material) * 7919u + 1u) };
                for (int y = 0; y < kPixels; y++) for (int x = 0; x < kPixels; x++) {
                    auto& pixel = made[y * kPixels + x];
                    if (ground.image.pixels.empty()) {
                        const int change = chance.up_to(25) - 12; // A plain color looks like nothing, and speed couldn't be noticed
                        for (int c = 0; c < 3; c++) pixel[c] = uint8_t(std::clamp(int(ground.color >> (16 - c * 8) & 255) + change, 0, 255));
                    } else {
                        const int full = across * kPixels, a = full - 1 - (column * kPixels + x), b = row * kPixels + y;
                        pixel = average(ground.image.pixels.data(), ground.image.width, ground.image.height, a * ground.image.width / full, b * ground.image.height / full, (a + 1) * ground.image.width / full, (b + 1) * ground.image.height / full);
                    }
                }
                return made;
            }

            // Four pictures for each pair: with the second material in one corner, in a side, in opposite corners and in three corners.
            // They are turned for the other cases.
            int pair(int a, int b) {
                if (const auto it = borders.find({ a, b }); it != borders.end()) return it->second;
                if (pairs_left <= 0) return borders[{ a, b }] = -1;
                pairs_left--;
                const int made = int(pictures.size());
                constexpr int shapes[4][4] = { { 1, 0, 0, 0 }, { 1, 1, 0, 0 }, { 1, 0, 0, 1 }, { 1, 1, 1, 0 } }; // Up left, up right, down left, down right
                const Picture32 one = pictures[first[a]], other = pictures[first[b]];
                Chance chance{ 0x51ED270Bu + uint32_t(a * 16 + b) };
                float rough[9][9];
                for (auto& line : rough) for (float& v : line) v = float(chance.up_to(1000)) / 1000.0f - 0.5f;
                for (const auto& shape : shapes) {
                    Picture32 mixed(kPixels * kPixels);
                    for (int y = 0; y < kPixels; y++) for (int x = 0; x < kPixels; x++) {
                        const float u = (x + 0.5f) / kPixels, v = (y + 0.5f) / kPixels;
                        const float amount = (shape[0] * (1 - u) + shape[1] * u) * (1 - v) + (shape[2] * (1 - u) + shape[3] * u) * v;
                        const float gx = u * 8.0f, gy = v * 8.0f;
                        const int ix = std::min(int(gx), 7), iy = std::min(int(gy), 7);
                        const float noise = (rough[iy][ix] * (1 - gx + ix) + rough[iy][ix + 1] * (gx - ix)) * (1 - gy + iy) + (rough[iy + 1][ix] * (1 - gx + ix) + rough[iy + 1][ix + 1] * (gx - ix)) * (gy - iy);
                        // At the sides of the picture there's no noise, so that it fits with the next one.
                        const float inside = std::min(1.0f, 8.0f * std::min({ u, 1 - u, v, 1 - v }));
                        const float mix = std::clamp((amount + noise * 0.5f * inside - 0.5f) * 5.0f + 0.5f, 0.0f, 1.0f);
                        for (int c = 0; c < 3; c++) mixed[y * kPixels + x][c] = uint8_t(one[y * kPixels + x][c] * (1 - mix) + other[y * kPixels + x][c] * mix + 0.5f);
                    }
                    pictures.push_back(std::move(mixed));
                }
                return borders[{ a, b }] = made;
            }

            int entry(int picture, int turn, int a, int b, int away = 0) {
                const auto [it, added] = known.try_emplace({ picture, turn, a, away }, int(tiles.size()));
                if (added) {
                    if (tiles.size() >= 256) { known.erase(it); return away != 0 ? 0 : 1; }
                    tiles.push_back({ picture, turn, a, b, away });
                }
                return it->second;
            }

            // corner: the materials of up left, up right, down left and down right. x, y: the cell, for the images that take several.
            int tile(const int (&corner)[4], int x, int y, bool away) {
                const auto whole = [&](int k) { const int n = side[k]; return entry(first[k] + ((y % n) + n) % n * n + ((x % n) + n) % n, 5, k, k, away); }; // 5: not turned
                if (away) return whole(corner[0]);
                int times[kMaxMaterials] = {};
                for (int c : corner) times[c]++;
                int a = 0, b = -1;
                for (int k = 1; k < int(kMaxMaterials); k++) if (times[k] > times[a]) a = k;
                for (int k = 0; k < int(kMaxMaterials); k++) if (k != a && times[k] > 0 && (b < 0 || times[k] > times[b])) b = k;
                if (b < 0) return whole(a);
                if (a > b) std::swap(a, b);
                const int start = pair(a, b);
                if (start < 0) return whole(times[a] >= times[b] ? a : b);
                bool is[4];
                for (int i = 0; i < 4; i++) is[i] = corner[i] == b || (corner[i] != a && times[b] > times[a]);
                constexpr int shapes[4][4] = { { 1, 0, 0, 0 }, { 1, 1, 0, 0 }, { 1, 0, 0, 1 }, { 1, 1, 1, 0 } };
                // The orientations of the game: which corner of the picture goes in each corner of the cell
                for (int shape = 0; shape < 4; shape++) for (int turn = 0; turn < 8; turn++) {
                    bool same = true;
                    for (int i = 0; i < 4; i++) same = same && (shapes[shape][kTurns[turn][i]] != 0) == is[i];
                    if (same) return entry(start + shape, turn, a, b);
                }
                return whole(a);
            }

            static const int kTurns[8][4];

        private:
            std::map<std::array<int, 2>, int> borders;
            int pairs_left = 0;
        };

        const int Grounds::kTurns[8][4] = { { 2, 3, 0, 1 }, { 3, 2, 1, 0 }, { 0, 2, 1, 3 }, { 2, 0, 3, 1 }, { 1, 0, 3, 2 }, { 0, 1, 2, 3 }, { 3, 1, 2, 0 }, { 1, 3, 0, 2 } };

        // All the pictures share 256 colors: the space of colors is cut in boxes, always by the longest side of the one that has the most.
        void make_palette(const std::vector<Picture32>& pictures, std::vector<uint16_t>& palette, std::vector<std::vector<uint8_t>>& pixels) {
            struct Color { std::array<uint8_t, 3> c; uint32_t count; };
            std::map<std::array<uint8_t, 3>, uint32_t> all;
            for (const auto& picture : pictures) for (const auto& c : picture) all[{ uint8_t(c[0] >> 3), uint8_t(c[1] >> 3), uint8_t(c[2] >> 3) }]++;
            std::vector<Color> colors;
            for (const auto& [c, count] : all) colors.push_back({ c, count });
            struct Box { size_t from, to; int axis; uint64_t weight; };
            const auto box_of = [&](size_t from, size_t to) {
                int low[3] = { 32, 32, 32 }, high[3] = { -1, -1, -1 };
                uint64_t count = 0;
                for (size_t i = from; i < to; i++) { count += colors[i].count; for (int k = 0; k < 3; k++) { low[k] = std::min(low[k], int(colors[i].c[k])); high[k] = std::max(high[k], int(colors[i].c[k])); } }
                int axis = 0;
                for (int k = 1; k < 3; k++) if (high[k] - low[k] > high[axis] - low[axis]) axis = k;
                return Box{ from, to, axis, count * uint64_t(high[axis] - low[axis]) };
            };
            std::vector<Box> boxes = { box_of(0, colors.size()) };
            while (boxes.size() < 256) {
                size_t best = 0;
                for (size_t i = 1; i < boxes.size(); i++) if (boxes[i].weight > boxes[best].weight) best = i;
                const Box box = boxes[best];
                if (box.weight == 0) break;
                std::sort(colors.begin() + box.from, colors.begin() + box.to, [&](const Color& a, const Color& b) { return a.c[box.axis] != b.c[box.axis] ? a.c[box.axis] < b.c[box.axis] : a.c < b.c; });
                uint64_t total = 0, half_way = 0;
                for (size_t i = box.from; i < box.to; i++) total += colors[i].count;
                size_t middle = box.from + 1;
                for (size_t i = box.from; i + 1 < box.to; i++) { half_way += colors[i].count; middle = i + 1; if (half_way * 2 >= total) break; }
                boxes[best] = box_of(box.from, middle);
                boxes.push_back(box_of(middle, box.to));
            }
            std::map<std::array<uint8_t, 3>, uint8_t> number;
            palette.assign(256, 1);
            for (size_t i = 0; i < boxes.size(); i++) {
                uint64_t sum[3] = {}, count = 0;
                for (size_t k = boxes[i].from; k < boxes[i].to; k++) { count += colors[k].count; for (int c = 0; c < 3; c++) sum[c] += uint64_t(colors[k].c[c]) * colors[k].count; number[colors[k].c] = uint8_t(i); }
                const auto part = [&](int c) { return int((sum[c] + count / 2) / count); };
                palette[i] = uint16_t(part(0) << 11 | part(1) << 6 | part(2) << 1 | 1);
            }
            for (const auto& picture : pictures) {
                pixels.emplace_back();
                for (const auto& c : picture) pixels.back().push_back(number[{ uint8_t(c[0] >> 3), uint8_t(c[1] >> 3), uint8_t(c[2] >> 3) }]);
            }
        }

        // The map that the other cars use to find their way: squares that are cut in four until each one is all free or all blocked.
        struct Paths {
            const Terrain& terrain;
            std::vector<std::array<uint16_t, 5>> nodes; // How far the node that has it is, and its four parts
            int left, top;            // Of the map in the world

            explicit Paths(const Terrain& t) : terrain(t), left(t.zone_x() * kZone + t.left), top(t.zone_y() * kZone + t.top) {}
            // -1: some are free and others aren't
            int state(int x, int y, int size) const {
                const int x0 = x - left, y0 = y - top;
                if (x0 >= terrain.track.width || y0 >= terrain.track.height || x0 + size <= 0 || y0 + size <= 0) return 0;
                if (size > 256) return -1;
                int free = 0;
                for (int b = y0; b < y0 + size; b++) for (int a = x0; a < x0 + size; a++) {
                    free += terrain.open(terrain.flip_cell(a), b);
                    if (free != 0 && free != (b - y0) * size + a - x0 + 1) return -1;
                }
                return free != 0 ? 1 : 0;
            }
            void add(int x, int y, int size, int parent) {
                const int here = int(nodes.size());
                nodes.push_back({ uint16_t(parent < 0 ? 0 : here - parent), 0, 0, 0, 0 });
                const int part = size / 2;
                for (int i = 0; i < 4; i++) {
                    const int px = x + (i & 1) * part, py = y + (i >> 1) * part, all = state(px, py, part);
                    // The biggest free squares are cut too: cars go through the center of each one.
                    if (all == 0) continue;
                    if (all == 1 && part <= 8) { nodes[here][1 + i] = 0x8F80; continue; }
                    nodes[here][1 + i] = uint16_t(nodes.size() - here);
                    add(px, py, part, here);
                }
            }
        };

        // The tree where the game keeps the objects that don't move: each node divides the map in two along x (1) or z (2), and the first
        // half is the one that has the lowest values.
        void divide(std::string& out, std::vector<std::array<uint32_t, 2>> places, int depth = 0) {
            int axis = -1;
            uint32_t longest = 0;
            for (int k = 0; k < 2 && places.size() > 4 && depth < 12; k++) {
                const auto [low, high] = std::minmax_element(places.begin(), places.end(), [&](const auto& a, const auto& b) { return a[k] < b[k]; });
                if ((*high)[k] - (*low)[k] > longest) { longest = (*high)[k] - (*low)[k]; axis = k; }
            }
            if (axis < 0) { half(out, 0); return; }
            std::sort(places.begin(), places.end(), [&](const auto& a, const auto& b) { return a[axis] != b[axis] ? a[axis] < b[axis] : a[1 - axis] < b[1 - axis]; });
            const auto apart = [&](size_t i) { return places[i][axis] - places[i - 1][axis]; };
            size_t middle = places.size() / 2;
            while (middle > 1 && apart(middle) == 0) middle--;
            while (middle + 1 < places.size() && apart(middle) == 0) middle++;
            half(out, axis + 1);
            word(out, places[middle - 1][axis] + apart(middle) / 2);
            divide(out, { places.begin(), places.begin() + middle }, depth + 1);
            divide(out, { places.begin() + middle, places.end() }, depth + 1);
        }

        // What can appear in a place: a bit for each thing of the game, that chooses one of them
        constexpr uint32_t kUpgrade = 1 << 19, kShield = 1 << 20, kJammer = 1 << 21, kHealth = 1 << 22, kRocket = 1 << 25, kMissile = 1 << 26, kCannon = 1 << 27, kMortar = 1 << 28, kMines = 1 << 29, kSpecial = 1 << 30;
        constexpr uint32_t kWeapons = kRocket | kMissile | kCannon | kMortar | kMines, kPowers = kUpgrade | kShield | kJammer | kHealth;
        constexpr uint32_t kThings[KINDS] = { 0, 0, kWeapons | kSpecial | kPowers, kWeapons, kPowers, kCannon, kRocket, kMissile, kMortar, kMines, kSpecial, kHealth, kShield, kJammer, kUpgrade };

        // The ones that the track doesn't have, in places where a car can be
        void complete(const Terrain& terrain, std::vector<Thing>& things) {
            const Track& track = terrain.track;
            int starts = 0, enemies = 0, items = 0;
            for (const Thing& thing : things) (thing.kind == START ? starts : thing.kind == ENEMY ? enemies : items)++;
            Chance chance{ 0x2545F491u };
            const auto find = [&](float far, int border, int around) { // As far as possible from the others
                float x = track.width / 2.0f, y = track.height / 2.0f, best = -1.0f;
                for (int attempt = 0; attempt < 60; attempt++) {
                    const int cx = border + chance.up_to(track.width - 2 * border), cy = border + chance.up_to(track.height - 2 * border);
                    bool room = true;
                    for (int b = -around; b <= around && room; b++) for (int a = -around; a <= around && room; a++) room = terrain.open(cx + a, cy + b);
                    if (!room) continue;
                    float nearest = far;
                    for (const Thing& other : things) nearest = std::min(nearest, std::hypot(other.x - cx, other.y - cy));
                    if (nearest > best) { best = nearest; x = cx + 0.5f; y = cy + 0.5f; }
                }
                return std::array<float, 2>{ x, y };
            };
            const auto to_center = [&](float x, float y) { return std::atan2(track.width / 2.0f - x, y - track.height / 2.0f) * 57.29578f; };
            for (; starts < 4; starts++) { const auto at = find(60.0f, 12, 3); things.push_back({ START, at[0], at[1], to_center(at[0], at[1]) }); }
            for (; enemies < 6; enemies++) { const auto at = find(60.0f, 12, 3); things.push_back({ ENEMY, at[0], at[1], to_center(at[0], at[1]) }); }
            constexpr int kinds[] = { WEAPON, POWER, WEAPON, SPECIAL, WEAPON };
            if (items == 0) for (int i = 0; i < 45; i++) { const auto at = find(30.0f, 4, 1); things.push_back({ kinds[i % std::size(kinds)], at[0], at[1], 0 }); }
        }
    }

    std::vector<Thing> filled(const Track& track) {
        std::vector<Thing> things = track.things;
        complete(Terrain(track), things);
        return things;
    }

    static std::string loading_file(const Track& track);

    static size_t models_pieces(const std::string& models) { return size_t(uint8_t(models[0x1A])) << 8 | uint8_t(models[0x1B]); }

    std::string build(const Track& track, const std::string& base) {
        const auto number = [&](size_t at, int bytes) { uint32_t n = 0; for (int i = 0; i < bytes; i++) n = n << 8 | uint8_t(base[at + i]); return n; };
        if (base.size() < 12 || base.compare(0, 4, "FORM") != 0) return {};
        const Terrain terrain(track);
        if (terrain.wide * terrain.tall > 63) return {};
        Grounds grounds(track);

        std::string zones;
        // The table goes through the zones along x first.
        std::string map(2048, '\0');
        int count = 0;
        const auto corner = [&](int x, int y) { return terrain.material(x, y); };
        for (int zy = 0; zy < terrain.tall; zy++) for (int zx = 0; zx < terrain.wide; zx++) {
            const int place = ((terrain.zone_y() + zy) * 32 + terrain.zone_x() + zx) * 2;
            map[place + 1] = char(++count);
            std::string data;
            for (int i = 0; i < kZone; i++) for (int k = 0; k < kZone; k++) {
                const int x = terrain.flip(zx * kZone + i - terrain.left), y = zy * kZone + k - terrain.top;
                const float sx = terrain.metres(x + 1, y) - terrain.metres(x - 1, y), sy = terrain.metres(x, y + 1) - terrain.metres(x, y - 1);
                // The sun is up and to the left of the map.
                const float light = (8.0f * 0.8f + (sx + sy) * 0.42f) / std::sqrt(64.0f + sx * sx + sy * sy) / 0.8f;
                const int corners[4] = { corner(x, y), corner(x - 1, y), corner(x, y + 1), corner(x - 1, y + 1) };
                half(data, terrain.level(x, y) + 0x200);
                data += char(std::clamp(int(std::lround(light * 18.0f)), 8, 31) << 3);
                data += char(grounds.tile(corners, -x, y, terrain.outside(x, y) > 0 || terrain.outside(x - 1, y + 1) > 0));
            }
            chunk(zones, "ZONE", data);
        }

        std::vector<uint16_t> palette;
        std::vector<std::vector<uint8_t>> pixels;
        make_palette(grounds.pictures, palette, pixels);
        std::string image;
        for (int v : { 0x0201, 0x0100, kAcross * kPixels, kDown * kPixels }) half(image, v);
        for (uint16_t color : palette) half(image, color);
        const size_t start = image.size();
        image.resize(start + kAcross * kDown * kPixels * kPixels);
        for (size_t i = 0; i < pixels.size() && i < size_t(kAcross * kDown); i++) for (int y = 0; y < kPixels; y++)
            std::memcpy(&image[start + (i / kAcross * kPixels + y) * kAcross * kPixels + i % kAcross * kPixels], &pixels[i][y * kPixels], kPixels);

        std::string table;
        for (size_t i = 0; i < 256; i++) {
            const auto tile = i < grounds.tiles.size() ? grounds.tiles[i] : std::array<int, 5>{ 0, 5, 0, 0, 1 };
            const Ground &a = track.grounds[tile[2]], &b = track.grounds[tile[3]];
            for (int v : { 3, tile[0] % kAcross * kPixels, tile[0] / kAcross * kPixels, tile[1], (a.grip + b.grip) / 2, (a.drag + b.drag) / 2, 0, tile[4] != 0 ? 7 : 0 }) half(table, v);
            table.resize(table.size() + 24);
        }

        Paths paths(terrain);
        paths.add(0, 0, 2048, -1);
        if (paths.nodes.size() > 0x1FFF) return {};
        std::string ways;
        for (const auto& node : paths.nodes) for (uint16_t v : node) half(ways, v);

        const std::vector<Thing> things = filled(track);
        std::string objects;
        const auto place = [&](int kind, int id, uint32_t flags, float x, float height, float y, float turn, int file, int piece, uint32_t life, const char* name) {
            std::string head;
            head += '\0';
            head += char(kind);
            half(head, id);
            word(head, flags);
            word(head, uint32_t((terrain.zone_x() * kZone + terrain.left + track.width - 1 - x) * 65536.0f));
            word(head, uint32_t(((height + 0x200) / 32.0f) * 65536.0f));
            word(head, uint32_t((terrain.zone_y() * kZone + terrain.top + y) * 65536.0f));
            half(head, 0);
            half(head, 2048 + int(std::lround(turn * 4096.0f / 360.0f)));
            half(head, 0);
            half(head, file);
            half(head, piece);
            word(head, life);
            head += name;
            head += '\0';
            std::string object = "OBJ ";
            chunk(object, "HEAD", head);
            chunk(objects, "FORM", object);
        };
        int starts = 0, enemies = 0, items = 256;
        for (const Thing& thing : things) {
            const bool item = kThings[thing.kind] != 0;
            if ((thing.kind == START && starts >= 4) || (thing.kind == ENEMY && enemies >= 9)) continue;
            const int id = thing.kind == START ? -++starts : thing.kind == ENEMY ? ++enemies : items++;
            // The model of an item: 13 is the box of any arena, and the game changes it for what comes out
            place(5, id, item ? kThings[thing.kind] | 0x00014809 : 0x00010001, thing.x, terrain.ground(thing.x, thing.y) - 6.4f, thing.y, thing.turn, item ? 1 : -1, item ? 13 : -1, 0, item ? "I_Surprise" : "PlaceHolder");
        }
        // The game doesn't know the name, and gives them what any building does. 0x40: the cars can go over it.
        std::vector<std::array<uint32_t, 2>> places;
        for (const Object& object : track.objects) {
            places.push_back({ uint32_t((terrain.zone_x() * kZone + terrain.left + track.width - 1 - object.x) * 65536.0f), uint32_t((terrain.zone_y() * kZone + terrain.top + object.y) * 65536.0f) });
            const Model& model = track.models[object.model];
            place(0, 100, 0x00010001 | (model.drivable() ? 0x40 : 0), object.x, kDeepest - terrain.base(object) / kStep, object.y, object.turn, 0, object.model, uint32_t(std::max(model.life, 1)), "Building");
        }

        // One of the pictures of the base is shown, and which one depends on the mission, so all of them are the one of the track.
        const auto before = std::chrono::steady_clock::now();
        const std::string picture = loading_file(track);
        std::fprintf(stderr, "[Tracks] Loading picture: %.0f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count());

        // Everything goes in the place of what it replaces.
        std::string out = "TERR";
        std::set<std::string> done;
        for (size_t at = 12; at + 8 <= base.size(); ) {
            const std::string name = base.substr(at, 4);
            const size_t size = number(at + 4, 4);
            if (size > base.size() - at - 8) return {};
            const std::string kind = name == "FORM" && size >= 4 ? base.substr(at + 8, 4) : name;
            const auto once = [&](const std::string& made) { if (done.insert(kind).second) out += made; };
            const auto with = [&](const std::string& data) { std::string made; chunk(made, kind.c_str(), data); once(made); };
            if (kind == "TITL") with(track.name);
            else if (kind == "TEXT") with(track.place);
            else if (kind == "HEAD" && size >= 6) {
                std::string head = base.substr(at + 8, size);
                head[4] = head[5] = '\0'; // How many junctions its roads have
                const int area = track.width * track.height;
                if (size >= 16) {
                    head[13] = char(track.weapons > 0 ? track.weapons : std::clamp(area / 2500, 6, 20));
                    head[15] = char(track.powers > 0 ? track.powers : std::clamp(area / 5500, 3, 9));
                }
                with(head);
            } else if (kind == "XBMP") with(image);
            else if (kind == "XLSC" && size >= 4 && !picture.empty()) chunk(out, "XLSC", base.substr(at + 8, 4) + picture);
            else if (kind == "TINF") with(table);
            else if (kind == "ZONE") once(zones);
            else if (kind == "ZMAP") with(map);
            else if (kind == "AIMP") with(ways);
            else if (kind == "XOBF" && !track.models.empty() && done.insert(kind).second) {
                // The first ones are the models of the arena, and the others the ones of the things that can be taken.
                const std::string& models = track.scenery;
                std::string file = "XOBF";
                chunk(file, "BIN ", models);
                chunk(file, "ANM ", std::string((models_pieces(models) + 2) * 4, '\0')); // Nothing moves
                chunk(out, "FORM", file);
            }
            else if (kind != "RECT" && kind != "JUNC" && kind != "RSEG" && kind != "BSP " && kind != "OBJ ") out += base.substr(at, 8 + size + size % 2);
            at += 8 + size + size % 2;
        }
        std::string tree;
        divide(tree, places);
        chunk(out, "BSP ", tree);
        out += objects;
        std::string file;
        chunk(file, "FORM", out);
        return file;
    }

    namespace {
        // The hour of each base: the top of the sky, the horizon and how much light the ground gets
        struct Sky { Vec top, low; float light; };
        constexpr Sky kSkies[std::size(kBases)] = {
            { { 74, 92, 128 }, { 236, 168, 92 }, 0.95f }, { { 92, 134, 176 }, { 238, 196, 140 }, 1.0f }, { { 8, 10, 26 }, { 58, 44, 84 }, 0.62f }, { { 96, 84, 150 }, { 224, 178, 200 }, 1.0f },
            { { 88, 100, 122 }, { 196, 176, 160 }, 0.9f }, { { 92, 70, 104 }, { 240, 188, 84 }, 0.85f }, { { 88, 128, 172 }, { 226, 206, 176 }, 1.0f }, { { 80, 128, 140 }, { 222, 190, 150 }, 0.95f },
            { { 92, 140, 172 }, { 226, 234, 240 }, 1.05f }, { { 92, 134, 196 }, { 214, 224, 236 }, 1.0f }, { { 96, 42, 40 }, { 246, 142, 52 }, 0.85f },
        };

        uint8_t byte_of(float v) { return uint8_t(std::clamp(v, 0.0f, 255.0f)); }

        struct Camera { float x, y, turn, eye; }; // In cells, but eye, in metres. turn: clockwise from the north, in radians
    }

    // fine: how many points of each side of a pixel it looks at. seen: how many points the box of each object takes, that
    // is enough to choose the camera
    static Image view(const Track& track, const Terrain& terrain, const Camera& camera, int width, int height, int fine, std::vector<int>* seen = nullptr) {
        const int across = width * fine, down = height * fine;
        const Sky& sky = kSkies[track.base];
        const Vec air = sky.low * 0.9f;
        const float x0 = camera.x, y0 = camera.y, eye = camera.eye, middle = down * 0.42f, scale = across * 0.5f; // Everything in cells but the heights
        const float ahead_x = std::sin(camera.turn), ahead_y = -std::cos(camera.turn); // To the right, it's { -ahead_y, ahead_x }
        std::vector<Vec> colors(size_t(across) * down);
        std::vector<float> depth(colors.size(), 1e9f);
        std::vector<int> owner(seen != nullptr ? colors.size() : 0, -1);
        const auto lit = [&](Vec color, float light, float far) {
            const float mist = std::min(0.55f, far / 300.0f);
            return color * (light * sky.light * (1 - mist)) + air * mist;
        };

        // The ground: each column of the picture, from the nearest place to the farthest
        for (int column = 0; column < across; column++) {
            for (int row = 0; row < down; row++) {
                const float k = std::min(1.0f, float(row) / (middle * 1.1f));
                colors[size_t(row) * across + column] = sky.top * (1 - k) + sky.low * k;
            }
            const float side = (column + 0.5f) / across * 2.0f - 1.0f;
            int lowest = down;
            for (float far = 2.0f; far < 260.0f && lowest > 0; far += 0.05f + far * 0.004f) {
                const float px = x0 + (ahead_x - side * ahead_y) * far, py = y0 + (ahead_y + side * ahead_x) * far;
                const int x = int(std::floor(px)), y = int(std::floor(py));
                if (terrain.outside(x, y) > 1) { if (far < 8.0f) continue; break; }
                const float high = (kDeepest - terrain.ground(px, py)) * kStep;
                const int row = std::max(0, int(middle + (eye - high) / (far * 4.0f) * scale));
                if (row >= lowest) continue;
                const float slope = terrain.metres(x + 1, y) - terrain.metres(x - 1, y) + terrain.metres(x, y + 1) - terrain.metres(x, y - 1);
                const Ground& ground = track.grounds[size_t(terrain.material(x, y))];
                Vec color{ float(ground.color >> 16), float(ground.color >> 8 & 255), float(ground.color & 255) };
                if (const Image& image = ground.image; !image.pixels.empty()) {
                    // Two cells for each image. Far away, only a mean of it, or it would be all noise.
                    const auto point = [&](float u, float v) {
                        const int a = int((u * 0.5f - std::floor(u * 0.5f)) * image.width) % image.width, b = int((v * 0.5f - std::floor(v * 0.5f)) * image.height) % image.height;
                        const uint8_t* pixel = &image.pixels[(size_t(b) * image.width + a) * 3];
                        return Vec{ float(pixel[0]), float(pixel[1]), float(pixel[2]) };
                    };
                    color = {};
                    const float wide = std::min(2.0f, far / scale + far * far * 0.0004f);
                    for (int k = 0; k < 9; k++) color = color + point(px + (k % 3 - 1) * wide / 3, py + (k / 3 - 1) * wide / 3) * (1.0f / 9);
                }
                color = lit(color, std::clamp(0.95f + slope * 0.08f, 0.45f, 1.35f), far);
                for (int r = row; r < lowest; r++) { colors[size_t(r) * across + column] = color; depth[size_t(r) * across + column] = far; }
                lowest = row;
            }
        }

        // Its objects, over what is behind them
        for (size_t number = 0; number < track.objects.size(); number++) {
            const Object& object = track.objects[number];
            const Model& model = track.models[object.model];
            const float floor = terrain.base(object), angle = object.turn / 57.29578f, c = std::cos(angle), s = std::sin(angle);
            std::vector<Drawn> box;
            if (seen != nullptr) for (int k = 0; k < 6; k++) { // Two triangles for each side
                std::array<Vec, 4> side;
                for (int i = 0; i < 4; i++) {
                    float at[3];
                    at[k / 2] = float(k % 2);
                    at[(k / 2 + 1) % 3] = float(i == 1 || i == 2);
                    at[(k / 2 + 2) % 3] = float(i >= 2);
                    side[size_t(i)] = { model.low.x + (model.high.x - model.low.x) * at[0], model.low.y + (model.high.y - model.low.y) * at[1], model.low.z + (model.high.z - model.low.z) * at[2] };
                }
                for (int i = 1; i < 3; i++) { Drawn face; face.c[0].p = side[0]; face.c[1].p = side[size_t(i)]; face.c[2].p = side[size_t(i) + 1]; box.push_back(face); }
            }
            for (const Drawn& face : seen != nullptr ? box : model.faces) {
                struct Point { float x, y, near, u, v; } points[4];
                int count = 0;
                Vec corners[3];
                float fars[3];
                for (int k = 0; k < 3; k++) {
                    const Vec p = face.c[k].p;
                    const float dx = (p.x * c + p.z * s) / 4.0f + object.x - x0, dy = (p.x * s - p.z * c) / 4.0f + object.y - y0;
                    corners[k] = { dy * ahead_x - dx * ahead_y, floor - p.y, 0 };
                    fars[k] = dx * ahead_x + dy * ahead_y;
                }
                constexpr float kClosest = 1.0f;
                for (int k = 0; k < 3; k++) { // What is behind the camera is cut.
                    const int n = (k + 1) % 3;
                    const auto add = [&](float t) {
                        const Vec at = corners[k] * (1 - t) + corners[n] * t;
                        const float far = fars[k] * (1 - t) + fars[n] * t, near = 1.0f / far;
                        points[count++] = { scale * (1 + at.x * near), middle + (eye - at.y) / 4.0f * near * scale, near, (face.c[k].u * (1 - t) + face.c[n].u * t) * near, (face.c[k].v * (1 - t) + face.c[n].v * t) * near };
                    };
                    if (fars[k] >= kClosest) add(0.0f);
                    if ((fars[k] >= kClosest) != (fars[n] >= kClosest) && count < 4) add((kClosest - fars[k]) / (fars[n] - fars[k]));
                }
                const Vec normal = unit(cross({ corners[1].x - corners[0].x, (corners[1].y - corners[0].y) / 4, fars[1] - fars[0] }, { corners[2].x - corners[0].x, (corners[2].y - corners[0].y) / 4, fars[2] - fars[0] }));
                const float light = 0.62f + 0.38f * std::abs(normal.y) + 0.2f * std::abs(normal.x);
                const Tile* tile = seen == nullptr ? &model.tiles[size_t(face.tile)] : nullptr;
                for (int t = 2; t < count; t++) {
                    const Point &a = points[0], &b = points[t - 1], &d = points[t];
                    const float area = (b.x - a.x) * (d.y - a.y) - (d.x - a.x) * (b.y - a.y);
                    if (!(std::abs(area) > 1e-4f)) continue;
                    const auto inside = [](float v, int most) { return int(std::clamp(v, 0.0f, float(most))); };
                    const int x1 = inside(std::min({ a.x, b.x, d.x }), across), x2 = inside(std::max({ a.x, b.x, d.x }) + 1, across), y1 = inside(std::min({ a.y, b.y, d.y }), down), y2 = inside(std::max({ a.y, b.y, d.y }) + 1, down);
                    for (int y = y1; y < y2; y++) for (int x = x1; x < x2; x++) {
                        const float qx = x + 0.5f, qy = y + 0.5f;
                        const float m = ((qx - a.x) * (d.y - a.y) - (d.x - a.x) * (qy - a.y)) / area, n = ((b.x - a.x) * (qy - a.y) - (qx - a.x) * (b.y - a.y)) / area;
                        if (m < 0 || n < 0 || m + n > 1) continue;
                        const auto mix = [&](float i, float j, float k) { return i + (j - i) * m + (k - i) * n; };
                        const float far = 1.0f / mix(a.near, b.near, d.near);
                        const size_t at = size_t(y) * across + x;
                        if (far >= depth[at]) continue;
                        if (seen != nullptr) { depth[at] = far; owner[at] = int(number); continue; }
                        const int u = int(std::floor(mix(a.u, b.u, d.u) * far)) & (kTile - 1), v = int(std::floor(mix(a.v, b.v, d.v) * far)) & (kTile - 1);
                        const uint8_t pair = tile->pixels[(v * kTile + u) / 2];
                        const uint16_t color = tile->colors[(u & 1) != 0 ? pair & 15 : pair >> 4];
                        if ((color & 1) == 0) continue; // A hole
                        depth[at] = far;
                        colors[at] = lit(Vec{ float(color >> 11 & 31), float(color >> 6 & 31), float(color >> 1 & 31) } * (255.0f / 31), light, far);
                    }
                }
            }
        }

        if (seen != nullptr) {
            seen->assign(track.objects.size(), 0);
            for (const int number : owner) if (number >= 0) (*seen)[size_t(number)]++;
        }

        Image made;
        made.width = width;
        made.height = height;
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
            Vec sum;
            for (int b = 0; b < fine; b++) for (int a = 0; a < fine; a++) sum = sum + colors[size_t(y * fine + b) * across + x * fine + a];
            sum = sum * (1.0f / (fine * fine));
            for (const float v : { sum.x, sum.y, sum.z }) made.pixels.push_back(byte_of(v));
        }
        return made;
    }

    // All of it, from the south
    static Camera far_camera(const Track& track, const Terrain& terrain) {
        const int x = track.width / 2;
        float eye = 0.0f;
        for (int y = int(track.height * 0.7f); y < track.height; y++) eye = std::max(eye, terrain.metres(x, y));
        return { track.width * 0.5f, track.height * 0.92f, 0.0f, eye + 9.0f };
    }

    static Image far_view(const Track& track, int width, int height, int fine) {
        const Terrain terrain(track);
        return view(track, terrain, far_camera(track, terrain), width, height, fine);
    }

    // The place where its objects are best seen, or all of the track if it has none
    static Camera best_camera(const Track& track, const Terrain& terrain) {
        const Camera usual = far_camera(track, terrain);
        // The object that has the most and the biggest ones around
        const auto size = [&](const Object& object) { const Model& model = track.models[object.model]; return std::max({ model.high.x - model.low.x, model.high.y - model.low.y, model.high.z - model.low.z }) / 4.0f; };
        constexpr float kAround = 24.0f; // Cells
        const Object* middle = nullptr;
        float most = 0.0f;
        for (const Object& object : track.objects) {
            float sum = 0.0f;
            for (const Object& other : track.objects) if (const float far = std::hypot(other.x - object.x, other.y - object.y); far < kAround) sum += std::sqrt(size(other)) * (1.0f - far / kAround);
            if (sum > most) { most = sum; middle = &object; }
        }
        if (middle == nullptr) return usual;
        float reach = size(*middle), x = 0.0f, y = 0.0f, count = 0.0f;
        for (const Object& other : track.objects) if (std::hypot(other.x - middle->x, other.y - middle->y) < kAround) { x += other.x; y += other.y; count++; }
        x /= count;
        y /= count;
        for (const Object& other : track.objects) if (const float far = std::hypot(other.x - x, other.y - y); far < kAround) reach = std::max(reach, far);

        Camera best = usual;
        float top = 0.0f;
        std::vector<int> seen;
        constexpr int kWide = 80, kHigh = 28, kTurns = 12;
        for (int i = 0; i < kTurns * 3; i++) {
            const float turn = float(i % kTurns) * 6.2831853f / kTurns, far = std::max(4.0f, reach * (0.6f + 0.4f * float(i / kTurns)));
            Camera camera{ x - std::sin(turn) * far, y + std::cos(turn) * far, turn, 0.0f };
            const int cx = int(camera.x), cy = int(camera.y);
            if (!terrain.open(cx, cy)) continue;
            for (int k = 0; k < 9; k++) camera.eye = std::max(camera.eye, terrain.metres(cx + k % 3 - 1, cy + k / 3 - 1));
            camera.eye += 5.0f + far * 0.12f;
            view(track, terrain, camera, kWide, kHigh, 1, &seen);
            // Many of them are better than only one, and what covers the others is worse.
            constexpr int kEnough = kWide * kHigh / 12;
            float score = 0.0f;
            for (const int points : seen) score += std::sqrt(float(std::min(points, kEnough))) - float(std::max(0, points - kEnough)) / 40.0f;
            if (score > top) { top = score; best = camera; }
        }
        return best;
    }

    Image fit_picture(const Image& image, int width, int height) { return shrink(image, width, height, true); }

    Image loading_picture(const Track& track) {
        Image image = track.loading;
        if (image.pixels.empty()) {
            const Terrain terrain(track);
            image = view(track, terrain, best_camera(track, terrain), kLoadingWidth, kLoadingHeight, 2);
        }
        // The ones of the game look like a photo with burnt borders over a black background.
        Chance chance{ 0x6D2B79F5u };
        constexpr int kSpan = 6;
        std::vector<float> bites;
        for (int i = 0; i < 2 * (kLoadingWidth + kLoadingHeight) / kSpan + 8; i++) bites.push_back(float(chance.up_to(1000)) / 1000.0f);
        const auto bite = [&](int along, int from) {
            const int i = along / kSpan;
            const float k = float(along % kSpan) / kSpan;
            return 3.0f + 5.0f * (bites[size_t(from + i)] * (1 - k) + bites[size_t(from + i + 1)] * k);
        };
        constexpr int kSide = kLoadingWidth / kSpan + 2, kUp = kLoadingHeight / kSpan + 2;
        for (int y = 0; y < kLoadingHeight; y++) for (int x = 0; x < kLoadingWidth; x++) {
            const float inside = std::min({ y - bite(x, 0), kLoadingHeight - 1 - y - bite(x, kSide), x - bite(y, 2 * kSide), kLoadingWidth - 1 - x - bite(y, 2 * kSide + kUp) });
            const float light = std::clamp(inside / 5.0f, 0.0f, 1.0f), burnt = std::clamp((inside - 2.0f) / 9.0f, 0.0f, 1.0f);
            uint8_t* pixel = &image.pixels[(size_t(y) * kLoadingWidth + x) * 3];
            const float keep[3] = { 0.75f + 0.25f * burnt, 0.55f + 0.45f * burnt, 0.35f + 0.65f * burnt };
            for (int k = 0; k < 3; k++) pixel[k] = byte_of(pixel[k] * light * keep[k]);
        }
        return image;
    }

    // As the game keeps them: a JPEG with half of the colors, that is what it knows how to read. The size is always the same one, so that
    // the memory of the game is the same in all the devices of a match.
    static std::string loading_file(const Track& track) {
        constexpr size_t kSize = 14 * 1024;
        const Image image = loading_picture(track);
        std::string data;
        for (int quality = 88; quality >= 8; quality -= 8) {
            data.clear();
            stbi_write_jpg_to_func([](void* to, void* bytes, int size) { static_cast<std::string*>(to)->append(static_cast<const char*>(bytes), size_t(size)); }, &data, image.width, image.height, 3, image.pixels.data(), quality);
            if (data.size() <= kSize) break;
        }
        if (data.empty() || data.size() > kSize) return {};
        data.resize(kSize);
        return data;
    }

    void sign_colors(const Track& track, std::vector<uint16_t>& palette, std::vector<uint8_t>& pixels) {
        // The ones of the game have a dark border with round corners.
        Picture32 sign = track.sign;
        for (int y = 0; y < kSignHeight; y++) for (int x = 0; x < kSignWidth; x++) {
            const float dx = std::max(0.0f, 3.0f - std::min(x, kSignWidth - 1 - x)), dy = std::max(0.0f, 3.0f - std::min(y, kSignHeight - 1 - y));
            const float light = std::clamp((3.6f - std::hypot(dx, dy)) / 1.6f, 0.0f, 1.0f);
            for (uint8_t& c : sign[size_t(y) * kSignWidth + x]) c = uint8_t(c * light);
        }
        std::vector<std::vector<uint8_t>> made;
        make_palette({ sign }, palette, made);
        pixels = std::move(made[0]);
        // The memory for textures has the halves of each 8 bytes changed in the odd lines, and the game loads it already like that.
        for (int y = 1; y < kSignHeight; y += 2) for (int x = 0; x < kSignWidth; x += 8) std::swap_ranges(&pixels[size_t(y) * kSignWidth + x], &pixels[size_t(y) * kSignWidth + x] + 4, &pixels[size_t(y) * kSignWidth + x] + 4);
    }

    static std::vector<Ready> g_tracks;
    static int g_chosen = -1;
    static bool g_forced = false; // By V8_TRACK

    void show(std::vector<Ready> list) {
        g_tracks = std::move(list);
        g_forced = false;
        choose(-1);
        // For tests: V8_TRACK=name, or debug.v8.track in Android, chooses it for every match.
        std::string wanted;
        if (const char* text = std::getenv("V8_TRACK")) wanted = text;
#ifdef __ANDROID__
        char prop[PROP_VALUE_MAX] = {};
        if (__system_property_get("debug.v8.track", prop) > 0) wanted = prop;
#endif
        for (size_t i = 0; i < g_tracks.size(); i++) if (g_tracks[i]->id == wanted) choose(int(i));
        g_forced = g_chosen >= 0;
    }

    const std::vector<Ready>& tracks() { return g_tracks; }
    void choose(int track) { if (!g_forced) g_chosen = track < int(g_tracks.size()) ? track : -1; }
    const Track* chosen() { return g_chosen >= 0 ? g_tracks[g_chosen].get() : nullptr; }
}
