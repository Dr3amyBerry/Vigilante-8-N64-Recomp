// The editor of the tracks: brushes for the heights and for the ground, the things that are in the track, and what a model of
// another program becomes. What it saves is a folder as docs/PISTAS_PROPIAS.md explains, so any other program can go on with it.

#include "v8_track_editor.h"
#include "v8_editor_tools.h"
#include "v8_track.h"
#include "json/json.hpp"

#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>

namespace {
    using namespace v8::editor::tools;
    using v8::editor::Row;
    using v8::track::Ground;
    using v8::track::Object;
    using v8::track::Thing;
    using v8::track::Track;
    using nlohmann::json;

    enum Section { HILLS, GROUNDS, THINGS, BUILDINGS, SHAPE, DATA, SECTIONS };
    enum Tool { UP, DOWN, SMOOTH, LEVEL, TOOLS };
    enum Id { TOOL = 1, SIZE = 10, FORCE, UNDO = v8::editor::kUndo, WHICH, TEXTURE, SLOW, SLIPPERY, ADD, REMOVE, STEEP, FILL, KIND, TURN, DELETE_ONE, DELETE_ALL,
        WIDTH, HEIGHT, RANDOM, FLAT, TALLER, ROTATE, MODEL, NAME, PLACE, BASE, EDGE, WALL, WEAPONS, POWERS, PHOTO, LOADING,
        OBJECT_NEW = v8::editor::kObject, OBJECT, OBJECT_SIZE, OBJECT_LIFE, OBJECT_SOLID, OBJECT_TURN, OBJECT_UP, OBJECT_DELETE, OBJECT_CLEAR };
    constexpr float kCell = 4.0f;     // Metres
    constexpr float kHighest = 150.0f, kSteep = 2.0f;
    constexpr size_t kMostSteps = 24;
    constexpr int kTexture = 64;

    // The ones that the editor brings, made with noise
    struct Preset { const char *file, *es, *en; uint32_t color; int slow, slippery; };
    constexpr Preset kPresets[] = {
        { "hierba.png", "Hierba", "Grass", 0x4E7A34, 0, 0 }, { "asfalto.png", "Asfalto", "Asphalt", 0x4A4A4E, 0, 0 }, { "arena.png", "Arena", "Sand", 0xC2A46C, 15, 0 },
        { "roca.png", "Roca", "Rock", 0x7A7670, 0, 0 }, { "tierra.png", "Tierra", "Dirt", 0x80603E, 0, 0 }, { "nieve.png", "Nieve", "Snow", 0xDCE4EC, 0, 35 },
        { "cemento.png", "Cemento", "Concrete", 0x9C9A94, 0, 0 }, { "barro.png", "Barro", "Mud", 0x4E3A28, 30, 10 },
    };

    struct Kind : Ground { std::string file; }; // Its texture. Empty: only its color.
    // A model for the objects, with the files that it needs
    struct Building {
        std::string file;
        float size = 1.0f;
        int life = 100;
        bool solid = true;
        std::vector<std::string> files;
        std::shared_ptr<const v8::track::Model> ready;
        Vec color;                    // Its mean one, to see it from far away
    };
    // What an undo brings back
    struct Land {
        int width = 0, height = 0;    // In corners of cells
        std::vector<float> hills;     // Metres
        std::vector<uint8_t> ground;
        std::vector<Kind> kinds;
        std::vector<Thing> things;
        std::vector<Building> buildings;
        std::vector<Object> objects;
        json settings = json::object();
        int cells = 0;                // Of the longest side of the model
    };
    struct State {
        std::filesystem::path tracks;
        std::string id;               // Folder. Empty: it has never been saved.
        bool open = false, changed = false;
        Land now;
        std::deque<Land> before;
        Files textures;               // All that have been used, by name
        Model model;                  // What was imported, to be able to change its size
        Files images;
        std::vector<std::string> written;
        std::vector<Thing> automatic; // Where the game will put what the track doesn't say
        bool fresh = false;           // They are the ones of what there is now
        Image loading;                // What will be seen while it loads. Empty: something has changed

        int tool = UP, kind = 0, thing = v8::track::ANY, chosen = -1;
        int building = 0, object = -1; // Of the models, counting the ones that the editor brings, and of the objects
        float hold_x = 0, hold_y = 0; // From the pointer to the object that is being moved
        size_t memory = 0;            // What the models take in the console
        float size = 8.0f, force = 0.4f; // Radius of the brush in cells
        // The stroke that is being made
        bool stroke = false, moving = false;
        float last_x = 0, last_y = 0, level = 0;
        bool pointed = false;         // The pointer is over the ground
        float at_x = 0, at_y = 0;
    };
    State g;
    std::mutex g_mutex;
    float g_yaw = 0.0f, g_pitch = 52.0f, g_zoom = 1.0f, g_x = 0.0f, g_y = 0.0f, g_shape = 1.4f; // The camera looks at that place of the map. g_shape: width of the view for each unit of its height

    std::string text_of(const char* key) { const auto it = g.now.settings.find(key); return it != g.now.settings.end() && it->is_string() ? it->get<std::string>() : std::string(); }
    double number_of(const char* key, double other) { const auto it = g.now.settings.find(key); return it != g.now.settings.end() && it->is_number() ? it->get<double>() : other; }
    size_t place_of(const Land& s, int x, int y) { return size_t(std::clamp(y, 0, s.height - 1)) * s.width + std::clamp(x, 0, s.width - 1); }
    float high(const Land& s, int x, int y) { return s.hills[place_of(s, x, y)]; }
    float high_at(const Land& s, float x, float y) {
        const int ix = int(std::floor(x)), iy = int(std::floor(y));
        const float a = x - ix, b = y - iy;
        return (high(s, ix, iy) * (1 - a) + high(s, ix + 1, iy) * a) * (1 - b) + (high(s, ix, iy + 1) * (1 - a) + high(s, ix + 1, iy + 1) * a) * b;
    }

    void keep() {
        g.before.push_back(g.now);
        if (g.before.size() > kMostSteps) g.before.pop_front();
    }
    std::string touch() { g.changed = true; g.fresh = false; g.loading = {}; return {}; }

    // ---------- Textures ----------

    // Noise that fits with itself on the other side
    float noise(float x, float y, int cells, uint32_t seed) {
        const auto value = [&](int a, int b) {
            uint32_t n = uint32_t((a % cells + cells) % cells) * 374761393u + uint32_t((b % cells + cells) % cells) * 668265263u + seed * 2246822519u;
            n = (n ^ n >> 13) * 1274126177u;
            return float((n ^ n >> 16) & 0xFFFF) / 65535.0f;
        };
        const float px = x * cells, py = y * cells;
        const int ix = int(std::floor(px)), iy = int(std::floor(py));
        const auto soft = [](float t) { return t * t * (3 - 2 * t); };
        const float a = soft(px - ix), b = soft(py - iy);
        return (value(ix, iy) * (1 - a) + value(ix + 1, iy) * a) * (1 - b) + (value(ix, iy + 1) * (1 - a) + value(ix + 1, iy + 1) * a) * b;
    }

    std::string make_texture(uint32_t color, int kind) {
        std::vector<uint8_t> pixels;
        for (int y = 0; y < kTexture; y++) for (int x = 0; x < kTexture; x++) {
            const float u = float(x) / kTexture, v = float(y) / kTexture;
            const float broad = noise(u, v, 4, 11 + kind) - 0.5f, middle = noise(u, v, 12, 23 + kind) - 0.5f, fine = noise(u, v, 32, 37 + kind) - 0.5f, grain = noise(u, v, 64, 53 + kind) - 0.5f;
            float light = 1.0f + broad * 0.14f + middle * 0.14f + fine * 0.18f + grain * 0.18f;
            if (kind == 0) light += fine * 0.3f + grain * 0.2f;                                        // Blades
            if (kind == 1) light += grain * 0.25f - broad * 0.06f;
            if (kind == 2) light += std::sin((v * 8 + noise(u, v, 4, 71) * 1.2f) * 6.2832f) * 0.06f;   // Waves of the wind
            if (kind == 3) light += (std::abs(middle) < 0.05f ? -0.28f : 0.0f) + broad * 0.35f;        // Cracks
            if (kind == 5) light = 1.0f + broad * 0.06f + grain * 0.06f;
            if (kind == 6) light = 1.0f + broad * 0.08f + grain * 0.1f - ((x % 32 == 0 || y % 32 == 0) ? 0.22f : 0.0f); // Slabs
            for (int shift = 16; shift >= 0; shift -= 8) pixels.push_back(uint8_t(std::clamp(float(color >> shift & 255) * light, 0.0f, 255.0f)));
        }
        return png(pixels, kTexture, kTexture);
    }

    uint32_t mean(const Image& image) {
        const auto c = average(image.pixels.data(), image.width, image.height, 0, 0, image.width, image.height);
        return uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2];
    }

    // The colors are what tells the kinds of ground in ground.png, so there can't be two that are the same.
    uint32_t own_color(uint32_t color, int except = -1) {
        for (bool again = true; again;) {
            again = false;
            for (size_t k = 0; k < g.now.kinds.size(); k++) if (int(k) != except && g.now.kinds[k].color == color) { color = (color & 0xFFFF00) | ((color + 5) & 255); again = true; }
        }
        return color;
    }

    Kind preset(int number) {
        const Preset& from = kPresets[number];
        Kind kind;
        kind.file = from.file;
        kind.color = own_color(from.color);
        kind.drag = from.slow;
        kind.grip = from.slippery;
        std::string& data = g.textures[from.file];
        if (data.empty()) data = make_texture(from.color, number);
        read_image(data, kind.image);
        return kind;
    }

    int preset_of(const std::string& file) {
        for (int i = 0; i < int(std::size(kPresets)); i++) if (file == kPresets[i].file) return i;
        return -1;
    }

    std::string name_of(const Kind& kind) {
        if (const int number = preset_of(kind.file); number >= 0) return label(kPresets[number].es, kPresets[number].en);
        if (!kind.file.empty()) {
            std::string name = kind.file.substr(0, kind.file.rfind('.'));
            if (!name.empty() && name[0] >= 'a' && name[0] <= 'z') name[0] += 'A' - 'a';
            return name;
        }
        char text[16];
        std::snprintf(text, sizeof(text), "#%06X", kind.color);
        return label("Color ", "Color ") + text;
    }

    void usual_kinds() {
        g.now.kinds.clear();
        for (int i = 0; i < 4; i++) g.now.kinds.push_back(preset(i));
        g.now.settings["wall"] = 3;
    }

    // ---------- The whole ground ----------

    // It can't have more height than the game can keep.
    void limit() {
        const auto [low, top] = std::minmax_element(g.now.hills.begin(), g.now.hills.end());
        const float from = *low, range = *top - from;
        if (range > kHighest) for (float& h : g.now.hills) h = from + (h - from) * kHighest / range;
    }

    // Cuts what is left over, or repeats the border.
    void resize(int width, int height) {
        const Land old = g.now;
        const int dx = (width - old.width) / 2, dy = (height - old.height) / 2;
        g.now.width = width;
        g.now.height = height;
        g.now.hills.resize(size_t(width) * height);
        g.now.ground.resize(size_t(width) * height);
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
            g.now.hills[size_t(y) * width + x] = old.hills[place_of(old, x - dx, y - dy)];
            g.now.ground[size_t(y) * width + x] = old.ground[place_of(old, x - dx, y - dy)];
        }
        g.now.things.clear();
        for (Thing thing : old.things) {
            thing.x += dx;
            thing.y += dy;
            if (thing.x >= 1 && thing.y >= 1 && thing.x <= width - 2 && thing.y <= height - 2) g.now.things.push_back(thing);
        }
        g.now.objects.clear();
        for (Object object : old.objects) {
            object.x += dx;
            object.y += dy;
            if (object.x >= 0 && object.y >= 0 && object.x <= width - 1 && object.y <= height - 1) g.now.objects.push_back(object);
        }
        g.chosen = g.object = -1;
        g_x += dx;
        g_y += dy;
    }

    void rotate() {
        const Land old = g.now;
        g.now.width = old.height;
        g.now.height = old.width;
        // What was in the north goes to the east.
        for (int y = 0; y < old.height; y++) for (int x = 0; x < old.width; x++) {
            const size_t to = size_t(x) * g.now.width + (old.height - 1 - y), from = size_t(y) * old.width + x;
            g.now.hills[to] = old.hills[from];
            g.now.ground[to] = old.ground[from];
        }
        for (Thing& thing : g.now.things) {
            const float x = thing.x;
            thing.x = float(old.height - 1) - thing.y;
            thing.y = x;
            thing.turn = std::fmod(thing.turn + 90.0f, 360.0f);
        }
        for (Object& object : g.now.objects) {
            const float x = object.x;
            object.x = float(old.height - 1) - object.y;
            object.y = x;
            object.turn = std::fmod(object.turn + 90.0f, 360.0f);
        }
        const float x = g_x;
        g_x = float(old.height - 1) - g_y;
        g_y = x;
    }

    void random_hills() {
        static uint32_t seed = 1;
        seed = seed * 1664525u + 1013904223u;
        const Land& s = g.now;
        const float side = float(std::max(s.width, s.height));
        for (int y = 0; y < s.height; y++) for (int x = 0; x < s.width; x++) {
            const float u = x / side, v = y / side;
            const float parts = std::max(3.0f, side / 40.0f);
            float h = (noise(u, v, int(parts), seed >> 8) - 0.35f) * 22.0f + (noise(u, v, int(parts * 2.5f), seed >> 5) - 0.5f) * 7.0f;
            h = std::max(h, 0.0f);    // Flat places to fight in
            g.now.hills[size_t(y) * s.width + x] = h;
        }
    }

    bool steep(const Land& s, int x, int y) {
        const auto [low, top] = std::minmax({ high(s, x, y), high(s, x + 1, y), high(s, x, y + 1), high(s, x + 1, y + 1) });
        return top - low > kSteep;
    }

    // ---------- From a model ----------

    // Looks at the model from above: the height of each corner is the highest one that the model has there.
    std::string take_model() {
        Vec low{ 1e30f, 1e30f, 1e30f }, top{ -1e30f, -1e30f, -1e30f };
        for (const Face& face : g.model.faces) for (const Corner& c : face.c) { low = lowest(low, c.p); top = highest(top, c.p); }
        const float wide = top.x - low.x, deep = top.z - low.z, longest = std::max(wide, deep);
        if (!(longest > 1e-9f) || !std::isfinite(longest)) return "the model is flat";
        if (std::min(wide, deep) < longest * 0.02f) return "it isn't a ground";
        Land& s = g.now;
        if (s.cells == 0) s.cells = longest >= 32 * kCell && longest <= 384 * kCell ? int(longest / kCell) + 1 : 160; // In metres, if it makes sense
        s.cells = std::clamp(s.cells, v8::track::kSmallest, v8::track::kLargest);
        const float unit = longest / float(s.cells - 1); // Of the model, in each cell
        s.width = std::clamp(int(std::lround(wide / unit)) + 1, v8::track::kSmallest, v8::track::kLargest);
        s.height = std::clamp(int(std::lround(deep / unit)) + 1, v8::track::kSmallest, v8::track::kLargest);
        const float left = (low.x + top.x) / 2 - unit * float(s.width - 1) / 2, back = (low.z + top.z) / 2 - unit * float(s.height - 1) / 2;
        const size_t all = size_t(s.width) * s.height;
        std::vector<float> heights(all, -1e30f);
        struct Hit { int material = -1; float u = 0, v = 0; };
        std::vector<Hit> hits(all);
        std::vector<float> repeats(g.model.materials.size());
        for (const Face& face : g.model.faces) {
            float x[3], y[3];
            for (int k = 0; k < 3; k++) { x[k] = (face.c[k].p.x - left) / unit; y[k] = (face.c[k].p.z - back) / unit; }
            repeats[face.material] += std::abs((face.c[1].u - face.c[0].u) * (face.c[2].v - face.c[0].v) - (face.c[2].u - face.c[0].u) * (face.c[1].v - face.c[0].v)) / 2;
            const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (!(std::abs(area) > 1e-9f)) continue; // A wall
            const int x0 = std::max(0, int(std::ceil(std::min({ x[0], x[1], x[2] }) - 0.01f))), x1 = std::min(s.width - 1, int(std::floor(std::max({ x[0], x[1], x[2] }) + 0.01f)));
            const int y0 = std::max(0, int(std::ceil(std::min({ y[0], y[1], y[2] }) - 0.01f))), y1 = std::min(s.height - 1, int(std::floor(std::max({ y[0], y[1], y[2] }) + 0.01f)));
            for (int py = y0; py <= y1; py++) for (int px = x0; px <= x1; px++) {
                const float b = ((px - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (py - y[0])) / area, c = ((x[1] - x[0]) * (py - y[0]) - (px - x[0]) * (y[1] - y[0])) / area, a = 1 - b - c;
                if (std::min({ a, b, c }) < -0.02f) continue;
                const float h = face.c[0].p.y * a + face.c[1].p.y * b + face.c[2].p.y * c;
                const size_t at = size_t(py) * s.width + px;
                if (!(h > heights[at])) continue;
                heights[at] = h;
                hits[at] = { face.material, face.c[0].u * a + face.c[1].u * b + face.c[2].u * c, face.c[0].v * a + face.c[1].v * b + face.c[2].v * c };
            }
        }
        // The places without anything are like the nearest one that has something.
        std::deque<size_t> next;
        for (size_t i = 0; i < all; i++) if (heights[i] > -1e29f) next.push_back(i);
        if (next.empty()) return "it isn't a ground";
        while (!next.empty()) {
            const size_t at = next.front();
            next.pop_front();
            const int x = int(at % s.width), y = int(at / s.width);
            for (const auto& [dx, dy] : { std::pair{ 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } }) {
                if (x + dx < 0 || y + dy < 0 || x + dx >= s.width || y + dy >= s.height) continue;
                const size_t other = place_of(s, x + dx, y + dy);
                if (heights[other] > -1e29f) continue;
                heights[other] = heights[at];
                hits[other] = hits[at];
                next.push_back(other);
            }
        }
        s.hills.resize(all);
        for (size_t i = 0; i < all; i++) s.hills[i] = (heights[i] - low.y) / unit * kCell;
        limit();

        // An image that repeats is the texture of a kind of ground. From the others, and from the plain colors, only the colors that there are.
        const size_t materials = g.model.materials.size();
        std::vector<Image> images(materials);
        std::vector<size_t> cells(materials);
        for (const Hit& hit : hits) cells[hit.material]++;
        for (size_t m = 0; m < materials; m++) {
            const auto file = g.images.find(g.model.materials[m].image);
            if (cells[m] > 0 && file != g.images.end()) read_image(file->second, images[m]);
        }
        std::vector<int> order, kind_of(materials, -1);
        for (size_t m = 0; m < materials; m++) if (!images[m].pixels.empty() && repeats[m] >= 4.0f) order.push_back(int(m));
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return cells[a] > cells[b]; });
        if (order.size() > 5) order.resize(5);
        s.kinds.clear();
        for (const int m : order) {
            Kind kind;
            kind.file = "modelo" + std::to_string(s.kinds.size() + 1) + ".png";
            kind.image = images[m];
            g.textures[kind.file] = png(smaller(images[m], kTexture, kTexture), kTexture, kTexture);
            read_image(g.textures[kind.file], kind.image);
            kind.color = own_color(mean(kind.image));
            kind_of[m] = int(s.kinds.size());
            s.kinds.push_back(std::move(kind));
        }
        std::vector<Vec> colors(all);
        std::vector<size_t> loose;
        for (size_t i = 0; i < all; i++) {
            const Hit& hit = hits[i];
            if (kind_of[hit.material] >= 0) continue;
            const Material& m = g.model.materials[hit.material];
            const Image& image = images[hit.material];
            Vec color{ m.color[0] * 255, m.color[1] * 255, m.color[2] * 255 };
            if (!image.pixels.empty()) {
                const float u = hit.u - std::floor(hit.u), v = 1.0f - (hit.v - std::floor(hit.v));
                const int x = int(u * image.width), y = int(v * image.height), r = image.width / (s.cells * 6);
                const auto c = average(image.pixels.data(), image.width, image.height, x - r, y - r, x + r + 1, y + r + 1);
                color = { float(c[0]), float(c[1]), float(c[2]) };
            }
            colors[i] = color;
            loose.push_back(i);
        }
        s.ground.assign(all, 0);
        for (size_t i = 0; i < all; i++) s.ground[i] = uint8_t(std::max(0, kind_of[hits[i].material]));
        if (!loose.empty()) {
            // Groups of colors: each new one starts in the color that is the farthest from the others.
            const auto apart = [](Vec a, Vec b) { return dot(a - b, a - b); };
            std::vector<Vec> groups = { colors[loose[loose.size() / 2]] };
            const size_t most = std::min<size_t>(5, v8::track::kMaxMaterials - s.kinds.size());
            const auto nearest = [&](Vec c) { size_t best = 0; for (size_t k = 1; k < groups.size(); k++) if (apart(c, groups[k]) < apart(c, groups[best])) best = k; return best; };
            const auto settle = [&] {
                for (int turn = 0; turn < 6; turn++) {
                    std::vector<Vec> sum(groups.size());
                    std::vector<int> count(groups.size());
                    for (const size_t i : loose) { const size_t k = nearest(colors[i]); sum[k] = sum[k] + colors[i]; count[k]++; }
                    for (size_t k = 0; k < groups.size(); k++) if (count[k] > 0) groups[k] = sum[k] * (1.0f / count[k]);
                }
            };
            settle();
            while (groups.size() < most) {
                size_t far = loose[0];
                float distance = -1;
                for (const size_t i : loose) if (const float d = apart(colors[i], groups[nearest(colors[i])]); d > distance) { distance = d; far = i; }
                if (distance < 26.0f * 26.0f) break;
                groups.push_back(colors[far]);
                settle();
            }
            // The border between two colors isn't another one.
            std::vector<size_t> sizes(groups.size());
            for (const size_t i : loose) sizes[nearest(colors[i])]++;
            for (size_t k = groups.size(); k-- > 0;) if (groups.size() > 1 && sizes[k] * 250 < all) groups.erase(groups.begin() + k);
            const size_t first = s.kinds.size();
            for (const Vec& c : groups) {
                Kind kind;
                kind.color = own_color(uint32_t(std::clamp(c.x, 0.0f, 255.0f)) << 16 | uint32_t(std::clamp(c.y, 0.0f, 255.0f)) << 8 | uint32_t(std::clamp(c.z, 0.0f, 255.0f)));
                kind.file = "color" + std::to_string(s.kinds.size() + 1) + ".png";
                g.textures[kind.file] = make_texture(kind.color, 4);
                read_image(g.textures[kind.file], kind.image);
                s.kinds.push_back(std::move(kind));
            }
            for (const size_t i : loose) s.ground[i] = uint8_t(first + nearest(colors[i]));
        }
        s.settings.erase("wall");
        s.things.clear();
        s.objects.clear();
        g.kind = 0;
        g.chosen = g.object = -1;
        return {};
    }

    // ---------- Buildings and other objects ----------

    // The ones that the editor brings
    struct Ready { const char *file, *es, *en; int life; };
    constexpr Ready kReady[] = {
        { "rampa.obj", "Rampa", "Ramp", 0 }, { "casa.obj", "Casa", "House", 200 }, { "edificio.obj", "Edificio", "Building", 400 }, { "puente.obj", "Puente", "Bridge", 0 },
        { "arco.obj", "Arco", "Arch", 300 }, { "contenedor.obj", "Contenedor", "Container", 120 }, { "muro.obj", "Muro", "Wall", 80 }, { "valla.obj", "Valla", "Fence", 15 },
        { "arbol.obj", "Árbol", "Tree", 40 }, { "farola.obj", "Farola", "Street lamp", 30 },
    };

    // Writes a model little by little, in metres and with Y going up
    struct Maker {
        std::string points, places, faces, materials;
        int count = 0;
        void part(const char* name) { faces += std::string("o ") + name + "\n"; }
        void use(const std::string& name) { faces += "usemtl " + name + "\n"; }
        void material(const std::string& name, const std::string& image) { materials += "newmtl " + name + "\nKd 1 1 1\nmap_Kd " + image + "\n"; }
        // tile: metres that the image takes
        void face(std::initializer_list<Vec> corners, float tile) {
            const Vec first = *corners.begin(), across = unit(*(corners.begin() + 1) - first), other = *(corners.end() - 1) - first, up = unit(other - across * dot(other, across));
            faces += "f";
            char line[96];
            for (const Vec& p : corners) {
                std::snprintf(line, sizeof(line), "v %.3f %.3f %.3f\n", p.x, p.y, p.z);
                points += line;
                std::snprintf(line, sizeof(line), "vt %.4f %.4f\n", dot(p - first, across) / tile, dot(p - first, up) / tile);
                places += line;
                count++;
                faces += " " + std::to_string(count) + "/" + std::to_string(count);
            }
            faces += "\n";
        }
        void box(Vec a, Vec b, float tile, bool lid = true) {
            face({ { a.x, a.y, b.z }, { b.x, a.y, b.z }, { b.x, b.y, b.z }, { a.x, b.y, b.z } }, tile);
            face({ { b.x, a.y, a.z }, { a.x, a.y, a.z }, { a.x, b.y, a.z }, { b.x, b.y, a.z } }, tile);
            face({ { b.x, a.y, b.z }, { b.x, a.y, a.z }, { b.x, b.y, a.z }, { b.x, b.y, b.z } }, tile);
            face({ { a.x, a.y, a.z }, { a.x, a.y, b.z }, { a.x, b.y, b.z }, { a.x, b.y, a.z } }, tile);
            if (lid) face({ { a.x, b.y, b.z }, { b.x, b.y, b.z }, { b.x, b.y, a.z }, { a.x, b.y, a.z } }, tile);
            if (a.y > 0.0f) face({ { a.x, a.y, a.z }, { b.x, a.y, a.z }, { b.x, a.y, b.z }, { a.x, a.y, b.z } }, tile);
        }
        void slope(float half_width, float from, float to, float height, float tile) { // Goes up from one z to the other
            const float w = from > to ? half_width : -half_width;
            face({ { -w, 0, from }, { w, 0, from }, { w, height, to }, { -w, height, to } }, tile);
            face({ { w, 0, to }, { -w, 0, to }, { -w, height, to }, { w, height, to } }, tile);
            face({ { w, 0, from }, { w, 0, to }, { w, height, to } }, tile);
            face({ { -w, 0, to }, { -w, 0, from }, { -w, height, to } }, tile);
        }
    };

    // The images of those ones. In the last two there are holes.
    enum Look { BRICKS, TILES, WINDOWS, METAL, CONCRETE, WOOD, PLANKS, LEAVES };
    std::string make_look(int look) {
        constexpr int n = 64;
        std::vector<uint8_t> pixels;
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
            const float u = float(x) / n, v = float(y) / n, grain = noise(u, v, 64, 5 + look) - 0.5f, broad = noise(u, v, 6, 17 + look) - 0.5f;
            Vec color;
            bool solid = true;
            float light = 1.0f + grain * 0.12f + broad * 0.12f;
            switch (look) {
                case BRICKS: {
                    const int row = y / 8, column = (x + (row % 2) * 8) / 16 % 4;
                    const bool joint = y % 8 == 7 || (x + (row % 2) * 8) % 16 == 15;
                    color = joint ? Vec{ 158, 150, 140 } : Vec{ 158, 82, 62 } * (0.86f + 0.28f * noise(column / 4.0f + 0.1f, row / 8.0f + 0.1f, 8, 3));
                    break;
                }
                case TILES: {
                    const int row = y / 8;
                    const float dx = float((x + (row % 2) * 4) % 8) - 3.5f, dy = float(y % 8);
                    color = Vec{ 138, 62, 46 } * (dy < 1.0f || std::abs(dx) > 3.0f ? 0.62f : 0.85f + dy * 0.035f);
                    break;
                }
                case WINDOWS: {
                    const int wx = x % 32, wy = y % 32;
                    const bool glass = wx >= 7 && wx < 25 && wy >= 6 && wy < 24, frame = glass && (wx == 7 || wx == 24 || wy == 6 || wy == 23 || wx == 15 || wx == 16);
                    color = frame ? Vec{ 220, 220, 214 } : glass ? Vec{ 58, 84, 108 } * (1.25f - (wy - 6) * 0.02f) : Vec{ 178, 170, 154 };
                    if (wy >= 24 && wy < 26 && wx >= 6 && wx < 26) color = { 206, 202, 192 };
                    break;
                }
                case METAL: color = Vec{ 52, 104, 142 } * (x % 8 < 3 ? 1.12f : x % 8 < 5 ? 0.8f : 0.96f); break;
                case CONCRETE: color = Vec{ 156, 154, 148 } * ((x == 0 || y == 0) ? 0.8f : 1.0f); break;
                case WOOD: color = Vec{ 104, 72, 44 } * (0.85f + 0.3f * noise(u, v * 0.25f, 16, 9)); break;
                case PLANKS:
                    solid = (x % 16 >= 2 && x % 16 < 12 && y >= 4 + std::abs(x % 16 - 7) / 2) || (y >= 18 && y < 25) || (y >= 46 && y < 53);
                    color = Vec{ 206, 200, 186 } * ((y >= 18 && y < 25) || (y >= 46 && y < 53) ? 0.88f : 1.0f);
                    break;
                default: {
                    const float far = std::hypot(u - 0.5f, v - 0.5f) + (noise(u, v, 12, 31) - 0.5f) * 0.3f;
                    solid = far < 0.42f && noise(u, v, 20, 41) > 0.22f;
                    color = Vec{ 62, 112, 46 } * (0.7f + 0.7f * noise(u, v, 16, 51));
                }
            }
            color = color * light;
            for (float value : { color.x, color.y, color.z }) pixels.push_back(uint8_t(std::clamp(value, 0.0f, 255.0f)));
            if (look >= PLANKS) pixels.push_back(solid ? 255 : 0);
        }
        return png(pixels, n, n);
    }

    void make_ready(int number) {
        const std::string file = kReady[number].file, name = file.substr(0, file.rfind('.'));
        if (g.textures.count(file) != 0) return;
        Maker m;
        const auto look = [&](int which) {
            constexpr const char* names[] = { "ladrillo.png", "teja.png", "ventanas.png", "chapa.png", "hormigon.png", "madera.png", "tablas.png", "hojas.png" };
            const std::string image = names[which], own = image.substr(0, image.rfind('.'));
            if (g.textures.count(image) == 0) g.textures[image] = make_look(which);
            m.material(own, image);
            return own;
        };
        switch (number) {
            case 0: m.use(look(CONCRETE)); m.slope(3.5f, 6, -6, 3.5f, 4); break;
            case 1:
                m.part("walls"); m.use(look(BRICKS));
                m.box({ -5, 0, -4 }, { 5, 3.6f, 4 }, 4, false);
                m.face({ { 5, 3.6f, 4 }, { 5, 3.6f, -4 }, { 5, 6.2f, 0 } }, 4);
                m.face({ { -5, 3.6f, -4 }, { -5, 3.6f, 4 }, { -5, 6.2f, 0 } }, 4);
                m.part("roof"); m.use(look(TILES));
                m.face({ { -5.5f, 3.4f, 4.6f }, { 5.5f, 3.4f, 4.6f }, { 5.5f, 6.4f, 0 }, { -5.5f, 6.4f, 0 } }, 4);
                m.face({ { 5.5f, 3.4f, -4.6f }, { -5.5f, 3.4f, -4.6f }, { -5.5f, 6.4f, 0 }, { 5.5f, 6.4f, 0 } }, 4);
                m.part("door"); m.use(look(WOOD));
                m.box({ -0.9f, 0, 4 }, { 0.9f, 2.3f, 4.12f }, 2);
                break;
            case 2:
                m.use(look(WINDOWS)); m.box({ -8, 0, -8 }, { 8, 16, 8 }, 8, false);
                m.use(look(CONCRETE)); m.box({ -8.3f, 16, -8.3f }, { 8.3f, 16.8f, 8.3f }, 4);
                break;
            case 3:
                m.use(look(CONCRETE));
                m.part("up"); m.slope(4, 22, 8, 4.5f, 4);
                m.part("down"); m.slope(4, -22, -8, 4.5f, 4);
                m.part("floor"); m.box({ -4, 3.9f, -8 }, { 4, 4.5f, 8 }, 4);
                break;
            case 4:
                m.use(look(BRICKS));
                m.part("left"); m.box({ -7, 0, -1.5f }, { -5, 6, 1.5f }, 4);
                m.part("right"); m.box({ 5, 0, -1.5f }, { 7, 6, 1.5f }, 4);
                m.part("top"); m.box({ -7, 6, -1.5f }, { 7, 7.5f, 1.5f }, 4);
                break;
            case 5: m.use(look(METAL)); m.box({ -1.25f, 0, -3 }, { 1.25f, 2.6f, 3 }, 2.6f); break;
            case 6: m.use(look(CONCRETE)); m.box({ -4, 0, -0.4f }, { 4, 2.2f, 0.4f }, 2); break;
            case 7: m.use(look(PLANKS)); m.face({ { -4, 0, 0 }, { 4, 0, 0 }, { 4, 1.5f, 0 }, { -4, 1.5f, 0 } }, 1.5f); break;
            case 8:
                m.part("trunk"); m.use(look(WOOD)); m.box({ -0.2f, 0, -0.2f }, { 0.2f, 3.2f, 0.2f }, 1.6f, false);
                m.part("leaves"); m.use(look(LEAVES));
                for (int k = 0; k < 3; k++) {
                    const float a = k * 1.0472f, x = 2.7f * std::cos(a), z = 2.7f * std::sin(a);
                    m.face({ { -x, 1.7f, -z }, { x, 1.7f, z }, { x, 7.1f, z }, { -x, 7.1f, -z } }, 5.4f);
                }
                m.part("col_trunk"); m.box({ -0.3f, 0, -0.3f }, { 0.3f, 4, 0.3f }, 1);
                break;
            default:
                m.use(look(CONCRETE)); m.box({ -0.12f, 0, -0.12f }, { 0.12f, 6, 0.12f }, 1);
                m.box({ -0.08f, 5.85f, -0.08f }, { 1.6f, 6, 0.08f }, 1);
                m.box({ 1.1f, 5.65f, -0.18f }, { 1.7f, 5.85f, 0.18f }, 1);
                m.part("col_post"); m.box({ -0.2f, 0, -0.2f }, { 0.2f, 6, 0.2f }, 1);
        }
        g.textures[file] = "mtllib " + name + ".mtl\n" + m.points + m.places + m.faces;
        g.textures[name + ".mtl"] = m.materials;
    }

    std::string read_building(Building& building) {
        Source source;
        source.files = &g.textures;
        auto model = std::make_shared<v8::track::Model>();
        model->file = building.file;
        model->size = building.size;
        model->life = building.life;
        model->solid = building.solid;
        if (std::string problem = v8::track::read_model(source, *model); !problem.empty()) return problem;
        building.files.clear();
        for (const auto& [name, data] : source.used) building.files.push_back(name);
        Vec sum;
        float all = 0;
        std::vector<Vec> tiles;
        for (const Tile& tile : model->tiles) {
            Vec total;
            int count = 0;
            for (const uint8_t two : tile.pixels) for (const int k : { two >> 4, two & 15 }) if (const int c = tile.colors[k]; c & 1) { total = total + Vec{ float(c >> 11), float(c >> 6 & 31), float(c >> 1 & 31) }; count++; }
            tiles.push_back(total * (255.0f / 31.0f / float(std::max(count, 1))));
        }
        for (const Drawn& face : model->faces) {
            const Vec wide = cross(face.c[1].p - face.c[0].p, face.c[2].p - face.c[0].p);
            const float area = std::sqrt(dot(wide, wide));
            sum = sum + tiles[face.tile] * area;
            all += area;
        }
        building.color = sum * (1.0f / std::max(all, 1e-9f));
        building.ready = std::move(model);
        return {};
    }

    void count_memory() {
        std::vector<v8::track::Model> models;
        for (const Building& building : g.now.buildings) models.push_back(*building.ready);
        g.memory = models.empty() ? 0 : v8::track::write_models(models).size();
    }

    // The models that can be put: the ones of the track, and after them the ones of the editor that it doesn't have
    std::vector<int> others() {
        std::vector<int> left;
        for (int i = 0; i < int(std::size(kReady)); i++) if (std::none_of(g.now.buildings.begin(), g.now.buildings.end(), [&](const Building& b) { return b.file == kReady[i].file; })) left.push_back(i);
        return left;
    }

    std::string name_of(const Building& building) {
        for (const Ready& ready : kReady) if (building.file == ready.file) return label(ready.es, ready.en);
        std::string name = building.file.substr(0, building.file.rfind('.'));
        std::replace(name.begin(), name.end(), '_', ' ');
        if (!name.empty() && name[0] >= 'a' && name[0] <= 'z') name[0] += 'A' - 'a';
        return name;
    }

    // Where each point of an object is on the map: x and y in cells, and the axes of the game for the point
    struct Placed {
        float x, y, cosine, sine, floor;
        explicit Placed(const Object& object) : x(object.x), y(object.y) {
            const float angle = object.turn * 3.14159265f / 180.0f;
            cosine = std::cos(angle);
            sine = std::sin(angle);
            const v8::track::Model& model = *g.now.buildings[object.model].ready;
            floor = high_at(g.now, x, y); // The lowest ground under it
            for (const float a : { model.low.x, model.high.x }) for (const float b : { model.low.z, model.high.z }) floor = std::min(floor, high_at(g.now, x + (a * cosine + b * sine) / kCell, y + (a * sine - b * cosine) / kCell));
            floor += object.up;
        }
        Vec at(Vec p) const { return { x * kCell + p.x * cosine + p.z * sine, p.y - floor, -(y * kCell + p.x * sine - p.z * cosine) }; }
        // The other way around, for a place or for a direction
        Vec back(Vec p, bool place) const {
            const float dx = p.x - (place ? x * kCell : 0.0f), dz = -p.z - (place ? y * kCell : 0.0f);
            return { dx * cosine + dz * sine, p.y + (place ? floor : 0.0f), dx * sine - dz * cosine };
        }
    };

    // ---------- Files ----------

    Track track_of(const Land& s) {
        Track track;
        track.id = g.id;
        track.base = 0;
        for (int i = 0; i < int(std::size(v8::track::kBases)); i++) if (lower(text_of("base")) == v8::track::kBases[i]) track.base = i;
        track.wall = int(number_of("wall", -1));
        if (track.wall >= int(s.kinds.size())) track.wall = -1;
        track.width = s.width;
        track.height = s.height;
        track.edge = float(number_of("edge", 12.0));
        track.hills = s.hills;
        const float low = *std::min_element(s.hills.begin(), s.hills.end());
        for (float& h : track.hills) h -= low;
        track.ground = s.ground;
        for (const Kind& kind : s.kinds) track.grounds.push_back(kind);
        track.things = s.things;
        for (const Building& building : s.buildings) track.models.push_back(*building.ready);
        track.objects = s.objects;
        return track;
    }

    // Each one has another name in the memory, so that an undo brings back the one that there was.
    void keep_picture(const std::string& own, const std::string& data) {
        std::string name;
        for (int i = 1; name.empty(); i++) if (const std::string wanted = own + "*" + std::to_string(i); g.textures.count(wanted) == 0) name = wanted;
        g.textures[name] = data;
        g.now.settings[own] = name;
    }

    void take_track(const Track& track, const Files& files) {
        Land& s = g.now;
        s.width = track.width;
        s.height = track.height;
        s.hills = track.hills;
        s.ground = track.ground;
        s.things = track.things;
        s.kinds.clear();
        const auto grounds = s.settings.find("grounds");
        for (size_t k = 0; k < track.grounds.size(); k++) {
            Kind kind;
            static_cast<Ground&>(kind) = track.grounds[k];
            kind.grip = int(std::lround(kind.grip / 2.55));
            kind.drag = int(std::lround(kind.drag / 2.55));
            if (grounds != s.settings.end() && grounds->is_array() && k < grounds->size()) {
                const std::string name = (*grounds)[k].value("texture", "");
                const std::string file = name.substr(name.find_last_of("/\\") + 1);
                if (const auto it = files.find(file); it != files.end()) { kind.file = file; g.textures[file] = it->second; }
            }
            const uint32_t color = kind.color;
            kind.color = own_color(color);
            s.kinds.push_back(std::move(kind));
        }
        s.buildings.clear();
        for (const v8::track::Model& model : track.models) {
            Building building{ model.file.substr(model.file.find_last_of("/\\") + 1), model.size, model.life, model.solid };
            for (const auto& [name, data] : files) g.textures.emplace(name, data);
            if (read_building(building).empty()) s.buildings.push_back(std::move(building));
        }
        s.objects = track.objects;
        count_memory();
        s.settings["wall"] = track.wall;
        for (const char* key : { "height", "ground", "hills", "smooth", "grounds", "things", "models", "objects" }) s.settings.erase(key);
        for (const std::string own : { "photo", "loading" }) {
            s.settings.erase(own);
            for (const char* kind : { ".jpg", ".png" }) if (const auto it = files.find(own + kind); it != files.end()) keep_picture(own, it->second);
        }
    }

    std::string read_folder(Source& source) {
        std::string text;
        if (source.read("track.json", text)) {
            const json settings = json::parse(text, nullptr, false, true);
            if (settings.is_object()) g.now.settings = settings;
        }
        Track track;
        track.id = g.id;
        if (std::string problem = v8::track::read_track(source, track); !problem.empty()) return problem;
        take_track(track, source.used);
        return {};
    }

    Files make_files() {
        const Land& s = g.now;
        Files files;
        json out = s.settings;
        const auto [low, top] = std::minmax_element(s.hills.begin(), s.hills.end());
        const float from = *low, range = std::max(1.0f, std::ceil(*top - from));
        // Between two greys of 256 there are two more colors that are almost the same, so there are 766 heights.
        std::vector<uint8_t> pixels;
        for (const float h : s.hills) {
            const int v = std::clamp(int(std::lround((h - from) / range * 765.0f)), 0, 765);
            for (int k = 2; k >= 0; k--) pixels.push_back(uint8_t((v + k) / 3));
        }
        files["height.png"] = png(pixels, s.width, s.height);
        pixels.clear();
        for (const uint8_t k : s.ground) for (int shift = 16; shift >= 0; shift -= 8) pixels.push_back(uint8_t(s.kinds[k].color >> shift));
        files["ground.png"] = png(pixels, s.width, s.height);
        out["hills"] = range;
        out["smooth"] = 0;
        out["grounds"] = json::array();
        const auto color = [](uint32_t c) { char text[16]; std::snprintf(text, sizeof(text), "#%06X", c); return std::string(text); };
        for (const Kind& kind : s.kinds) {
            json entry = { { "color", color(kind.color) } };
            if (!kind.file.empty()) { entry["texture"] = kind.file; files[kind.file] = g.textures[kind.file]; }
            if (kind.drag > 0) entry["slow"] = kind.drag;
            if (kind.grip > 0) entry["slippery"] = kind.grip;
            out["grounds"].push_back(std::move(entry));
        }
        const int wall = int(number_of("wall", -1));
        if (wall >= 0 && wall < int(s.kinds.size())) out["wall"] = color(s.kinds[wall].color); else out.erase("wall");
        out["things"] = json::array();
        for (const Thing& thing : s.things) {
            json entry = { { "what", v8::track::kKinds[thing.kind] }, { "x", std::round(thing.x * 10) / 10 }, { "y", std::round(thing.y * 10) / 10 } };
            if (thing.kind <= v8::track::ENEMY) entry["turn"] = std::round(thing.turn);
            out["things"].push_back(std::move(entry));
        }
        if (!s.buildings.empty()) out["models"] = json::array();
        for (const Building& building : s.buildings) {
            json entry = { { "file", building.file }, { "life", building.life } };
            if (building.size != 1.0f) entry["size"] = std::round(building.size * 10000.0) / 10000.0;
            if (!building.solid) entry["solid"] = false;
            out["models"].push_back(std::move(entry));
            for (const std::string& name : building.files) files[name] = g.textures[name];
        }
        if (!s.objects.empty()) out["objects"] = json::array();
        for (const Object& object : s.objects) {
            json entry = { { "model", object.model }, { "x", std::round(object.x * 100.0) / 100.0 }, { "y", std::round(object.y * 100.0) / 100.0 } };
            if (object.turn != 0.0f) entry["turn"] = std::round(object.turn);
            if (object.up != 0.0f) entry["up"] = std::round(object.up * 10.0) / 10.0;
            out["objects"].push_back(std::move(entry));
        }
        for (const std::string own : { "photo", "loading" }) {
            if (s.settings.contains(own)) files[own + ".png"] = g.textures[text_of(own.c_str())];
            out.erase(own);
        }
        files["track.json"] = out.dump(1, ' ', false, json::error_handler_t::replace) + "\n";
        return files;
    }

    void begin(const std::filesystem::path& tracks) {
        const int tool = g.tool;
        const float size = g.size, force = g.force;
        g = {};
        g.tracks = tracks;
        g.tool = tool;
        g.size = size;
        g.force = force;
        g_yaw = 0.0f;
        g_pitch = 52.0f;
        g_zoom = 1.0f;
    }

    void look_at_all() {
        g_x = g.now.width / 2.0f;
        g_y = g.now.height / 2.0f;
    }

    std::string explain_track(const std::string& problem) {
        if (!spanish() || problem.empty()) return problem;
        static const std::pair<const char*, const char*> known[] = {
            { "the image of the heights can't", "Falta height.png, o no se puede leer." },
            { "the image of the heights must", "El dibujo de las alturas tiene que medir de 32 a 384 píxeles por lado." },
            { "track.json has a mistake", "track.json está mal escrito." },
            { "it isn't a ground", "Desde arriba no se ve un terreno. En el modelo, Y tiene que ser hacia arriba." },
            { "unknown base", "La arena de base no existe." },
            { "don't fit in the memory", "Los modelos no caben en la memoria de la consola. Quita alguno." },
            { "the images of its models", "Las imágenes de los modelos ocupan demasiado. Quita algún modelo." },
            { "it's too small", "El modelo es demasiado pequeño." },
            { "it's too big", "El modelo es demasiado grande." },
            { "triangles once the textures", "El modelo tiene demasiados triángulos." },
            { "too many triangles once", "El modelo tiene demasiados triángulos." },
            { "can't be read", "Falta una textura, o no se puede leer." },
        };
        for (const auto& [english, words] : known) if (problem.find(english) != std::string::npos) return words;
        return explain(problem);
    }

    // ---------- Drawing ----------

    struct View {
        Canvas canvas;
        View(uint32_t* pixels, int width, int height) : canvas{ pixels, width, height, std::vector<float>(size_t(width) * height) } {
            const float yaw = g_yaw * 3.14159265f / 180.0f, pitch = g_pitch * 3.14159265f / 180.0f;
            const Vec ahead{ std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch) };
            canvas.axis[2] = ahead;
            canvas.axis[0] = unit(cross({ 0, 1, 0 }, ahead));
            canvas.axis[1] = cross(ahead, canvas.axis[0]);
            canvas.center = at(g_x, g_y);
            canvas.distance = float(std::max(g.now.width, g.now.height)) * kCell * 1.55f / g_zoom;
            canvas.focus = std::min(float(width) * 1.3f, float(height) * 1.75f);
        }
        static Vec at(float x, float y, float over = 0.0f) { return { x * kCell, -(high_at(g.now, x, y) + over), -y * kCell }; }
        float pixels_of_cell() const { return kCell * canvas.focus / canvas.distance; }

        Vec eye() const { return canvas.center - canvas.axis[2] * canvas.distance; }
        Vec ray(float sx, float sy) const { return unit(canvas.axis[2] * canvas.focus + canvas.axis[0] * ((sx - 0.5f) * canvas.width) + canvas.axis[1] * ((sy - 0.5f) * canvas.height)); }

        // Where the ray of a pixel finds the ground. sx, sy: from 0 to 1.
        bool find(float sx, float sy, float& x, float& y) const {
            const Vec from = eye(), way = ray(sx, sy);
            const float reach = canvas.distance * 4.0f + 4000.0f, slow = std::max(0.5f, canvas.distance / 700.0f);
            for (float t = 0.0f; t < reach; t += slow) {
                const Vec p = from + way * t;
                x = p.x / kCell;
                y = -p.z / kCell;
                if (x < 0 || y < 0 || x > g.now.width - 1 || y > g.now.height - 1) continue;
                if (-p.y <= high_at(g.now, x, y)) return true;
            }
            return false;
        }
    };

    Vec color_of(int kind) {
        using namespace v8::track;
        switch (kind) {
            case START: return { 255, 181, 71 };
            case ENEMY: return { 235, 70, 50 };
            case SPECIAL: return { 214, 92, 232 };
            case POWER: case HEALTH: case SHIELD: case JAMMER: case UPGRADE: return { 90, 214, 110 };
            case ANY: return { 236, 236, 236 };
            default: return { 90, 170, 255 };
        }
    }

    void draw_thing(Canvas& canvas, const Thing& thing, float size, bool chosen, bool automatic) {
        const Vec light = unit({ -0.45f, -1.0f, 0.35f });
        Vec color = color_of(thing.kind);
        if (automatic) color = color * 0.45f + Vec{ 60, 66, 74 } * 0.55f;
        if (chosen) color = { 255, 255, 255 };
        const Vec foot = View::at(thing.x, thing.y);
        if (thing.kind <= v8::track::ENEMY) {
            // An arrow that says where the car looks
            const float a = thing.turn * 3.14159265f / 180.0f, over = size * 0.6f;
            const Vec ahead{ std::sin(a) * size * 2.2f, 0, std::cos(a) * size * 2.2f }, side{ std::cos(a) * size * 1.2f, 0, -std::sin(a) * size * 1.2f }, up{ 0, -over, 0 };
            const Vec tip = foot + ahead + up, left = foot - ahead * 0.6f - side + up, right = foot - ahead * 0.6f + side + up, top = foot - ahead * 0.3f + up * 2.6f;
            canvas.flat(tip, left, top, color, light);
            canvas.flat(tip, right, top, color * 0.8f, light);
            canvas.flat(left, right, top, color * 0.6f, light);
        } else {
            draw_box(canvas, foot - Vec{ 0, size * 1.4f, 0 }, Vec{ size, size, size } * (chosen ? 1.25f : 1.0f), color, light);
            draw_box(canvas, foot - Vec{ 0, size * 0.2f, 0 }, { size * 0.15f, size * 0.4f, size * 0.15f }, color * 0.6f, light);
        }
    }

    void draw_object(Canvas& canvas, const Object& object, bool chosen) {
        const Vec light = unit({ -0.45f, -1.0f, 0.35f });
        const Building& building = g.now.buildings[object.model];
        const v8::track::Model& model = *building.ready;
        const Placed placed(object);
        const Vec size = model.high - model.low;
        Canvas::Seen seen;
        if (!canvas.project(placed.at({ 0, -size.y / 2, 0 }), seen)) return;
        const float reach = std::sqrt(dot(size, size)) * canvas.focus * seen.w;
        if (seen.x < -reach || seen.y < -reach || seen.x > canvas.width + reach || seen.y > canvas.height + reach) return;
        if (reach < 26.0f && !chosen) {
            Vec p[8];
            for (int i = 0; i < 8; i++) p[i] = placed.at({ i & 1 ? model.high.x : model.low.x, i & 2 ? model.high.y : model.low.y, i & 4 ? model.high.z : model.low.z });
            for (const auto& f : { std::array{ 0, 1, 5, 4 }, { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } }) {
                canvas.flat(p[f[0]], p[f[1]], p[f[2]], building.color, light);
                canvas.flat(p[f[0]], p[f[2]], p[f[3]], building.color, light);
            }
            return;
        }
        for (const Drawn& face : model.faces) {
            const Vec p[3] = { placed.at(face.c[0].p), placed.at(face.c[1].p), placed.at(face.c[2].p) };
            const float shade = 0.5f + 0.5f * std::abs(dot(unit(cross(p[1] - p[0], p[2] - p[0])), light));
            const Tile& tile = model.tiles[face.tile];
            Canvas::Seen corner[3];
            bool good = true;
            for (int k = 0; k < 3; k++) good = canvas.project(p[k], corner[k]) && good;
            if (good) canvas.holes(corner, [&](float a, float b, float c, uint32_t& pixel) {
                const int x = std::clamp(int(face.c[0].u * a + face.c[1].u * b + face.c[2].u * c), 0, kTile - 1), y = std::clamp(int(face.c[0].v * a + face.c[1].v * b + face.c[2].v * c), 0, kTile - 1);
                const uint8_t two = tile.pixels[(y * kTile + x) / 2];
                const int color = tile.colors[x & 1 ? two & 15 : two >> 4];
                if ((color & 1) == 0) return false;
                Vec made = Vec{ float(color >> 11), float(color >> 6 & 31), float(color >> 1 & 31) } * (255.0f / 31.0f * shade);
                if (chosen) made = made * 0.6f + Vec{ 255, 181, 71 } * 0.4f;
                pixel = Canvas::paint(made);
                return true;
            });
        }
    }

    // What the game shows, with the brush over it. Without a section, only the ground.
    // How the loading screen of the track will be, in a corner of the view
    void draw_loading(uint32_t* pixels, int width, int height) {
        if (g.loading.pixels.empty()) {
            Track track = track_of(g.now);
            if (Image image; g.now.settings.contains("loading") && read_image(g.textures[text_of("loading")], image)) track.loading = v8::track::fit_picture(image, v8::track::kLoadingWidth, v8::track::kLoadingHeight);
            g.loading = v8::track::loading_picture(track);
        }
        const Image& image = g.loading;
        const int wide = std::min(std::max(160, width * 2 / 5), width - 16), tall = wide * image.height / image.width, margin = std::max(4, width / 60), left = width - wide - margin, top = height - tall - margin;
        if (top < margin || left < 0) return;
        for (int y = -2; y < tall + 2; y++) for (int x = -2; x < wide + 2; x++) {
            uint32_t& pixel = pixels[size_t(top + y) * width + left + x];
            if (x < 0 || y < 0 || x >= wide || y >= tall) { pixel = Canvas::paint({ 255, 181, 71 }); continue; }
            const auto c = average(image.pixels.data(), image.width, image.height, x * image.width / wide, y * image.height / tall, (x + 1) * image.width / wide, (y + 1) * image.height / tall);
            pixel = Canvas::paint({ float(c[0]), float(c[1]), float(c[2]) });
        }
    }

    void draw_track(uint32_t* pixels, int width, int height, int section) {
        for (int y = 0; y < height; y++) {
            const float t = float(y) / float(height);
            std::fill_n(pixels + size_t(y) * width, width, Canvas::paint(section < 0 ? Vec{ 96, 132, 178 } * (1 - t) + Vec{ 226, 214, 190 } * t : Vec{ 24 + 16 * t, 28 + 18 * t, 33 + 20 * t }));
        }
        if (!g.open) return;
        const Land& s = g.now;
        View view(pixels, width, height);
        Canvas& canvas = view.canvas;
        const float cell = view.pixels_of_cell();
        const int step = std::clamp(int(std::ceil(1.8f / cell)), 1, 6);
        const int columns = (s.width - 2) / step + 2, lines = (s.height - 2) / step + 2;
        const auto across = [&](int i) { return std::min(i * step, s.width - 1); };
        const auto down = [&](int i) { return std::min(i * step, s.height - 1); };
        struct Point { Canvas::Seen seen; float light; bool good; };
        std::vector<Point> points(size_t(columns) * lines);
        for (int j = 0; j < lines; j++) for (int i = 0; i < columns; i++) {
            const int x = across(i), y = down(j);
            Point& p = points[size_t(j) * columns + i];
            p.good = canvas.project({ x * kCell, -high(s, x, y), -y * kCell }, p.seen);
            const float slope = high(s, x + 1, y) - high(s, x - 1, y) + high(s, x, y + 1) - high(s, x, y - 1);
            p.light = std::clamp(0.95f + slope * 0.07f, 0.4f, 1.4f);
        }
        std::vector<Vec> colors;
        for (const Kind& kind : s.kinds) { const uint32_t c = kind.image.pixels.empty() ? kind.color : mean(kind.image); colors.push_back({ float(c >> 16), float(c >> 8 & 255), float(c & 255) }); }
        const bool detail = cell > 7.0f;
        const bool brush = g.pointed && (section == HILLS || section == GROUNDS);
        const float ring = std::max(0.05f, 2.0f / (cell * g.size));
        for (int j = 0; j + 1 < lines; j++) for (int i = 0; i + 1 < columns; i++) {
            const size_t first = size_t(j) * columns + i;
            const size_t corner[4] = { first, first + 1, first + columns, first + columns + 1 };
            const float x[4] = { float(across(i)), float(across(i + 1)), float(across(i)), float(across(i + 1)) }, y[4] = { float(down(j)), float(down(j)), float(down(j + 1)), float(down(j + 1)) };
            // The other cars don't go through the red ones.
            const bool red = section == HILLS && steep(s, across(i), down(j));
            for (const auto& t : { std::array{ 0, 1, 2 }, { 1, 3, 2 } }) {
                const Point &a = points[corner[t[0]]], &b = points[corner[t[1]]], &c = points[corner[t[2]]];
                if (!a.good || !b.good || !c.good) continue;
                const int kinds[3] = { s.ground[place_of(s, int(x[t[0]]), int(y[t[0]]))], s.ground[place_of(s, int(x[t[1]]), int(y[t[1]]))], s.ground[place_of(s, int(x[t[2]]), int(y[t[2]]))] };
                canvas.raster({ a.seen, b.seen, c.seen }, true, [&](float ka, float kb, float kc) {
                    const int kind = ka >= kb && ka >= kc ? kinds[0] : kb >= kc ? kinds[1] : kinds[2];
                    const float px = x[t[0]] * ka + x[t[1]] * kb + x[t[2]] * kc, py = y[t[0]] * ka + y[t[1]] * kb + y[t[2]] * kc;
                    Vec color = colors[kind];
                    if (const Image& image = s.kinds[kind].image; detail && !image.pixels.empty()) {
                        const uint8_t* texel = &image.pixels[(size_t(int(py * 0.5f * image.height) % image.height) * image.width + size_t(int(px * 0.5f * image.width) % image.width)) * 3];
                        color = { float(texel[0]), float(texel[1]), float(texel[2]) };
                    }
                    // The squares of 32 metres give an idea of the size.
                    const float square = section >= 0 && ((int(px) >> 3) + (int(py) >> 3)) % 2 != 0 ? 0.94f : 1.0f;
                    color = color * ((a.light * ka + b.light * kb + c.light * kc) * square);
                    if (red) color = color * 0.55f + Vec{ 210, 50, 40 } * 0.45f;
                    if (brush) {
                        const float far = std::hypot(px - g.at_x, py - g.at_y) / g.size;
                        if (std::abs(far - 1.0f) < ring) color = { 255, 181, 71 };
                        else if (far < 1.0f) color = color * 0.85f + Vec{ 255, 230, 190 } * 0.15f;
                    }
                    return Canvas::paint(color);
                });
            }
        }
        for (size_t i = 0; i < s.objects.size(); i++) draw_object(canvas, s.objects[i], section == BUILDINGS && int(i) == g.object);
        if (section < 0) return;
        // The north
        const float size = float(std::max(s.width, s.height)) * kCell * 0.022f, middle = s.width * kCell / 2, border = kCell * 2 + size;
        const float over = high_at(s, s.width / 2.0f, 0);
        canvas.flat({ middle, -over, border + size }, { middle - size * 0.7f, -over, border - size }, { middle + size * 0.7f, -over, border - size }, { 255, 181, 71 }, { 0, 1, 0 });
        if (section == DATA) draw_loading(pixels, width, height);
        if (section != THINGS) return;
        if (!g.fresh && !g.stroke) { g.automatic = v8::track::filled(track_of(s)); g.fresh = true; }
        const float box = std::clamp(5.0f * canvas.distance / canvas.focus, 1.2f, 14.0f);
        for (size_t i = g.now.things.size(); i < g.automatic.size() && g.fresh; i++) draw_thing(canvas, g.automatic[i], box * 0.8f, false, true);
        for (size_t i = 0; i < s.things.size(); i++) draw_thing(canvas, s.things[i], box, int(i) == g.chosen, false);
    }

    // ---------- Brushes ----------

    void dab(float x, float y, int section) {
        Land& s = g.now;
        const int r = int(std::ceil(g.size)), cx = int(std::lround(x)), cy = int(std::lround(y));
        const std::vector<float> old = section == HILLS && g.tool == SMOOTH ? s.hills : std::vector<float>();
        for (int b = cy - r; b <= cy + r; b++) for (int a = cx - r; a <= cx + r; a++) {
            if (a < 0 || b < 0 || a >= s.width || b >= s.height) continue;
            const float far = std::hypot(a - x, b - y) / g.size;
            if (far > 1.0f) continue;
            const size_t at = size_t(b) * s.width + a;
            if (section == GROUNDS) { s.ground[at] = uint8_t(g.kind); continue; }
            const float part = (1 - far * far) * (1 - far * far) * g.force;
            float& h = s.hills[at];
            if (g.tool == UP) h += part * 1.6f;
            else if (g.tool == DOWN) h -= part * 1.6f;
            else if (g.tool == LEVEL) h += (g.level - h) * std::min(1.0f, part * 1.2f + (far < 0.75f ? g.force * 0.3f : 0.0f));
            else {
                float sum = 0;
                for (int k = -1; k <= 1; k++) for (int i = -1; i <= 1; i++) sum += old[place_of(s, a + i, b + k)];
                h += (sum / 9.0f - h) * std::min(1.0f, part * 2.0f);
            }
        }
    }

    int thing_at(const View& view, float x, float y) {
        int best = -1;
        float nearest = 18.0f; // Pixels
        for (size_t i = 0; i < g.now.things.size(); i++) {
            Canvas::Seen seen;
            if (!view.canvas.project(View::at(g.now.things[i].x, g.now.things[i].y, 1.0f), seen)) continue;
            const float far = std::hypot(seen.x - x * view.canvas.width, seen.y - y * view.canvas.height);
            if (far < nearest) { nearest = far; best = int(i); }
        }
        return best;
    }

    // The first object that the ray of a pixel finds, by the box that has all of it
    int object_at(const View& view, float x, float y) {
        int best = -1;
        float nearest = 1e30f;
        for (size_t i = 0; i < g.now.objects.size(); i++) {
            const v8::track::Model& model = *g.now.buildings[g.now.objects[i].model].ready;
            const Placed placed(g.now.objects[i]);
            const Vec from = placed.back(view.eye(), true), way = placed.back(view.ray(x, y), false);
            // Something thin is easier to find if its box is a bit wider.
            const float more = 6.0f * view.canvas.distance / view.canvas.focus;
            float first = 0.0f, last = 1e30f;
            const float start[3] = { from.x, from.y, from.z }, step[3] = { way.x, way.y, way.z }, low[3] = { model.low.x - more, model.low.y - more, model.low.z - more }, high[3] = { model.high.x + more, model.high.y, model.high.z + more };
            for (int k = 0; k < 3; k++) {
                if (std::abs(step[k]) < 1e-9f) { if (start[k] < low[k] || start[k] > high[k]) last = -1.0f; continue; }
                const float a = (low[k] - start[k]) / step[k], b = (high[k] - start[k]) / step[k];
                first = std::max(first, std::min(a, b));
                last = std::min(last, std::max(a, b));
            }
            if (first <= last && first < nearest) { nearest = first; best = int(i); }
        }
        return best;
    }

    // ---------- Texts ----------

    std::string kind_name(int kind) {
        using namespace v8::track;
        switch (kind) {
            case START: return label("Salida de un jugador", "Start of a player");
            case ENEMY: return label("Entrada de un rival", "Where an enemy enters");
            case ANY: return label("Cualquier cosa", "Anything");
            case WEAPON: return label("Un arma cualquiera", "Any weapon");
            case POWER: return label("Una ayuda cualquiera", "Any power-up");
            case CANNON: return label("Cañón", "Cannon");
            case ROCKET: return label("Cohetes", "Rockets");
            case MISSILE: return label("Misiles", "Missiles");
            case MORTAR: return label("Mortero", "Mortar");
            case MINES: return label("Minas", "Mines");
            case SPECIAL: return label("Arma especial", "Special weapon");
            case HEALTH: return label("Salud", "Health");
            case SHIELD: return label("Escudo", "Shield");
            case JAMMER: return label("Inhibidor", "Jammer");
            default: return label("Mejora", "Upgrade");
        }
    }

    constexpr const char* kPlaces[] = { "Aircraft Graveyard", "Canyonlands", "Casino City", "Super Dreamland", "Hoover Dam", "Oil Fields", "Sand Factory", "Secret Base", "Ski Resort", "Valley Farms", "Ghost Town" };
    static_assert(std::size(kPlaces) == std::size(v8::track::kBases));
    int base_of() {
        const std::string base = lower(text_of("base"));
        for (int i = 0; i < int(std::size(v8::track::kBases)); i++) if (base == v8::track::kBases[i]) return i;
        return 0;
    }

    std::string title_now() { return text_of("name").empty() ? g.id : text_of("name"); }

    std::string note_now(int section) {
        if (!g.open) return {};
        const Land& s = g.now;
        std::string text = std::to_string(int((s.width - 1) * kCell)) + " × " + std::to_string(int((s.height - 1) * kCell)) + " m";
        const auto [low, top] = std::minmax_element(s.hills.begin(), s.hills.end());
        text += label("  ·  ", "  ·  ") + std::to_string(int(std::lround(*top - *low))) + label(" m de altura", " m high");
        if (section == HILLS) text += label("  ·  Rojo: los rivales no pasan", "  ·  Red: enemies don't go there");
        if (section == THINGS) text += label("  ·  Apagado: lo pone el juego", "  ·  Dim: the game puts it");
        if (section == BUILDINGS && !s.buildings.empty()) {
            const size_t room = (v8::track::kMemory - v8::track::memory_of(s.width, s.height)) / 1024, used = (g.memory + 1023) / 1024;
            text = std::to_string(s.objects.size()) + (s.objects.size() == 1 ? label(" objeto  ·  ", " object  ·  ") : label(" objetos  ·  ", " objects  ·  ")) + std::to_string(used) + label(" de ", " of ") + std::to_string(room) + " KB";
            if (used > room) text += label("  ·  No cabe: quita algún modelo", "  ·  It doesn't fit: remove a model");
        }
        return text;
    }

    std::vector<Row> rows_now(int section) {
        using namespace v8::editor;
        std::vector<Row> list;
        const auto add = [&](int id, int can, std::string name, std::string value = {}, float at = 0.0f) { list.push_back({ id, v8::editor::Section(section), can, std::move(name), std::move(value), at }); };
        if (!g.open) return list;
        const Land& s = g.now;
        const auto brush = [&] {
            char text[48];
            std::snprintf(text, sizeof(text), "%d m", int(g.size * 2 * kCell));
            add(SIZE, SLIDE, label("Tamaño del pincel", "Size of the brush") + "  ·  " + text, {}, (g.size - 1.5f) / 38.5f);
        };
        switch (section) {
            case HILLS: {
                const std::string names[TOOLS] = { label("Subir", "Raise"), label("Bajar", "Lower"), label("Alisar", "Smooth"), label("Aplanar", "Level") };
                const std::string about[TOOLS] = { {}, {}, {}, label("A la altura de donde empiezas", "To the height where you start") };
                for (int i = 0; i < TOOLS; i++) add(TOOL + i, PRESS, (g.tool == i ? "● " : "") + names[i], about[i]);
                brush();
                add(FORCE, SLIDE, label("Fuerza", "Strength") + "  ·  " + std::to_string(int(std::lround(g.force * 100))) + " %", {}, g.force);
                break;
            }
            case GROUNDS: {
                const Kind& kind = s.kinds[g.kind];
                add(WHICH, STEP, label("Pintar con: ", "Paint with: ") + name_of(kind), std::to_string(g.kind + 1) + label(" de ", " of ") + std::to_string(s.kinds.size()));
                add(TEXTURE, STEP | OPEN, label("Textura", "Texture"), name_of(kind));
                brush();
                add(SLOW, STEP, label("Frena", "Slows down"), std::to_string(kind.drag) + " %");
                add(SLIPPERY, STEP, label("Resbala", "Slippery"), std::to_string(kind.grip) + " %");
                if (s.kinds.size() < v8::track::kMaxMaterials) add(ADD, PRESS, label("Añadir un tipo de suelo", "Add a kind of ground"));
                if (s.kinds.size() > 1) add(REMOVE, PRESS, label("Quitar este tipo de suelo", "Remove this kind of ground"));
                add(FILL, PRESS, label("Llenar toda la pista con este", "Fill the whole track with this one"));
                add(STEEP, PRESS, label("Ponerlo en las cuestas", "Put it on the slopes"));
                break;
            }
            case THINGS: {
                using namespace v8::track;
                int count[3] = {};
                for (const Thing& thing : s.things) count[std::min(thing.kind, 2)]++;
                add(KIND, STEP, label("Poner: ", "Put: ") + kind_name(g.thing), label("Toca el suelo. Arrastra algo para moverlo", "Tap the ground. Drag something to move it"));
                if (g.chosen >= 0 && g.chosen < int(s.things.size())) {
                    const Thing& thing = s.things[g.chosen];
                    if (thing.kind <= ENEMY) add(TURN, STEP, label("Girarlo", "Turn it"), std::to_string(int(std::lround(thing.turn))) + "°");
                    add(DELETE_ONE, PRESS, label("Quitar: ", "Remove: ") + kind_name(thing.kind));
                }
                add(DELETE_ALL, PRESS, label("Quitar todo", "Remove everything"), std::to_string(count[0]) + label(" salidas · ", " starts · ") + std::to_string(count[1]) + label(" rivales · ", " enemies · ") + std::to_string(count[2]) + label(" cosas", " things"));
                break;
            }
            case BUILDINGS: {
                const int own = int(s.buildings.size());
                const std::vector<int> more = others();
                const bool chosen = g.object >= 0 && g.object < int(s.objects.size());
                const int which = std::clamp(chosen ? s.objects[g.object].model : g.building, 0, own + int(more.size()) - 1);
                const auto number = [](float value) { char text[24]; std::snprintf(text, sizeof(text), value < 9.95f ? "%.1f" : "%.0f", value); return std::string(text); };
                add(OBJECT, STEP, (chosen ? label("Elegido: ", "Chosen: ") : label("Poner: ", "Put: ")) + (which < own ? name_of(s.buildings[which]) : label(kReady[more[which - own]].es, kReady[more[which - own]].en)), label("Toca el suelo. Arrastra algo para moverlo", "Tap the ground. Drag something to move it"));
                if (chosen) {
                    const Object& object = s.objects[g.object];
                    add(OBJECT_TURN, STEP, label("Girarlo", "Turn it"), std::to_string(int(std::lround(object.turn))) + "°");
                    add(OBJECT_UP, STEP, label("Subirlo o hundirlo", "Raise it or sink it"), number(object.up) + " m");
                    add(OBJECT_DELETE, PRESS, label("Quitar este", "Remove this one"));
                }
                add(OBJECT_NEW, OPEN, label("Añadir un modelo", "Add a model"), "GLB, FBX, OBJ, ZIP");
                if (which < own) {
                    const Building& building = s.buildings[which];
                    const Vec size = building.ready->high - building.ready->low;
                    add(OBJECT_SIZE, STEP, label("Tamaño", "Size"), number(size.x) + " × " + number(size.z) + " × " + number(size.y) + label(" m de alto", " m high"));
                    add(OBJECT_LIFE, STEP, label("Resistencia", "Strength"), building.life > 0 ? std::to_string(building.life) : label("No se rompe", "It doesn't break"));
                    add(OBJECT_SOLID, PRESS, label("Los coches chocan con él", "Cars crash into it"), building.solid ? label("Sí", "Yes") : "No");
                    const auto copies = std::count_if(s.objects.begin(), s.objects.end(), [&](const Object& o) { return o.model == which; });
                    add(OBJECT_CLEAR, PRESS, label("Quitar todos: ", "Remove all of them: ") + name_of(building), std::to_string(copies) + label(" en la pista", " in the track"));
                }
                break;
            }
            case SHAPE: {
                const auto metres = [&](int cells) { return std::to_string(cells) + label(" celdas · ", " cells · ") + std::to_string(int((cells - 1) * kCell)) + " m"; };
                if (!g.model.faces.empty()) add(MODEL, STEP, label("Tamaño del modelo", "Size of the model"), metres(s.cells) + label(" · Borra lo pintado", " · Loses what is painted"));
                add(WIDTH, STEP, label("Ancho", "Width"), metres(s.width));
                add(HEIGHT, STEP, label("Largo", "Length"), metres(s.height));
                add(TALLER, STEP, label("Todo más alto o más bajo", "Everything higher or lower"));
                add(ROTATE, PRESS, label("Girar 90°", "Turn 90°"));
                add(RANDOM, PRESS, label("Colinas al azar", "Random hills"));
                add(FLAT, PRESS, label("Dejarlo todo plano", "Make it all flat"));
                break;
            }
            default: {
                const auto amount = [&](const char* key) { const int n = int(number_of(key, 0)); return n > 0 ? std::to_string(n) : label("Según el tamaño", "By its size"); };
                add(NAME, TYPE, label("Nombre", "Name"), title_now());
                add(PLACE, TYPE, label("Lugar", "Place"), text_of("place").empty() ? "—" : text_of("place"));
                add(BASE, STEP, label("Cielo y música de", "Sky and music from"), kPlaces[base_of()]);
                const int wall = int(number_of("wall", -1));
                add(EDGE, STEP, label("Altura del muro", "Height of the wall"), std::to_string(int(number_of("edge", 12))) + " m");
                add(WALL, STEP, label("Suelo del muro", "Ground of the wall"), wall >= 0 && wall < int(s.kinds.size()) ? name_of(s.kinds[wall]) : label("El que tenga al lado", "The one next to it"));
                add(WEAPONS, STEP, label("Armas a la vez", "Weapons at the same time"), amount("weapons"));
                add(POWERS, STEP, label("Ayudas a la vez", "Power-ups at the same time"), amount("powers"));
                const auto picture = [&](const char* key) { return s.settings.contains(key) ? label("Propia. Toca para quitarla", "Its own. Tap to remove it") : label("Automática. Toca para usar esta vista", "Automatic. Tap to use this view"); };
                add(PHOTO, PRESS | OPEN, label("Foto del menú", "Photo of the menu"), picture("photo"));
                add(LOADING, PRESS | OPEN, label("Pantalla de carga", "Loading screen"), picture("loading"));
            }
        }
        return list;
    }
}

namespace v8::track_editor {
    using Lock = std::lock_guard<std::mutex>;

    int sections() { return SECTIONS; }

    std::string section_name(int section) {
        switch (section) {
            case HILLS: return label("Terreno", "Terrain");
            case GROUNDS: return label("Suelo", "Ground");
            case THINGS: return label("Cosas", "Things");
            case BUILDINGS: return label("Edificios", "Buildings");
            case SHAPE: return label("Forma", "Shape");
            default: return label("Datos", "Details");
        }
    }

    std::vector<Entry> list(const std::filesystem::path& tracks) {
        std::vector<Entry> entries;
        std::error_code error;
        for (std::filesystem::directory_iterator it(tracks, error), end; !error && it != end; it.increment(error)) {
            std::error_code other;
            const auto name = it->path().filename().u8string(); // char8_t in C++20
            Entry entry{ std::string(name.begin(), name.end()) };
            if (!it->is_directory(other) || !plain_name(entry.id)) continue;
            std::string text;
            if (read_whole(it->path() / "track.json", kMaxFile, text)) {
                const json settings = json::parse(text, nullptr, false, true);
                if (settings.is_object() && settings.contains("name") && settings["name"].is_string()) entry.name = settings["name"].get<std::string>().substr(0, 24);
            }
            if (entry.name.empty()) entry.name = entry.id;
            entries.push_back(std::move(entry));
        }
        std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return lower(a.name) < lower(b.name); });
        return entries;
    }

    std::string open(const std::filesystem::path& tracks, const std::string& id) {
        const Lock lock(g_mutex);
        begin(tracks);
        if (!plain_name(id)) return label("El nombre de la carpeta no es válido.", "The name of the folder isn't valid.");
        g.id = id;
        std::string problem;
        Source source;
        source.folder = path_of(tracks, id);
        try {
            problem = read_folder(source);
        } catch (const std::exception& e) {
            problem = e.what();
        }
        g.open = problem.empty();
        for (const auto& [name, content] : source.used) g.written.push_back(name);
        if (g.open) look_at_all();
        return explain_track(problem);
    }

    std::string create(const std::filesystem::path& tracks) {
        const Lock lock(g_mutex);
        begin(tracks);
        Land& s = g.now;
        s.width = s.height = 128;
        s.hills.assign(size_t(s.width) * s.height, 0.0f);
        s.ground.assign(size_t(s.width) * s.height, 0);
        usual_kinds();
        s.settings["name"] = label("Mi pista", "My track");
        s.settings["base"] = v8::track::kBases[0];
        look_at_all();
        g.open = g.changed = true;
        return {};
    }

    std::string import(const std::filesystem::path& tracks, const std::string& name, const std::string& data, const Finder& find) {
        const Lock lock(g_mutex);
        begin(tracks);
        std::string problem;
        try {
            Files files;
            std::string first = name;
            if (data.compare(0, 4, "PK\3\4") == 0) problem = open_zip(data, files);
            Image image;
            if (problem.empty() && files.count("height.png") != 0) {
                Source source;
                source.files = &files;
                problem = read_folder(source);
            } else if (problem.empty() && files.empty() && read_image(data, image)) {
                // The heights, in greys
                const float part = std::max(1.0f, float(std::max(image.width, image.height)) / v8::track::kLargest);
                Land& s = g.now;
                s.width = std::max(v8::track::kSmallest, int(image.width / part));
                s.height = std::max(v8::track::kSmallest, int(image.height / part));
                const std::vector<uint8_t> pixels = smaller(image, s.width, s.height);
                std::vector<float> rough(size_t(s.width) * s.height);
                for (size_t i = 0; i < rough.size(); i++) rough[i] = float(pixels[i * 3] + pixels[i * 3 + 1] + pixels[i * 3 + 2]) * 40.0f / 765.0f;
                s.hills = rough;
                // An image with 256 levels leaves steps in the gentle slopes.
                for (int y = 0; y < s.height; y++) for (int x = 0; x < s.width; x++) {
                    float sum = 0;
                    for (int b = -1; b <= 1; b++) for (int a = -1; a <= 1; a++) sum += rough[place_of(s, x + a, y + b)];
                    s.hills[size_t(y) * s.width + x] = sum / 9.0f;
                }
                s.ground.assign(rough.size(), 0);
                usual_kinds();
                for (int y = 0; y < s.height; y++) for (int x = 0; x < s.width; x++) if (steep(s, x, y)) s.ground[size_t(y) * s.width + x] = 3;
            } else if (problem.empty()) {
                if (!files.empty() && (first = main_file(files)).empty()) problem = "the .zip has nothing that can be read";
                const std::string end = lower(first.substr(std::min(first.size(), first.rfind('.'))));
                if (problem.empty() && (end == ".png" || end == ".jpg" || end == ".jpeg")) return label("No se puede leer la imagen.", "The image can't be read.");
                if (problem.empty()) problem = import_model(first, files.empty() ? data : files[first], files.empty() ? Reader(find) : finder(files), g.model, g.images);
                if (problem.empty()) problem = take_model();
            }
            if (problem.empty()) {
                if (text_of("name").empty()) {
                    std::string title = plain_text(name.substr(0, name.rfind('.')));
                    std::replace(title.begin(), title.end(), '_', ' ');
                    g.now.settings["name"] = title.empty() ? label("Mi pista", "My track") : title;
                }
                if (text_of("base").empty()) g.now.settings["base"] = v8::track::kBases[0];
                look_at_all();
            }
        } catch (const std::exception& e) {
            problem = e.what();
        }
        g.open = problem.empty();
        g.changed = g.open;
        return explain_track(problem);
    }

    std::string save() {
        const Lock lock(g_mutex);
        if (!g.open) return {};
        const Files files = make_files();
        // As the game will read it
        Source source;
        source.files = &files;
        Track track;
        track.id = "track";
        if (const std::string problem = v8::track::read_track(source, track); !problem.empty()) return explain_track(problem);
        size_t size = 0;
        for (const auto& [name, data] : files) size += data.size();
        if (size > kMaxPackage - 65536) return label("La pista ocupa demasiado para compartirla.", "The track is too big to be shared.");
        if (g.id.empty()) g.id = new_folder(g.tracks, text_of("name"), "pista");
        const std::filesystem::path folder = path_of(g.tracks, g.id);
        if (const std::string problem = write_files(folder, files); !problem.empty()) return problem;
        // Only what the track had and doesn't use now
        std::error_code error;
        for (const std::string& name : g.written) if (files.count(name) == 0) std::filesystem::remove(path_of(folder, name), error);
        g.written.clear();
        for (const auto& [name, data] : files) g.written.push_back(name);
        g.changed = false;
        return {};
    }

    std::string remove(const std::filesystem::path& tracks, const std::string& id) {
        const Lock lock(g_mutex);
        std::error_code error;
        if (plain_name(id)) std::filesystem::remove_all(path_of(tracks, id), error);
        if (error) return label("No se pudo borrar.", "It couldn't be deleted.");
        g = {};
        return {};
    }

    void close() { const Lock lock(g_mutex); g = {}; }
    bool changed() { const Lock lock(g_mutex); return g.changed; }
    std::string title() { const Lock lock(g_mutex); return title_now(); }
    static int g_section = HILLS;     // The one that is on the screen
    std::string note() { const Lock lock(g_mutex); return note_now(g_section); }
    std::vector<Row> rows(int section) { const Lock lock(g_mutex); g_section = section; return rows_now(section); }

    std::string press(int row) {
        const Lock lock(g_mutex);
        if (!g.open) return {};
        Land& s = g.now;
        if (row >= TOOL && row < TOOL + TOOLS) { g.tool = row - TOOL; return {}; }
        if (row == UNDO) {
            if (g.before.empty()) return {};
            const bool other = g.now.width != g.before.back().width || g.now.height != g.before.back().height;
            g.now = std::move(g.before.back());
            g.before.pop_back();
            if (other) look_at_all();
            g.kind = std::min(g.kind, int(g.now.kinds.size()) - 1);
            g.chosen = g.object = -1;
            count_memory();
            g_x = std::clamp(g_x, 0.0f, float(g.now.width - 1));
            g_y = std::clamp(g_y, 0.0f, float(g.now.height - 1));
            return touch();
        }
        if (row == ADD) {
            if (s.kinds.size() >= v8::track::kMaxMaterials) return {};
            keep();
            int number = 0; // The first one that the track doesn't have
            for (int i = int(std::size(kPresets)) - 1; i >= 0; i--) if (std::none_of(s.kinds.begin(), s.kinds.end(), [&](const Kind& k) { return k.file == kPresets[i].file; })) number = i;
            s.kinds.push_back(preset(number));
            g.kind = int(s.kinds.size()) - 1;
            return touch();
        }
        if (row == REMOVE) {
            if (s.kinds.size() < 2) return {};
            keep();
            s.kinds.erase(s.kinds.begin() + g.kind);
            for (uint8_t& k : s.ground) k = k == g.kind ? 0 : k > g.kind ? k - 1 : k;
            const int wall = int(number_of("wall", -1));
            s.settings["wall"] = wall == g.kind ? -1 : wall > g.kind ? wall - 1 : wall;
            g.kind = std::min(g.kind, int(s.kinds.size()) - 1);
            return touch();
        }
        if (row == DELETE_ONE && g.chosen >= 0 && g.chosen < int(s.things.size())) {
            keep();
            s.things.erase(s.things.begin() + g.chosen);
            g.chosen = -1;
            return touch();
        }
        const int which = g.object >= 0 && g.object < int(s.objects.size()) ? s.objects[g.object].model : g.building;
        if (row == OBJECT_DELETE && g.object >= 0 && g.object < int(s.objects.size())) {
            keep();
            s.objects.erase(s.objects.begin() + g.object);
            g.object = -1;
            return touch();
        }
        if (row == OBJECT_SOLID && which < int(s.buildings.size())) {
            Building building = s.buildings[which];
            building.solid = !building.solid;
            if (const std::string problem = read_building(building); !problem.empty()) return explain_track(problem);
            keep();
            s.buildings[which] = std::move(building);
            return touch();
        }
        if (row == OBJECT_CLEAR && which < int(s.buildings.size())) {
            keep();
            s.objects.erase(std::remove_if(s.objects.begin(), s.objects.end(), [&](const Object& o) { return o.model == which; }), s.objects.end());
            for (Object& object : s.objects) if (object.model > which) object.model--;
            s.buildings.erase(s.buildings.begin() + which);
            g.object = -1;
            g.building = 0;
            count_memory();
            return touch();
        }
        if (row == PHOTO || row == LOADING) {
            const std::string own = row == PHOTO ? "photo" : "loading";
            keep();
            if (s.settings.contains(own)) { s.settings.erase(own); return touch(); }
            // The middle of what is seen now, with the shape of the picture
            const int width = row == PHOTO ? v8::track::kSignWidth * 2 : v8::track::kLoadingWidth, height = row == PHOTO ? v8::track::kSignHeight * 2 : v8::track::kLoadingHeight;
            const int across = width * 3, down = std::max(height * 3, int(across / g_shape));
            std::vector<uint32_t> picture(size_t(across) * down);
            draw_track(picture.data(), across, down, -1);
            Image image{ across, down, {} };
            for (const uint32_t c : picture) for (int shift = 16; shift >= 0; shift -= 8) image.pixels.push_back(uint8_t(c >> shift));
            keep_picture(own, png(v8::track::fit_picture(image, width, height).pixels, width, height));
            return touch();
        }
        if (row != DELETE_ALL && row != FILL && row != STEEP && row != RANDOM && row != FLAT && row != ROTATE) return {};
        keep();
        if (row == DELETE_ALL) { s.things.clear(); g.chosen = -1; }
        if (row == FILL) std::fill(s.ground.begin(), s.ground.end(), uint8_t(g.kind));
        if (row == STEEP) for (int y = 0; y < s.height; y++) for (int x = 0; x < s.width; x++) if (steep(s, x, y) || steep(s, x - 1, y) || steep(s, x, y - 1)) s.ground[size_t(y) * s.width + x] = uint8_t(g.kind);
        if (row == RANDOM) random_hills();
        if (row == FLAT) std::fill(s.hills.begin(), s.hills.end(), 0.0f);
        if (row == ROTATE) rotate();
        return touch();
    }

    std::string step(int row, int amount) {
        const Lock lock(g_mutex);
        if (!g.open || amount == 0) return {};
        Land& s = g.now;
        const auto around = [&](int value, int count) { return ((value + amount) % count + count) % count; };
        if (row == WHICH) { g.kind = around(g.kind, int(s.kinds.size())); return {}; }
        if (row == KIND) { g.thing = around(g.thing, v8::track::KINDS); return {}; }
        const bool chosen = g.object >= 0 && g.object < int(s.objects.size());
        if (row == OBJECT) {
            g.building = around(std::min(chosen ? s.objects[g.object].model : g.building, int(s.buildings.size() + others().size()) - 1), int(s.buildings.size() + others().size()));
            g.object = -1;            // What changes is what will be put
            return {};
        }
        if (row == OBJECT_TURN || row == OBJECT_UP) {
            if (!chosen) return {};
            keep();
            Object& object = s.objects[g.object];
            if (row == OBJECT_TURN) object.turn = std::fmod(object.turn + amount * 15.0f + 360.0f, 360.0f);
            else object.up = std::clamp(object.up + amount * 0.5f, -50.0f, 100.0f);
            return touch();
        }
        if (row == OBJECT_SIZE || row == OBJECT_LIFE) {
            const int which = chosen ? s.objects[g.object].model : g.building;
            if (which >= int(s.buildings.size())) return {};
            Building building = s.buildings[which];
            if (row == OBJECT_SIZE) building.size *= std::pow(1.1f, float(amount));
            else {
                constexpr int lives[] = { 0, 10, 20, 40, 80, 120, 200, 300, 400, 600, 800, 1200 };
                int near = 0;
                for (int i = 1; i < int(std::size(lives)); i++) if (std::abs(lives[i] - building.life) < std::abs(lives[near] - building.life)) near = i;
                building.life = lives[std::clamp(near + amount, 0, int(std::size(lives)) - 1)];
            }
            if (const std::string problem = read_building(building); !problem.empty()) return explain_track(problem);
            keep();
            s.buildings[which] = std::move(building);
            count_memory();
            return touch();
        }
        if (row == TURN && (g.chosen < 0 || g.chosen >= int(s.things.size()))) return {};
        keep();
        const auto count = [&](const char* key, int usual, int least, int most, int each) { s.settings[key] = std::clamp(int(number_of(key, usual)) + amount * each, least, most); };
        switch (row) {
            case TEXTURE: {
                Kind& kind = s.kinds[g.kind];
                const int number = preset_of(kind.file), next = number < 0 ? (amount > 0 ? 0 : int(std::size(kPresets)) - 1) : around(number, int(std::size(kPresets)));
                kind = preset(next);
                kind.color = own_color(kPresets[next].color, g.kind);
                break;
            }
            case SLOW: s.kinds[g.kind].drag = std::clamp(s.kinds[g.kind].drag + amount * 5, 0, 100); break;
            case SLIPPERY: s.kinds[g.kind].grip = std::clamp(s.kinds[g.kind].grip + amount * 5, 0, 100); break;
            case TURN: s.things[g.chosen].turn = std::fmod(s.things[g.chosen].turn + amount * 15.0f + 360.0f, 360.0f); break;
            case WIDTH: resize(std::clamp((s.width / 16 + amount) * 16, v8::track::kSmallest, v8::track::kLargest), s.height); break;
            case HEIGHT: resize(s.width, std::clamp((s.height / 16 + amount) * 16, v8::track::kSmallest, v8::track::kLargest)); break;
            case TALLER: {
                const float low = *std::min_element(s.hills.begin(), s.hills.end());
                for (float& h : s.hills) h = low + (h - low) * (amount > 0 ? 1.15f : 1 / 1.15f);
                limit();
                break;
            }
            case MODEL:
                if (g.model.faces.empty()) break;
                s.cells = std::clamp((s.cells / 16 + amount) * 16, v8::track::kSmallest, v8::track::kLargest);
                if (const std::string problem = take_model(); !problem.empty()) return explain_track(problem);
                look_at_all();
                break;
            case BASE: s.settings["base"] = v8::track::kBases[around(base_of(), int(std::size(v8::track::kBases)))]; break;
            case EDGE: count("edge", 12, 0, 60, 2); break;
            case WALL: s.settings["wall"] = around(int(number_of("wall", -1)) + 1, int(s.kinds.size()) + 1) - 1; break;
            case WEAPONS: count("weapons", 0, 0, 30, 1); break;
            case POWERS: count("powers", 0, 0, 15, 1); break;
            default: g.before.pop_back(); return {};
        }
        return touch();
    }

    std::string slide(int row, float at) {
        const Lock lock(g_mutex);
        if (!std::isfinite(at)) return {};
        at = std::clamp(at, 0.0f, 1.0f);
        if (row == SIZE) g.size = 1.5f + at * 38.5f;
        if (row == FORCE) g.force = std::max(0.02f, at);
        return {};
    }

    std::string type(int row, const std::string& text) {
        const Lock lock(g_mutex);
        if (!g.open || (row != NAME && row != PLACE)) return {};
        const std::string plain = plain_text(text);
        if (row == NAME && plain.empty()) return {};
        keep();
        if (plain.empty()) g.now.settings.erase("place"); else g.now.settings[row == NAME ? "name" : "place"] = plain;
        return touch();
    }

    // Puts a model in the list of the track. Returns an explanation if it can't be.
    static std::string add_building(Building building) {
        if (g.now.buildings.size() >= v8::track::kMaxModels) return label("No caben más modelos. Quita alguno.", "There's no room for more models. Remove one.");
        if (const std::string problem = read_building(building); !problem.empty()) return explain_track(problem);
        keep();
        g.now.buildings.push_back(std::move(building));
        g.building = int(g.now.buildings.size()) - 1;
        g.object = -1;
        count_memory();
        return touch();
    }

    std::string file(int row, const std::string& file_name, const std::string& data, const Finder& find) {
        const Lock lock(g_mutex);
        if (g.open && row == OBJECT_NEW) {
            std::string name;
            for (const char c : lower(file_name.substr(0, file_name.rfind('.')))) if (name.size() < 24) name += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : '_';
            if (name.empty()) name = "objeto";
            if (g.textures.count(name + ".obj") != 0 || std::any_of(std::begin(kReady), std::end(kReady), [&](const Ready& ready) { return name + ".obj" == ready.file; })) {
                int number = 2;
                while (g.textures.count(name + std::to_string(number) + ".obj") != 0) number++;
                name += std::to_string(number);
            }
            Building building{ name + ".obj" };
            Files files;
            try {
                if (const std::string problem = make_object(file_name, data, find ? Reader(find) : finder(files), name, files, building.size); !problem.empty()) return explain_track(problem);
            } catch (const std::exception& e) {
                return e.what();
            }
            for (auto& [made, content] : files) g.textures[made] = std::move(content);
            return add_building(std::move(building));
        }
        if (!g.open || (row != TEXTURE && row != PHOTO && row != LOADING)) return {};
        Image image;
        if (!read_image(data, image)) return label("No se puede leer la imagen. Vale PNG, JPG, TGA o BMP, de hasta 4096 píxeles.", "The image can't be read. PNG, JPG, TGA or BMP, up to 4096 pixels.");
        keep();
        if (row == PHOTO || row == LOADING) {
            const std::string own = row == PHOTO ? "photo" : "loading";
            const float part = std::max(1.0f, float(std::max(image.width, image.height)) / (row == PHOTO ? 256.0f : 640.0f));
            const int width = std::max(1, int(image.width / part)), height = std::max(1, int(image.height / part));
            keep_picture(own, png(smaller(image, width, height), width, height));
            return touch();
        }
        Kind& kind = g.now.kinds[g.kind];
        std::string name;
        for (int i = 1; name.empty(); i++) if (const std::string wanted = "suelo" + std::to_string(i) + ".png"; g.textures.count(wanted) == 0) name = wanted;
        g.textures[name] = png(smaller(image, kTexture, kTexture), kTexture, kTexture);
        read_image(g.textures[name], kind.image);
        kind.file = name;
        kind.color = own_color(mean(kind.image), g.kind);
        return touch();
    }

    void draw(uint32_t* pixels, int width, int height, int section) {
        const Lock lock(g_mutex);
        if (width <= 0 || height <= 0) return;
        g_shape = std::clamp(float(width) / float(height), 0.5f, 4.0f);
        draw_track(pixels, width, height, section);
    }

    void turn(float across, float down) {
        const Lock lock(g_mutex);
        g_yaw = std::fmod(g_yaw + across * 220.0f, 360.0f);
        g_pitch = std::clamp(g_pitch + down * 120.0f, 12.0f, 89.0f);
    }

    void zoom(float times) { const Lock lock(g_mutex); g_zoom = std::clamp(g_zoom * times, 0.6f, 16.0f); }

    // The place that is under the pointer goes with it.
    void pan(float across, float down) {
        const Lock lock(g_mutex);
        if (!g.open) return;
        const float yaw = g_yaw * 3.14159265f / 180.0f, seen = float(std::max(g.now.width, g.now.height)) * 1.55f / g_zoom / 1.3f;
        const float right = across * seen, ahead = down * seen * 0.75f / std::max(0.35f, std::sin(g_pitch * 3.14159265f / 180.0f));
        g_x = std::clamp(g_x - right * std::cos(yaw) + ahead * std::sin(yaw), 0.0f, float(g.now.width - 1));
        g_y = std::clamp(g_y - right * std::sin(yaw) - ahead * std::cos(yaw), 0.0f, float(g.now.height - 1));
    }

    bool paint(float x, float y, float shape, int section, int moment) {
        const Lock lock(g_mutex);
        if (!g.open || section > BUILDINGS || !(shape > 0.0f)) return false;
        // The size doesn't matter: only the shape of the view and what a finger covers.
        const int height = 400, width = std::max(1, int(height * shape));
        const View view(nullptr, width, height);
        float px = 0, py = 0;
        g.pointed = view.find(x, y, px, py);
        if (g.pointed) { g.at_x = px; g.at_y = py; }
        if (moment == editor::HOVER) return section < THINGS;
        if (moment == editor::BEGIN) {
            g.stroke = g.moving = false;
            if (section == BUILDINGS) {
                Land& s = g.now;
                g.object = object_at(view, x, y);
                if (g.object < 0) {
                    if (!g.pointed) return false;
                    if (s.objects.size() >= v8::track::kMaxObjects) return true;
                    const std::vector<int> more = others();
                    if (g.building >= int(s.buildings.size())) {
                        // One of the editor, that the track doesn't have yet
                        const Ready& ready = kReady[more[std::min(g.building - int(s.buildings.size()), int(more.size()) - 1)]];
                        make_ready(int(&ready - kReady));
                        if (!add_building({ ready.file, 1.0f, ready.life }).empty()) return true;
                    } else keep();
                    // Turned as the last one of the same model, as they are often in a row
                    float turn = 0;
                    for (const Object& other : s.objects) if (other.model == g.building) turn = other.turn;
                    s.objects.push_back({ g.building, std::clamp(px, 0.0f, s.width - 1.0f), std::clamp(py, 0.0f, s.height - 1.0f), turn });
                    g.object = int(s.objects.size()) - 1;
                    touch();
                    g.moving = true;
                }
                g.hold_x = g.pointed ? s.objects[g.object].x - px : 0.0f;
                g.hold_y = g.pointed ? s.objects[g.object].y - py : 0.0f;
                g.stroke = true;
                g.last_x = x;
                g.last_y = y;
                return true;
            }
            if (!g.pointed) return false; // Out of the track, the view turns
            if (section == THINGS) {
                Land& s = g.now;
                g.chosen = thing_at(view, x, y);
                if (g.chosen < 0) {
                    int same = 0;
                    for (const Thing& thing : s.things) same += thing.kind == g.thing;
                    if (s.things.size() >= v8::track::kMaxThings || (g.thing == v8::track::START && same >= 4) || (g.thing == v8::track::ENEMY && same >= 9)) return true;
                    keep();
                    const float cx = s.width / 2.0f - px, cy = py - s.height / 2.0f;
                    s.things.push_back({ g.thing, std::clamp(px, 1.0f, s.width - 2.0f), std::clamp(py, 1.0f, s.height - 2.0f), g.thing <= v8::track::ENEMY ? std::fmod(std::round(std::atan2(cx, cy) * 57.29578f / 15) * 15 + 360.0f, 360.0f) : 0.0f });
                    g.chosen = int(s.things.size()) - 1;
                    touch();
                    g.moving = true;
                }
                g.stroke = true;
                g.last_x = x;
                g.last_y = y;
                return true;
            }
            keep();
            g.stroke = true;
            g.level = high_at(g.now, px, py);
            g.last_x = px;
            g.last_y = py;
            dab(px, py, section);
            limit();
            touch();
            return true;
        }
        if (!g.stroke) return false;
        // A small movement of the finger isn't dragging.
        if (section >= THINGS && !g.moving && std::hypot((x - g.last_x) * shape, y - g.last_y) > 0.025f) { keep(); g.moving = true; }
        if (section == BUILDINGS) {
            if (g.moving && g.pointed && moment == editor::MOVE && g.object >= 0 && g.object < int(g.now.objects.size())) {
                g.now.objects[g.object].x = std::clamp(px + g.hold_x, 0.0f, g.now.width - 1.0f);
                g.now.objects[g.object].y = std::clamp(py + g.hold_y, 0.0f, g.now.height - 1.0f);
                touch();
            }
        } else if (section == THINGS) {
            if (g.moving && g.pointed && moment == editor::MOVE && g.chosen >= 0 && g.chosen < int(g.now.things.size())) {
                g.now.things[g.chosen].x = std::clamp(px, 1.0f, g.now.width - 2.0f);
                g.now.things[g.chosen].y = std::clamp(py, 1.0f, g.now.height - 2.0f);
                touch();
            }
        } else if (g.pointed && moment == editor::MOVE) {
            // The same mark at any speed of the pointer
            const float each = std::max(0.5f, g.size * 0.25f);
            for (float far = std::hypot(px - g.last_x, py - g.last_y); far >= each; far = std::hypot(px - g.last_x, py - g.last_y)) {
                g.last_x += (px - g.last_x) * each / far;
                g.last_y += (py - g.last_y) * each / far;
                dab(g.last_x, g.last_y, section);
            }
            limit();
            touch();
        }
        if (moment == editor::END) g.stroke = g.pointed = false;
        return true;
    }
}
