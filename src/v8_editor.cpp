#include "v8_editor_tools.h"
#include "v8_track_editor.h"
#include "v8_script.h"
#include "json/json.hpp"
#include "meshoptimizer.h"
#include "miniz.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <numeric>
#include <unordered_map>

namespace v8::editor::tools {
    static bool g_spanish = true;
    void speak(bool spanish) { g_spanish = spanish; }
    bool spanish() { return g_spanish; }

    std::string label(const char* es, const char* en) { return g_spanish ? es : en; }

    // The reader explains itself in English, for its log.
    std::string explain(const std::string& problem) {
        if (!g_spanish || problem.empty()) return problem;
        static const std::pair<const char*, const char*> known[] = {
            { "the model is too heavy", "El modelo pesa demasiado: tiene más de 600.000 triángulos." },
            { "too many triangles once", "Tiene demasiados triángulos. Baja la barra de polígonos." },
            { "the model is flat", "El modelo es plano." },
            { "the model has no faces", "El modelo no tiene caras." },
            { "it's a compressed glTF", "Es un glTF comprimido. Expórtalo otra vez sin compresión." },
            { "a file of the glTF is missing", "Falta un archivo del glTF. Usa un .glb, o un .zip con todo." },
            { "the glTF file is too big", "El archivo glTF es demasiado grande." },
            { "the glTF file isn't valid", "El archivo glTF no es válido." },
            { "the FBX file is too big", "El archivo FBX es demasiado grande." },
            { "the FBX file can't be read", "No se puede leer el archivo FBX. Expórtalo como .glb o .obj." },
            { "only .glb", "Solo se pueden abrir archivos .glb, .gltf, .fbx, .obj y .zip." },
            { "the .zip can't be opened", "No se puede abrir el .zip." },
            { "the .zip has too many", "El .zip tiene demasiados archivos." },
            { "what is inside the .zip", "Lo que hay dentro del .zip es demasiado grande." },
            { "the .zip has nothing", "El .zip no tiene nada que se pueda leer." },
            { "a face uses something", "El modelo está mal: una cara usa algo que no existe." },
            { "too many points", "El modelo está mal: tiene demasiados puntos o uno no es válido." },
            { "the special weapon or its shot has too many", "El arma especial o su disparo tienen demasiados triángulos." },
            { "it isn't a WAV file", "No es un archivo WAV." },
            { "only WAV files without", "Solo valen archivos WAV sin comprimir." },
            { "it's too short", "El sonido es demasiado corto." },
            { "it has no sound", "El archivo no tiene sonido." },
        };
        for (const auto& [english, spanish] : known) if (problem.find(english) != std::string::npos) return spanish;
        return problem;
    }

    // The letters that the game has
    std::string plain_text(const std::string& text) {
        static const std::pair<const char*, char> letters[] = { { "á", 'a' }, { "é", 'e' }, { "í", 'i' }, { "ó", 'o' }, { "ú", 'u' }, { "ü", 'u' }, { "ñ", 'n' }, { "Á", 'A' }, { "É", 'E' }, { "Í", 'I' }, { "Ó", 'O' }, { "Ú", 'U' }, { "Ü", 'U' }, { "Ñ", 'N' } };
        std::string result;
        for (size_t i = 0; i < text.size() && result.size() < 24; i++) {
            if (uint8_t(text[i]) < 0x80) { if (text[i] >= ' ' && text[i] != 0x7F) result += text[i]; continue; }
            for (const auto& [from, to] : letters) if (text.compare(i, 2, from) == 0) result += to;
            while (i + 1 < text.size() && (uint8_t(text[i + 1]) & 0xC0) == 0x80) i++;
        }
        const size_t from = result.find_first_not_of(' '), to = result.find_last_not_of(' ');
        return from == std::string::npos ? std::string() : result.substr(from, to - from + 1);
    }

    std::string png(const std::vector<uint8_t>& pixels, int width, int height) {
        size_t size = 0;
        void* data = tdefl_write_image_to_png_file_in_memory_ex(pixels.data(), width, height, int(pixels.size() / (size_t(width) * height)), &size, 9, MZ_FALSE);
        std::string text(static_cast<const char*>(data), data != nullptr ? size : 0);
        mz_free(data);
        return text;
    }

    std::vector<uint8_t> smaller(const Image& image, int width, int height) {
        std::vector<uint8_t> pixels;
        pixels.reserve(size_t(width) * height * 3);
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
            const auto c = average(image.pixels.data(), image.width, image.height, int(int64_t(x) * image.width / width), int(int64_t(y) * image.height / height), int(int64_t(x + 1) * image.width / width), int(int64_t(y + 1) * image.height / height));
            pixels.insert(pixels.end(), c.begin(), c.end());
        }
        return pixels;
    }

    Reader finder(const Files& files) {
        return [&files](const std::string& name, std::string& data) {
            for (const auto& [other, content] : files) if (lower(other) == lower(name)) { data = content; return true; }
            return false;
        };
    }

    // The model that a .zip or a folder has. The biggest one, if there are several.
    std::string main_file(const Files& files) {
        std::string best;
        size_t size = 0;
        for (const auto& [name, data] : files) {
            const std::string low = lower(name);
            const auto ends = [&](const char* kind) { return low.size() > std::strlen(kind) && low.compare(low.size() - std::strlen(kind), std::string::npos, kind) == 0; };
            if (!ends(".glb") && !ends(".gltf") && !ends(".fbx") && !ends(".obj")) continue;
            const size_t weight = data.size() + (ends(".gltf") ? 1u << 28 : 0); // Its weight is in another file
            if (weight > size) { size = weight; best = name; }
        }
        return best;
    }

    std::filesystem::path path_of(const std::filesystem::path& folder, const std::string& name) { return folder / std::filesystem::u8path(name); }

    // Each file only gets its name once it's complete.
    std::string write_files(const std::filesystem::path& folder, const Files& files) {
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        for (const auto& [name, data] : files) {
            const std::filesystem::path path = path_of(folder, name), part = path_of(folder, name + ".part");
            bool done;
            {
                std::ofstream out(part, std::ios::binary);
                out.write(data.data(), std::streamsize(data.size()));
                done = out.good();
            }
            if (done) std::filesystem::rename(part, path, error);
            if (!done || error) {
                std::filesystem::remove(part, error);
                return label("No se pudo guardar. ¿Queda espacio?", "It couldn't be saved. Is there any space left?");
            }
        }
        return {};
    }

    std::string new_folder(const std::filesystem::path& parent, const std::string& title, const std::string& usual) {
        std::string id;
        for (char c : lower(title)) id += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : '_';
        if (id.empty()) id = usual;
        // Some names mean a device in Windows.
        for (const char* device : { "con", "prn", "aux", "nul", "com", "lpt" }) if (id.compare(0, 3, device) == 0 && id.size() <= 4) id += "_" + usual;
        std::string made = id;
        std::error_code error;
        for (int i = 2; std::filesystem::exists(path_of(parent, made), error); i++) made = id + "_" + std::to_string(i);
        return made;
    }

    // ---------- Fewer triangles ----------

    std::vector<Face> reduce(const std::vector<Face>& faces, size_t triangles, unsigned int& way) {
        triangles = std::min(triangles, faces.size());
        struct Point { float p[3], n[3], t[2]; int32_t material; };
        static_assert(sizeof(Point) == 36);
        std::vector<Point> corners;
        corners.reserve(faces.size() * 3);
        for (const Face& face : faces) for (const Corner& c : face.c) corners.push_back({ { c.p.x, c.p.y, c.p.z }, { c.n.x, c.n.y, c.n.z }, { c.u, c.v }, face.material });
        std::vector<unsigned int> map(corners.size()), index(corners.size()), result(corners.size());
        const size_t count = meshopt_generateVertexRemap(map.data(), nullptr, corners.size(), corners.data(), corners.size(), sizeof(Point));
        std::vector<Point> points(count);
        meshopt_remapVertexBuffer(points.data(), corners.data(), corners.size(), sizeof(Point), map.data());
        meshopt_remapIndexBuffer(index.data(), nullptr, corners.size(), map.data());
        const float weights[5] = { 0.4f, 0.4f, 0.4f, 0.6f, 0.6f };
        // Some models have to break the edges of their textures to lose triangles, and others, their small loose pieces. The way that
        // changes the shape the least wins.
        std::vector<unsigned int> best;
        float error = 1e30f;
        unsigned int chosen = kAnyWay;
        for (const unsigned int options : { way, 0u, unsigned(meshopt_SimplifyPermissive), unsigned(meshopt_SimplifyPrune), unsigned(meshopt_SimplifyPrune | meshopt_SimplifyPermissive) }) {
            if (options == kAnyWay) continue;
            if (options != way && way == chosen && error < 1000.0f && chosen != kAnyWay) break;
            float own = 0.0f;
            const size_t size = meshopt_simplifyWithAttributes(result.data(), index.data(), index.size(), points[0].p, count, sizeof(Point), points[0].n, sizeof(Point), weights, 5, nullptr, triangles * 3, 1.0f, options, &own);
            if (size > triangles * 3 * 11 / 10) own += 1000.0f + float(size); // Not enough
            if (size == 0 || own >= error) continue;
            error = own;
            chosen = options;
            best.assign(result.begin(), result.begin() + size);
        }
        way = chosen;
        size_t size = best.size();
        index.swap(best);
        if (size > triangles * 3 * 3 / 2) {
            best.assign(index.begin(), index.begin() + size);
            size = meshopt_simplifySloppy(index.data(), best.data(), size, points[0].p, count, sizeof(Point), nullptr, triangles * 3, 1.0f, nullptr);
        }
        std::vector<Face> left(size / 3);
        for (size_t i = 0; i < left.size(); i++) {
            Face& face = left[i];
            face.material = points[index[i * 3]].material;
            for (int k = 0; k < 3; k++) {
                const Point& p = points[index[i * 3 + k]];
                face.c[k] = { { p.p[0], p.p[1], p.p[2] }, { p.n[0], p.n[1], p.n[2] }, p.t[0], p.t[1] };
            }
        }
        return left;
    }

    // What can be seen from outside. A detailed model has seats and an engine, which would take the triangles of the body.
    std::vector<Face> outside(const std::vector<Face>& faces, int sides) {
        constexpr int kSide = 384;
        Vec low = faces[0].c[0].p, high = low;
        for (const Face& face : faces) for (const Corner& c : face.c) { low = lowest(low, c.p); high = highest(high, c.p); }
        const Vec center = (low + high) * 0.5f;
        const float scale = kSide * 0.98f / std::max(std::sqrt(dot(high - low, high - low)), 1e-9f);
        std::vector<uint8_t> seen(faces.size());
        std::vector<float> depth(size_t(kSide) * kSide);
        std::vector<int> owner(depth.size());
        for (int view = 0; view < 27; view++) {
            const Vec ahead{ float(view % 3 - 1), float(view / 3 % 3 - 1), float(view / 9 - 1) };
            if (view == 13) continue;
            const Vec z = unit(ahead), x = unit(cross(std::abs(z.y) > 0.9f ? Vec{ 1, 0, 0 } : Vec{ 0, 1, 0 }, z)), y = cross(z, x);
            std::fill(depth.begin(), depth.end(), 1e30f);
            std::fill(owner.begin(), owner.end(), -1);
            for (size_t f = 0; f < faces.size(); f++) {
                Vec p[3];
                for (int k = 0; k < 3; k++) { const Vec q = (faces[f].c[k].p - center) * scale; p[k] = { dot(q, x) + kSide * 0.5f, dot(q, y) + kSide * 0.5f, dot(q, z) }; }
                const float area = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (p[1].y - p[0].y);
                if (!(std::abs(area) > 1e-9f) || (sides == 0 && area > 0.0f) || (sides == 1 && area < 0.0f)) continue; // As the game draws it
                const int x0 = std::max(0, int(std::min({ p[0].x, p[1].x, p[2].x }))), x1 = std::min(kSide - 1, int(std::max({ p[0].x, p[1].x, p[2].x })));
                const int y0 = std::max(0, int(std::min({ p[0].y, p[1].y, p[2].y }))), y1 = std::min(kSide - 1, int(std::max({ p[0].y, p[1].y, p[2].y })));
                const bool tiny = (x1 - x0) * (y1 - y0) <= 1;
                for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
                    const float px = float(i) + 0.5f, py = float(j) + 0.5f;
                    float b = ((px - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (py - p[0].y)) / area, c = ((p[1].x - p[0].x) * (py - p[0].y) - (px - p[0].x) * (p[1].y - p[0].y)) / area;
                    if (tiny) b = c = 1.0f / 3.0f; else if (b < 0.0f || c < 0.0f || b + c > 1.0f) continue;
                    const float far = p[0].z + (p[1].z - p[0].z) * b + (p[2].z - p[0].z) * c;
                    const size_t at = size_t(j) * kSide + i;
                    if (far < depth[at]) { depth[at] = far; owner[at] = int(f); }
                }
            }
            for (int f : owner) if (f >= 0) seen[f] = 1;
        }
        // And the ones that touch them, as some are too small to be seen
        struct Hash { size_t operator()(const std::array<float, 3>& p) const { size_t h = 0; for (float v : p) h = h * 0x100000001B3 ^ std::hash<float>()(v); return h; } };
        std::unordered_map<std::array<float, 3>, bool, Hash> near;
        const auto key = [](Vec p) { return std::array<float, 3>{ p.x, p.y, p.z }; };
        for (size_t f = 0; f < faces.size(); f++) if (seen[f]) for (const Corner& c : faces[f].c) near[key(c.p)] = true;
        std::vector<Face> left;
        for (size_t f = 0; f < faces.size(); f++) if (seen[f] || std::all_of(faces[f].c.begin(), faces[f].c.end(), [&](const Corner& c) { return near.count(key(c.p)) != 0; })) left.push_back(faces[f]);
        return left;
    }
}

namespace {
    using namespace v8::car;
    using namespace v8::editor;
    using namespace v8::editor::tools;
    using nlohmann::json;

    enum Id { TURN = 1, TILT, YAW, PITCH, ROLL, SIZE, HEIGHT, FORWARD, WHEEL_MODE, FRONT_AXLE, BACK_AXLE, FRONT_WIDTH, BACK_WIDTH,
        SPECIAL, SCRIPT, GUNS_HEIGHT, GUNS_FORWARD, SPECIAL_HEIGHT, SPECIAL_FORWARD, SPECIAL_SIDE, TRIANGLES, SIDES, NAME, DRIVER, PHOTO, BASE, ENGINE_SOUND, VOICE_SOUND, SHOT_SOUND, LIKE_BASE, SECOND_BASE, SECOND_SPECIAL, SECOND_VOICE,
        FIRST_TRAIT = 100, FIRST_PART = 1000 };
    enum Role { BODY, WHEEL, HIDDEN, GUN, BULLET }; // The last two, only with a script
    constexpr size_t kGunFaces = 1000, kShotFaces = 300;
    constexpr int kFewest = 300, kMost = 8000, kAdvised = 4000;
    constexpr size_t kMostParts = 60; // In the list: the ones with most triangles
    constexpr size_t kMostSaved = 256 * 1024 * 1024; // original.zip

    struct Axles { float front = 0, back = 0, front_width = 0, back_width = 0, front_height = 0, back_height = 0; }; // In lengths of the body, from its center

    struct State {
        std::filesystem::path cars;
        std::string id;               // Folder. Empty: it has never been saved.
        bool open = false, changed = false;
        Files original;               // What was imported, to be able to go back to all its triangles
        std::string original_name;
        Model model;
        std::vector<int> role;        // Of each part
        std::vector<int> listed;      // Parts of the list
        Files images;
        json car;                     // car.json
        Files extra;                  // Photo and sounds
        Vec turn[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
        int wanted = kAdvised, sides = 0;
        bool own_axles = false;
        Axles axles;

        std::vector<Face> body;       // What can be seen of it, with some tens of thousands of triangles at most
        std::vector<Face> reduced;    // What is left of the body
        std::vector<Face> gun, shot;  // The special weapon and its shot
        std::vector<Material> skins;  // Its materials, with the images that it will have
        Files pictures;
        std::map<std::string, std::vector<Tile>> tiles;
        Files made;
        Loaded ready;
        std::string problem;
        std::vector<std::string> written; // Files of the last time
    };
    State g;
    std::mutex g_mutex;
    float g_yaw = 215.0f, g_pitch = 18.0f, g_zoom = 1.0f;

    std::string text_of(const char* key) { const auto it = g.car.find(key); return it != g.car.end() && it->is_string() ? it->get<std::string>() : std::string(); }
    double number_of(const char* key, double other) { const auto it = g.car.find(key); return it != g.car.end() && it->is_number() ? it->get<double>() : other; }
    float place_of(const char* key, int axis) {
        const auto it = g.car.find(key);
        return it != g.car.end() && it->is_array() && it->size() == 3 && (*it)[axis].is_number() ? std::clamp(float((*it)[axis].get<double>()), -1.0f, 1.0f) : 0.0f;
    }
    void set_place(const char* key, int axis, float value) {
        double v[3];
        for (int i = 0; i < 3; i++) v[i] = i == axis ? std::round(std::clamp(value, -1.0f, 1.0f) * 1000.0) / 1000.0 : std::round(place_of(key, i) * 1000.0) / 1000.0;
        g.car[key] = { v[0], v[1], v[2] };
        if (v[0] == 0.0 && v[1] == 0.0 && v[2] == 0.0) g.car.erase(key);
    }
    int driver_of(const char* key, int other) {
        const std::string name = lower(text_of(key));
        for (int i = 0; i < kBaseCount; i++) if (name == kBases[i]) return i;
        return other;
    }
    int base() { return driver_of("base", 0); }

    // How it drives. 0: like its base.
    int trait(int kind) {
        const auto all = g.car.find("physics");
        if (all == g.car.end() || !all->is_object()) return 0;
        const auto it = all->find(kTraits[kind]);
        if (it == all->end()) return 0;
        if (kind == v8::mods::DRIVE) { for (int i = 1; i < int(std::size(kDrives)); i++) if (it->is_string() && lower(it->get<std::string>()) == kDrives[i]) return i; return 0; }
        return it->is_number() ? int(std::lround(std::clamp(it->get<double>(), 1.0, double(kMostTrait)))) : 0;
    }
    int trait_now(int kind) { const int own = trait(kind); return own != 0 ? own : kUsual[base()][kind]; }
    void set_trait(int kind, int value) {
        if (kind == v8::mods::DRIVE) g.car["physics"][kTraits[kind]] = kDrives[value];
        else g.car["physics"][kTraits[kind]] = std::clamp(value, 1, kMostTrait);
    }
    std::string proper(int driver) { std::string name = kBases[driver]; name[0] += 'A' - 'a'; return name; }

    Vec turned(Vec v) { return { dot(g.turn[0], v), dot(g.turn[1], v), dot(g.turn[2], v) }; }

    // Degrees around one of the axes of the car: 0 to the side, 1 up and 2 forward
    void rotate(int axis, float degrees) {
        const float a = degrees * 3.14159265f / 180.0f, s = std::abs(degrees) == 90.0f ? std::copysign(1.0f, degrees) : std::sin(a), c = std::abs(degrees) == 90.0f ? 0.0f : std::cos(a);
        const int i = (axis + 1) % 3, j = (axis + 2) % 3;
        const Vec first = g.turn[i] * c - g.turn[j] * s, second = g.turn[i] * s + g.turn[j] * c;
        g.turn[i] = unit(first);
        g.turn[j] = unit(second - g.turn[i] * dot(g.turn[i], second));
        g.turn[axis] = cross(g.turn[i], g.turn[j]);
    }

    // The size of the part of the model with a role, once it's turned
    bool measure(int role, Vec& low, Vec& high) {
        low = { 1e30f, 1e30f, 1e30f };
        high = low * -1.0f;
        for (const Face& face : g.model.faces) if (g.role[face.part] == role) for (const Corner& c : face.c) {
            const Vec p = turned(c.p);
            low = lowest(low, p);
            high = highest(high, p);
        }
        return low.x <= high.x;
    }

    // Each wheel of the model is what there is in each corner of the car. Both sides are the same.
    bool find_axles(Axles& axles) {
        Vec low, high;
        if (!measure(BODY, low, high)) return false;
        const Vec center = (low + high) * 0.5f;
        const float length = std::max(high.z - low.z, 1e-9f);
        Vec least[4], most[4];
        bool found[4] = {};
        for (const Face& face : g.model.faces) if (g.role[face.part] == WHEEL) for (const Corner& c : face.c) {
            const Vec p = turned(c.p) - center;
            const int k = (p.z > 0 ? 2 : 0) + (p.x > 0 ? 1 : 0); // In this file, forward is -Z
            least[k] = found[k] ? lowest(least[k], p) : p;
            most[k] = found[k] ? highest(most[k], p) : p;
            found[k] = true;
        }
        if (!found[0] || !found[1] || !found[2] || !found[3]) return false;
        Vec at[4];
        for (int k = 0; k < 4; k++) at[k] = (least[k] + most[k]) * (0.5f / length);
        axles = { -(at[0].z + at[1].z) / 2, -(at[2].z + at[3].z) / 2, (at[1].x - at[0].x) / 2, (at[3].x - at[2].x) / 2, (at[0].y + at[1].y) / 2, (at[2].y + at[3].y) / 2 };
        return true;
    }

    // The images at the size that the console can use. If they don't fit, the ones that cover less lose size.
    void make_pictures(const std::vector<Face>& faces) {
        g.pictures.clear();
        g.skins = g.model.materials;
        struct Skin { Image image; float area = 0.0f; int width = 0, height = 0; };
        std::map<std::string, Skin> skins; // With the same image and the same color, the same one
        const auto key = [](const Material& m) { return m.image + (m.tint ? "|" + std::to_string(int(m.color[0] * 32)) + "," + std::to_string(int(m.color[1] * 32)) + "," + std::to_string(int(m.color[2] * 32)) : ""); };
        std::vector<float> area(g.skins.size());
        for (const Face& face : faces) {
            const Vec size = cross(face.c[1].p - face.c[0].p, face.c[2].p - face.c[0].p);
            area[face.material] += std::sqrt(dot(size, size)) + 1e-9f;
        }
        for (size_t i = 0; i < g.skins.size(); i++) {
            Material& m = g.skins[i];
            if (m.image.empty() || area[i] <= 0.0f) { m.image.clear(); continue; }
            Skin& skin = skins[key(m)];
            skin.area += area[i];
            if (skin.width != 0) continue;
            const auto file = g.images.find(m.image);
            if (file == g.images.end() || !read_image(file->second, skin.image)) { skins.erase(key(m)); m.image.clear(); continue; }
            if (m.tint) for (size_t p = 0; p < skin.image.pixels.size(); p++) skin.image.pixels[p] = uint8_t(skin.image.pixels[p] * std::clamp(m.color[p % 3], 0.0f, 1.0f) + 0.5f);
            skin.width = tiles_for(skin.image.width) * kTile;
            skin.height = tiles_for(skin.image.height) * kTile;
        }
        const auto tiles = [](const Skin& s) { return s.width / kTile * (s.height / kTile); };
        while (true) {
            int total = 6; // For the plain colors
            Skin* worst = nullptr;
            for (auto& [name, skin] : skins) {
                total += tiles(skin);
                if (tiles(skin) > 1 && (worst == nullptr || skin.area / tiles(skin) < worst->area / tiles(*worst))) worst = &skin;
            }
            if (total <= int(kMaxTiles) || worst == nullptr) break;
            (worst->width >= worst->height ? worst->width : worst->height) /= 2;
        }
        int number = 0;
        std::map<std::string, std::string> names;
        for (auto& [name, skin] : skins) {
            names[name] = "skin" + std::to_string(number++) + ".png";
            // A small one stays as it is: the reader makes it bigger without mixing its colors.
            const int width = std::min(skin.width, skin.image.width), height = std::min(skin.height, skin.image.height);
            g.pictures[names[name]] = png(smaller(skin.image, width, height), width, height);
        }
        for (Material& m : g.skins) if (!m.image.empty()) m.image = names[key(m)];
    }

    size_t count_drawn(const std::vector<Face>& faces) {
        std::vector<Drawn> drawn;
        std::map<std::string, Picture> pictures;
        for (const auto& [name, data] : g.pictures) {
            const auto side = [&](size_t at) { return tiles_for(uint8_t(data[at + 2]) << 8 | uint8_t(data[at + 3])); }; // From the start of the PNG file
            pictures[name] = { 0, data.size() > 24 ? side(16) : 1, data.size() > 24 ? side(20) : 1 };
        }
        size_t plain = 0;
        for (const Face& face : faces) {
            const std::string& image = g.skins[face.material].image;
            if (image.empty()) plain++;
            else if (!add_face(face, pictures[image], drawn)) return 1000000;
        }
        return plain + drawn.size();
    }

    // What counts are the triangles once they are cut by the edges of the textures, so it takes some attempts.
    std::vector<Face> fewer(const std::vector<Face>& faces, size_t limit) {
        if (faces.empty() || (faces.size() <= limit && count_drawn(faces) <= limit)) return faces;
        std::vector<Face> result = faces;
        float target = float(limit) * 0.9f;
        size_t best = 0;
        unsigned int way = kAnyWay;
        for (int turn = 0; turn < 6; turn++) {
            std::vector<Face> less = reduce(faces, std::max<size_t>(size_t(target), 50), way);
            const size_t drawn = count_drawn(less);
            if (best == 0 || (drawn <= limit ? drawn > best || best > limit : drawn < best)) { best = drawn; result = std::move(less); }
            if (drawn <= limit && drawn * 100 >= limit * 92) break;
            target = std::min(target * (drawn >= 1000000 ? 0.5f : std::clamp(float(limit) * 0.97f / float(std::max<size_t>(drawn, 1)), 0.3f, 2.0f)), float(faces.size()));
        }
        return result;
    }

    // The slow part. It only changes with the parts that the user chooses.
    void take_body() {
        g.body.clear();
        g.gun.clear();
        g.shot.clear();
        for (const Face& face : g.model.faces) {
            const int role = g.role[face.part];
            if (role == BODY) g.body.push_back(face);
            if (role == GUN) g.gun.push_back(face);
            if (role == BULLET) g.shot.push_back(face);
        }
        if (g.body.empty()) return;
        std::vector<Face> all = g.body;
        for (const auto* more : { &g.gun, &g.shot }) all.insert(all.end(), more->begin(), more->end());
        make_pictures(all);
        const size_t both = g.sides == 2 ? 2 : 1;
        for (auto* more : { &g.gun, &g.shot }) {
            for (Face& face : *more) if (g.skins[face.material].image.empty()) for (Corner& c : face.c) c.u = c.v = 0.0f;
            *more = fewer(*more, (more == &g.gun ? kGunFaces : kShotFaces) / both);
        }
        // A plain color doesn't need its places in an image, and without them there are no edges to keep.
        for (Face& face : g.body) if (g.skins[face.material].image.empty()) for (Corner& c : face.c) c.u = c.v = 0.0f;
        if (g.body.size() <= kFewest || count_drawn(g.body) <= size_t(kFewest)) return;
        unsigned int way = 0; // They all do well with so many
        if (g.body.size() > 45000) g.body = reduce(g.body, 40000, way);
        g.body = outside(g.body, g.sides);
    }

    void make_body() {
        // The most is for the whole car, but the weapon can't leave it without a body.
        const size_t most = size_t(g.wanted) / (g.sides == 2 ? 2 : 1), others = count_drawn(g.gun) + count_drawn(g.shot);
        g.reduced = fewer(g.body, std::max(most > others ? most - others : 0, most / 2));
    }

    // ---------- The files of the car ----------

    void make_files() {
        g.made = g.extra;
        std::string obj = "# Vigilante 8 Recomp\nmtllib model.mtl\n", mtl;
        char line[160];
        // Numbers with a normal size, whatever the units of the file are
        Vec low{ 1e30f, 1e30f, 1e30f }, high = low * -1.0f;
        for (const Face& face : g.reduced) for (const Corner& c : face.c) { const Vec p = turned(c.p); low = lowest(low, p); high = highest(high, p); }
        const Vec center = (low + high) * 0.5f;
        const float length = std::max(high.z - low.z, 1e-9f), unit_size = 4.0f / std::max({ high.x - low.x, high.y - low.y, high.z - low.z, 1e-9f });
        std::unordered_map<std::string, int> known[3];
        std::string values[3];
        const auto put = [&](int kind) {
            const auto [it, is_new] = known[kind].emplace(line, int(known[kind].size()) + 1);
            if (is_new) values[kind] += line;
            return it->second;
        };
        std::string faces;
        std::vector<bool> written(g.skins.size());
        const std::pair<const char*, const std::vector<Face>*> objects[] = { { "body", &g.reduced }, { "special", &g.gun }, { "shot", &g.shot } };
        for (const auto& [object, list] : objects) {
        if (list->empty()) continue;
        faces += std::string("o ") + object + "\n";
        std::vector<std::vector<const Face*>> by_material(g.skins.size());
        for (const Face& face : *list) by_material[face.material].push_back(&face);
        for (size_t m = 0; m < by_material.size(); m++) {
            if (by_material[m].empty()) continue;
            const Material& skin = g.skins[m];
            const std::string name = "m" + std::to_string(m);
            std::snprintf(line, sizeof(line), "newmtl %s\nKd %.4f %.4f %.4f\n", name.c_str(), skin.color[0], skin.color[1], skin.color[2]);
            if (!written[m]) mtl += line + (skin.image.empty() ? std::string() : "map_Kd " + skin.image + "\n");
            written[m] = true;
            faces += "usemtl " + name + "\n";
            for (const Face* face : by_material[m]) for (int side = 0; side < 2; side++) {
                if (g.sides != 2 && side != g.sides) continue; // The ones of the file, the opposite ones or both
                int index[3][3];
                for (int k = 0; k < 3; k++) {
                    const Corner& c = face->c[side == 1 ? 2 - k : k];
                    const Vec p = (turned(c.p) - center) * unit_size, n = turned(c.n) * (side == 1 ? -1.0f : 1.0f);
                    std::snprintf(line, sizeof(line), "v %.5f %.5f %.5f\n", p.x, p.y, p.z);
                    index[k][0] = put(0);
                    std::snprintf(line, sizeof(line), "vt %.5f %.5f\n", std::isfinite(c.u) ? c.u : 0.0f, std::isfinite(c.v) ? c.v : 0.0f);
                    index[k][1] = put(1);
                    std::snprintf(line, sizeof(line), "vn %.3f %.3f %.3f\n", n.x, n.y, n.z);
                    index[k][2] = put(2);
                }
                std::snprintf(line, sizeof(line), "f %d/%d/%d %d/%d/%d %d/%d/%d\n", index[0][0], index[0][1], index[0][2], index[1][0], index[1][1], index[1][2], index[2][0], index[2][1], index[2][2]);
                faces += line;
            }
        }
        }
        // The wheels are only a mark in the place of each one.
        Axles axles = g.axles;
        if (g.own_axles || find_axles(axles)) {
            faces += "o wheels\n";
            int at = int(known[0].size());
            for (int k = 0; k < 4; k++) {
                const bool back = k >= 2;
                const float side = std::max(back ? axles.back_width : axles.front_width, 0.01f) * (k % 2 == 0 ? -1.0f : 1.0f);
                const Vec p = Vec{ side, back ? axles.back_height : axles.front_height, back ? std::max(-axles.back, 0.01f) : std::min(-axles.front, -0.01f) } * (length * unit_size);
                for (const float d : { -0.001f, 0.001f, 0.0f }) {
                    std::snprintf(line, sizeof(line), "v %.5f %.5f %.5f\n", p.x + d, p.y + d, p.z + d);
                    values[0] += line;
                }
                std::snprintf(line, sizeof(line), "f %d %d %d\n", at + 1, at + 2, at + 3);
                faces += line;
                at += 3;
            }
        }
        for (const std::string& text : values) obj += text;
        g.made["model.obj"] = obj + faces;
        g.made["model.mtl"] = mtl;
        for (const auto& [name, data] : g.pictures) g.made[name] = data;
        json car = g.car;
        for (const char* key : { "model", "texture", "front", "up" }) car.erase(key);
        g.made["car.json"] = car.dump(2, ' ', false, json::error_handler_t::replace) + "\n";
    }

    // Everything again, as the game will read it
    enum Change { PLACES, FEWER, PIECES };
    void update(Change change) {
        if (change == PIECES) take_body();
        if (change != PLACES) make_body();
        make_files();
        Source source;
        source.files = &g.made;
        source.ready = &g.tiles;
        Loaded loaded;
        loaded.info.id = g.id.empty() ? "car" : g.id;
        g.problem = read_car(source, loaded);
        if (g.problem.empty()) g.ready = std::move(loaded);
        if (g.tiles.size() > 400) g.tiles.clear();
    }

    std::string touch(Change change) {
        g.changed = true;
        update(change);
        return {};
    }

    // ---------- Opening ----------

    void take_model() {
        std::vector<int> triangles(g.model.parts.size());
        for (const Face& face : g.model.faces) triangles[face.part]++;
        g.role.clear();
        for (const Part& part : g.model.parts) { constexpr Role roles[] = { BODY, WHEEL, GUN, BULLET }; g.role.push_back(roles[use_of(part)]); }
        if (std::find(g.role.begin(), g.role.end(), int(BODY)) == g.role.end()) std::fill(g.role.begin(), g.role.end(), int(BODY));
        g.listed.resize(g.model.parts.size());
        std::iota(g.listed.begin(), g.listed.end(), 0);
        std::stable_sort(g.listed.begin(), g.listed.end(), [&](int a, int b) { return triangles[a] > triangles[b]; });
        if (g.listed.size() > kMostParts) g.listed.resize(kMostParts);
        std::stable_sort(g.listed.begin(), g.listed.end(), [&](int a, int b) { return g.role[a] > g.role[b]; });
    }

    // Keeps in the original only the files that the model really uses.
    std::string load_model(const std::string& name, const std::string& data, const Reader& find) {
        g.original.clear();
        g.original_name = name;
        const Reader kept = [&](const std::string& wanted, std::string& content) {
            if (!find(wanted, content)) return false;
            g.original[wanted] = content;
            return true;
        };
        if (std::string problem = import_model(name, data, kept, g.model, g.images); !problem.empty()) return problem;
        g.original[name] = data;
        take_model();
        return {};
    }

    // car.json and the files that it names, from a folder or a .zip
    void take_options(const Reader& find) {
        std::string text;
        const bool known = find("car.json", text);
        if (known) g.car = json::parse(text, nullptr, false, true);
        if (!g.car.is_object()) g.car = json::object();
        json physics = json::object();
        for (int k = 0; k < v8::mods::TRAITS; k++) if (const int own = trait(k); own != 0) { if (k == v8::mods::DRIVE) physics[kTraits[k]] = kDrives[own]; else physics[kTraits[k]] = own; }
        g.car.erase("physics");
        if (!physics.empty()) g.car["physics"] = physics;
        const auto take = [&](const char* key, std::initializer_list<const char*> usual, const char* name) {
            std::string data, wanted = text_of(key);
            bool found = wanted.find('.') != std::string::npos && find(wanted.substr(wanted.find_last_of("/\\") + 1), data);
            if (wanted.empty()) for (const char* other : usual) if (!found) found = find(other, data);
            if (wanted.find('.') != std::string::npos) g.car.erase(key);
            if (!found) return;
            if (std::string(key) == "photo") {
                Image image;
                if (!read_image(data, image)) return;
                const int part = std::max(1, std::max(image.width, image.height) / 256);
                data = png(smaller(image, std::max(1, image.width / part), std::max(1, image.height / part)), std::max(1, image.width / part), std::max(1, image.height / part));
            } else if (!shorten_sound(data, std::string(key) == "engine" ? v8::mods::ENGINE : std::string(key) == "voice" ? v8::mods::VOICE : v8::mods::SHOT).empty()) return;
            g.extra[name] = data;
        };
        take("photo", { "photo.png", "photo.jpg" }, "photo.png");
        take("engine", { "engine.wav" }, "engine.wav");
        take("voice", { "voice.wav" }, "voice.wav");
        take("shot", { "shot.wav" }, "shot.wav");
        if (find("special.lua", text) && v8::script::check(text).empty()) g.extra["special.lua"] = text;
        if (!known) return;
        // The axes that the file said, as a turn
        const auto axis = [&](const char* key, Vec other) {
            const std::string name = lower(text_of(key));
            const float sign = !name.empty() && name[0] == '-' ? -1.0f : 1.0f;
            const char letter = name.empty() ? ' ' : name.back();
            return letter == 'x' ? Vec{ sign, 0, 0 } : letter == 'y' ? Vec{ 0, sign, 0 } : letter == 'z' ? Vec{ 0, 0, sign } : other;
        };
        const Vec front = axis("front", { 0, 0, -1 }), up = axis("up", { 0, 1, 0 });
        if (dot(front, up) == 0.0f) { g.turn[0] = cross(front, up); g.turn[1] = up; g.turn[2] = front * -1.0f; }
    }

    // What car.json can't say, because the game doesn't need it
    std::string editor_text() {
        json data;
        data["file"] = g.original_name;
        data["mark"] = std::to_string(fingerprint(g.made["model.obj"]));
        data["turn"] = json::array();
        for (const Vec& row : g.turn) for (float v : { row.x, row.y, row.z }) data["turn"].push_back(v);
        data["triangles"] = g.wanted;
        data["sides"] = g.sides;
        data["parts"] = g.role;
        if (g.own_axles) data["axles"] = { g.axles.front, g.axles.back, g.axles.front_width, g.axles.back_width, g.axles.front_height, g.axles.back_height };
        return data.dump(2, ' ', false, json::error_handler_t::replace);
    }

    void take_editor(const json& data) {
        const auto numbers = [&](const char* key, size_t count) {
            std::vector<float> list;
            const auto it = data.find(key);
            if (it != data.end() && it->is_array() && it->size() == count) for (const json& v : *it) if (v.is_number() && std::abs(v.get<double>()) < 1e6) list.push_back(v.get<float>());
            return list.size() == count ? list : std::vector<float>();
        };
        const auto whole = [&](const char* key, int other, int low, int high) { const auto it = data.find(key); return it != data.end() && it->is_number() ? int(std::clamp(it->get<double>(), double(low), double(high))) : other; };
        if (const auto t = numbers("turn", 9); !t.empty()) for (int i = 0; i < 3; i++) g.turn[i] = unit({ t[i * 3], t[i * 3 + 1], t[i * 3 + 2] });
        g.wanted = whole("triangles", kAdvised, kFewest, kMost);
        g.sides = whole("sides", 0, 0, 2);
        if (const auto r = numbers("parts", g.role.size()); !r.empty()) for (size_t i = 0; i < r.size(); i++) g.role[i] = std::clamp(int(r[i]), int(BODY), int(BULLET));
        if (const auto a = numbers("axles", 6); !a.empty()) { g.own_axles = true; g.axles = { a[0], a[1], a[2], a[3], a[4], a[5] }; }
    }

    std::string begin(const std::filesystem::path& cars) {
        g = {};
        g.cars = cars;
        g.car = json::object();
        g_yaw = 215.0f;
        g_pitch = 18.0f;
        g_zoom = 1.0f;
        return {};
    }

    // ---------- Drawing ----------

    void draw_car(uint32_t* pixels, int width, int height, int section, bool photo) {
        for (int y = 0; y < height; y++) {
            const float t = float(y) / float(height);
            std::fill_n(pixels + size_t(y) * width, width, Canvas::paint(photo ? Vec{ 70 + 60 * t, 78 + 60 * t, 92 + 60 * t } : Vec{ 24 + 16 * t, 28 + 18 * t, 33 + 20 * t }));
        }
        if (!g.open || g.ready.shape.faces.empty()) return;
        const Base& base = kMeasures[g.ready.info.base];
        const Shape& shape = g.ready.shape;
        const Placement placed = place(shape, base);
        const float length = base.high.z - base.low.z, ground = placed.wheel[0].y + base.radius[0];
        Canvas canvas{ pixels, width, height, std::vector<float>(size_t(width) * height) };
        const Vec low = shape.low * placed.scale + placed.body, high = shape.high * placed.scale + placed.body;
        const float reach = std::sqrt(dot(high - low, high - low)) * 0.5f;
        const float yaw = (photo ? 215.0f : g_yaw) * 3.14159265f / 180.0f, pitch = (photo ? 14.0f : g_pitch) * 3.14159265f / 180.0f;
        const Vec ahead{ std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch) }; // Where the camera looks
        canvas.axis[2] = ahead;
        canvas.axis[0] = unit(cross({ 0, 1, 0 }, ahead));
        canvas.axis[1] = cross(ahead, canvas.axis[0]);
        canvas.center = (low + high) * 0.5f;
        canvas.distance = reach * 4.0f / (photo ? 1.0f : g_zoom);
        canvas.focus = std::min(float(width) * 1.75f, float(height) * 2.7f);
        const Vec light = unit({ -0.45f, -1.0f, 0.35f });

        // The ground, with an arrow that says where the front is
        if (!photo) {
            const auto ink = [&](Vec a, Vec b, Vec color) {
                const int steps = 400;
                const uint32_t value = Canvas::paint(color);
                for (int i = 0; i <= steps; i++) {
                    Canvas::Seen s;
                    if (!canvas.project(a + (b - a) * (float(i) / steps), s)) continue;
                    const int x = int(s.x), y = int(s.y);
                    if (x < 0 || y < 0 || x >= width || y >= height) continue;
                    pixels[size_t(y) * width + x] = value;
                }
            };
            const float cell = length / 4.0f;
            for (int i = -4; i <= 4; i++) {
                ink({ i * cell, ground, -4 * cell }, { i * cell, ground, 4 * cell }, { 58, 66, 76 });
                ink({ -4 * cell, ground, i * cell }, { 4 * cell, ground, i * cell }, { 58, 66, 76 });
            }
            const float tip = std::max(high.z, base.high.z) + length * 0.42f;
            const Vec amber{ 255, 181, 71 };
            canvas.flat({ 0, ground, tip }, { -length * 0.09f, ground, tip - length * 0.16f }, { length * 0.09f, ground, tip - length * 0.16f }, amber, { 0, 1, 0 });
            canvas.flat({ -length * 0.03f, ground, tip - length * 0.16f }, { length * 0.03f, ground, tip - length * 0.16f }, { -length * 0.03f, ground, tip - length * 0.3f }, amber, { 0, 1, 0 });
            canvas.flat({ length * 0.03f, ground, tip - length * 0.16f }, { length * 0.03f, ground, tip - length * 0.3f }, { -length * 0.03f, ground, tip - length * 0.3f }, amber, { 0, 1, 0 });
        }

        // The body, with the colors that the console can have
        std::vector<Vec> colors(shape.tiles.size() * 16);
        for (size_t t = 0; t < shape.tiles.size(); t++) for (int i = 0; i < 16; i++) {
            const int c = shape.tiles[t].colors[i];
            colors[t * 16 + i] = Vec{ float(c >> 11), float(c >> 6 & 31), float(c >> 1 & 31) } * (255.0f / 31.0f);
        }
        const auto draw_faces = [&](const std::vector<Drawn>& faces, Vec at) { for (const Drawn& face : faces) {
            Vec p[3];
            float shade[3];
            for (int k = 0; k < 3; k++) {
                p[k] = face.c[k].p * placed.scale + at;
                shade[k] = 0.5f + 0.6f * std::max(0.0f, dot(unit(face.c[k].n), light));
            }
            const Tile& tile = shape.tiles[face.tile];
            const Vec* own = &colors[size_t(face.tile) * 16];
            const auto texel = [&](int x, int y) {
                x = std::clamp(x, 0, kTile - 1);
                y = std::clamp(y, 0, kTile - 1);
                const uint8_t pair = tile.pixels[(y * kTile + x) / 2];
                return own[(x & 1) ? pair & 15 : pair >> 4];
            };
            canvas.triangle(p, false, [&](float a, float b, float c) {
                const float u = face.c[0].u * a + face.c[1].u * b + face.c[2].u * c - 0.5f, v = face.c[0].v * a + face.c[1].v * b + face.c[2].v * c - 0.5f;
                const int x = int(std::floor(u)), y = int(std::floor(v));
                const float s = u - x, t = v - y;
                const Vec color = (texel(x, y) * (1 - s) + texel(x + 1, y) * s) * (1 - t) + (texel(x, y + 1) * (1 - s) + texel(x + 1, y + 1) * s) * t;
                return Canvas::paint(color * (shade[0] * a + shade[1] * b + shade[2] * c));
            });
        } };
        draw_faces(shape.faces, placed.body);
        draw_faces(shape.gun, placed.mount[MOUNTS - 1] - shape.gun_at * placed.scale);
        // The shot, in front of the weapon that makes it
        if (section == WEAPONS) draw_faces(shape.shot, placed.mount[MOUNTS - 1] + Vec{ 0, 0, (base.high.z - base.low.z) * 0.6f } - shape.shot_at * placed.scale);

        // The wheels of the base, with their real size
        for (int k = 0; k < 4; k++) {
            const float r = base.radius[k / 2], w = base.width[k / 2];
            const Vec tire = section == WHEELS ? Vec{ 255, 181, 71 } : Vec{ 52, 54, 58 }, rim{ 168, 172, 178 };
            const auto rim_at = [&](int i, float radius, float side) { const float a = i * 3.14159265f / 10.0f; return placed.wheel[k] + Vec{ side, std::sin(a) * radius, std::cos(a) * radius }; };
            for (int i = 0; i < 20; i++) {
                canvas.flat(rim_at(i, r, -w), rim_at(i + 1, r, -w), rim_at(i, r, w), tire, light);
                canvas.flat(rim_at(i + 1, r, -w), rim_at(i + 1, r, w), rim_at(i, r, w), tire, light);
                for (const float side : { -w, w }) {
                    canvas.flat(placed.wheel[k] + Vec{ side, 0, 0 }, rim_at(i, r * 0.55f, side), rim_at(i + 1, r * 0.55f, side), rim, light);
                    canvas.flat(rim_at(i, r * 0.55f, side), rim_at(i, r, side), rim_at(i + 1, r, side), tire, light);
                    canvas.flat(rim_at(i, r * 0.55f, side), rim_at(i + 1, r, side), rim_at(i + 1, r * 0.55f, side), tire, light);
                }
            }
        }
        // Where the weapons go. Their shape depends on what the player picks up.
        if (section == WEAPONS) for (int k = 0; k < MOUNTS; k++) {
            if (k == 6 && !shape.gun.empty()) continue;
            const Vec half = k == 6 ? Vec{ 11, 9, 24 } : Vec{ 6, 5, 16 };
            draw_box(canvas, placed.mount[k] - Vec{ 0, half.y, 0 }, half, k == 6 ? Vec{ 235, 70, 50 } : Vec{ 255, 181, 71 }, light);
        }
    }

    std::string percent(float value, bool sign = true) {
        char text[32];
        std::snprintf(text, sizeof(text), sign ? "%+.0f %%" : "%.0f %%", value * 100.0f + (value < 0 ? -0.001f : 0.001f));
        return std::abs(value) < 0.004f && sign ? "0 %" : text;
    }

    std::string thousands(int value) {
        std::string text = std::to_string(value);
        if (text.size() > 3) text.insert(text.size() - 3, spanish() ? "." : ",");
        return text;
    }

    // Wheels that the user can move start where they are now.
    void take_axles() {
        if (g.own_axles) return;
        if (!find_axles(g.axles)) {
            const Shape& shape = g.ready.shape;
            const Base& from = kMeasures[g.ready.info.base];
            const Placement placed = place(shape, from);
            const Vec body = placed.body - shape.move * (from.high.z - from.low.z), center = (shape.low + shape.high) * 0.5f * placed.scale + body;
            const float length = (shape.high.z - shape.low.z) * placed.scale;
            const auto at = [&](int k) { return (placed.wheel[k] - center) * (1.0f / length); };
            g.axles = { at(0).z, at(2).z, (at(1).x - at(0).x) / 2, (at(3).x - at(2).x) / 2, -at(0).y, -at(2).y };
        }
        g.own_axles = true;
    }

    // From the list of drivers, with "its base" before the first one and its own file, if there's one, at the end
    std::string next_driver(const char* key, const char* file, int amount) {
        const bool own = file != nullptr && g.extra.count(file) != 0;
        const int now = own ? kBaseCount : driver_of(key, -1), next = ((now + 1 + amount) % (kBaseCount + 1) + kBaseCount + 1) % (kBaseCount + 1) - 1;
        if (own) g.extra.erase(file);
        if (next < 0) g.car.erase(key); else g.car[key] = kBases[next];
        return {};
    }

    // The same in 2nd Offense, that has other drivers. Without its own choice, it comes from the one of the first game.
    constexpr const char* kSecondKeys[] = { "base", "special", "voice" };
    constexpr const char* kSecondNames[] = { "Sheila", "Torque", "Trio", "Houston", "Convoy", "Dave", "Dallas", "Nina", "Molo", "Clyde", "Obake", "Boogie", "Bob O.", "Garbage Man", "Chase", "Chassey", "Padre", "Dusty" };
    static_assert(std::size(kSecondNames) == kSecondCount);
    int second_driver(int owner) { // -1: the one that comes from the first game
        const auto all = g.car.find("second");
        if (all == g.car.end() || !all->is_object()) return -1;
        const auto it = all->find(kSecondKeys[owner]);
        const std::string name = it != all->end() && it->is_string() ? lower(it->get<std::string>()) : std::string();
        for (int i = 0; i < kSecondCount; i++) if (name == kSecondBases[i]) return i;
        return -1;
    }
    std::string second_name(int owner) {
        const std::string name = kSecondNames[g.ready.info.second[owner]];
        return second_driver(owner) < 0 ? label("Automático", "Automatic") + " (" + name + ")" : name;
    }
    void next_second(int owner, int amount) {
        int next = second_driver(owner);
        for (int left = std::abs(amount); left > 0;) {
            next += amount > 0 ? 1 : -1;
            if (next < -1) next = kSecondCount - 1;
            if (next >= kSecondCount) next = -1;
            if (owner != v8::mods::BASE || next < 0 || second_base(next)) left--;
        }
        if (!g.car["second"].is_object()) g.car["second"] = json::object();
        if (next < 0) g.car["second"].erase(kSecondKeys[owner]); else g.car["second"][kSecondKeys[owner]] = kSecondBases[next];
        if (g.car["second"].empty()) g.car.erase("second");
    }
}

namespace v8::editor {
    using Lock = std::lock_guard<std::mutex>;

    static std::atomic<bool> g_tracks{ false };

    void language(bool spanish) { speak(spanish); }
    void tracks(bool yes) { g_tracks = yes; }
    int sections() { return g_tracks ? track_editor::sections() : int(SECTIONS); }
    std::string create(const std::filesystem::path& folder) { return track_editor::create(folder); }
    void pan(float across, float down) { if (g_tracks) track_editor::pan(across, down); }
    bool paint(float x, float y, float shape, Section section, Moment moment) { return g_tracks && track_editor::paint(x, y, shape, section, moment); }

    std::string section_name(Section section) {
        if (g_tracks) return track_editor::section_name(section);
        switch (section) {
            case PLACE: return label("Colocar", "Place");
            case WHEELS: return label("Ruedas", "Wheels");
            case WEAPONS: return label("Armas", "Weapons");
            case PHYSICS: return label("Física", "Physics");
            case POLYGONS: return label("Polígonos", "Polygons");
            case PARTS: return label("Partes", "Parts");
            case DATA: return label("Datos", "Details");
            default: return label("Sonidos", "Sounds");
        }
    }

    std::vector<Entry> list(const std::filesystem::path& cars) {
        if (g_tracks) return track_editor::list(cars);
        std::vector<Entry> entries;
        std::error_code error;
        for (std::filesystem::directory_iterator it(cars, error), end; !error && it != end; it.increment(error)) {
            std::error_code other;
            const auto name = it->path().filename().u8string(); // char8_t in C++20
            Entry entry{ std::string(name.begin(), name.end()) };
            if (!it->is_directory(other) || !plain_name(entry.id)) continue;
            std::string text;
            if (read_whole(it->path() / "car.json", kMaxFile, text)) {
                const json car = json::parse(text, nullptr, false, true);
                if (car.is_object() && car.contains("name") && car["name"].is_string()) entry.name = car["name"].get<std::string>().substr(0, 24);
            }
            if (entry.name.empty()) entry.name = entry.id;
            entries.push_back(std::move(entry));
        }
        std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return lower(a.name) < lower(b.name); });
        return entries;
    }

    std::string open(const std::filesystem::path& cars, const std::string& id) {
        if (g_tracks) return track_editor::open(cars, id);
        const Lock lock(g_mutex);
        begin(cars);
        if (!plain_name(id)) return label("El nombre de la carpeta no es válido.", "The name of the folder isn't valid.");
        g.id = id;
        const std::filesystem::path folder = path_of(cars, id);
        Source source;
        source.folder = folder;
        const Reader find = [&](const std::string& name, std::string& data) { return source.read(name, data); };
        std::string problem, saved, model;
        try {
            take_options(find);
            const std::string name = text_of("model").empty() ? "model.obj" : text_of("model");
            find(name, model);
            Files files;
            json data;
            if (read_whole(folder / "original.zip", kMostSaved, saved) && open_zip(saved, files).empty() && files.count("editor.json") != 0) data = json::parse(files["editor.json"], nullptr, false, true);
            // Only if nobody has changed the model with another program since then
            const auto word = [&](const char* key) { return data.is_object() && data.contains(key) && data[key].is_string() ? data[key].get<std::string>() : std::string(); };
            const std::string first = word("file");
            if (files.count(first) != 0 && word("mark") == std::to_string(fingerprint(model))) {
                files.erase("editor.json");
                problem = load_model(first, files[first], finder(files));
                if (problem.empty()) take_editor(data);
            } else {
                problem = model.empty() ? "the model has no faces" : load_model(name, model, find);
                // Its images could have no .mtl that names them.
                const std::string common = text_of("texture");
                for (Material& m : g.model.materials) if (m.image.empty()) for (const std::string& other : { common, std::string(m.name.empty() ? "texture.png" : ""), std::string(m.name.empty() ? "texture.jpg" : "") }) {
                    if (other.empty() || !m.image.empty() || (g.images.count(other) == 0 && !find(other, g.images[other]))) continue;
                    m.image = other;
                    g.original[other] = g.images[other];
                }
                g.wanted = kMost;
            }
            if (problem.empty()) update(PIECES);
        } catch (const std::exception& e) {
            problem = e.what();
        }
        g.open = problem.empty();
        for (const auto& [name, content] : g.made) g.written.push_back(name);
        return explain(problem);
    }

    std::string import(const std::filesystem::path& cars, const std::string& name, const std::string& data, const Finder& find) {
        if (g_tracks) return track_editor::import(cars, name, data, find);
        const Lock lock(g_mutex);
        begin(cars);
        std::string problem;
        try {
            Files files;
            std::string first = name;
            if (data.compare(0, 4, "PK\3\4") == 0) {
                problem = open_zip(data, files);
                if (problem.empty() && (first = main_file(files)).empty()) problem = "the .zip has nothing that can be read";
            }
            const Reader other = files.empty() ? Reader(find) : finder(files);
            if (problem.empty()) problem = load_model(first, files.empty() ? data : files[first], other);
            if (problem.empty()) {
                bool ours = false;
                if (!files.empty()) { take_options(other); ours = files.count("car.json") != 0; }
                // A car is longer than it's wide.
                Vec low, high;
                if (!ours && measure(BODY, low, high) && high.x - low.x > (high.z - low.z) * 1.05f) rotate(1, 90);
                if (text_of("name").empty()) {
                    std::string title = plain_text(name.substr(0, name.rfind('.')));
                    std::replace(title.begin(), title.end(), '_', ' ');
                    g.car["name"] = title.empty() ? "Coche" : title;
                }
                update(PIECES);
            }
        } catch (const std::exception& e) {
            problem = e.what();
        }
        g.open = problem.empty();
        g.changed = g.open;
        return explain(problem);
    }

    std::string save() {
        if (g_tracks) return track_editor::save();
        const Lock lock(g_mutex);
        if (!g.open) return {};
        if (!g.problem.empty()) return explain(g.problem);
        size_t size = 0;
        for (const auto& [name, data] : g.made) size += data.size();
        if (size > kMaxPackage - 65536) return label("El coche ocupa demasiado para compartirlo. Usa sonidos más cortos.", "The car is too big to be shared. Use shorter sounds.");
        if (g.id.empty()) g.id = new_folder(g.cars, text_of("name"), "coche");
        const std::filesystem::path folder = path_of(g.cars, g.id);
        Files files = g.made, original = g.original;
        original["editor.json"] = editor_text();
        files["original.zip"] = make_zip(original);
        if (const std::string problem = write_files(folder, files); !problem.empty()) return problem;
        // Images that the car had before and doesn't use now
        std::error_code error;
        for (const std::string& name : g.written) if (files.count(name) == 0) std::filesystem::remove(path_of(folder, name), error);
        g.written.clear();
        for (const auto& [name, data] : g.made) g.written.push_back(name);
        g.changed = false;
        return {};
    }

    std::string remove(const std::filesystem::path& cars, const std::string& id) {
        if (g_tracks) return track_editor::remove(cars, id);
        const Lock lock(g_mutex);
        std::error_code error;
        if (plain_name(id)) std::filesystem::remove_all(path_of(cars, id), error);
        if (error) return label("No se pudo borrar.", "It couldn't be deleted.");
        g = {};
        return {};
    }

    void close() { track_editor::close(); const Lock lock(g_mutex); g = {}; }
    bool changed() { if (g_tracks) return track_editor::changed(); const Lock lock(g_mutex); return g.changed; }
    std::string title() { if (g_tracks) return track_editor::title(); const Lock lock(g_mutex); return text_of("name").empty() ? g.id : text_of("name"); }

    static std::string note_now() {
        if (!g.open) return {};
        if (!g.problem.empty()) return explain(g.problem);
        const int count = g.ready.info.triangles;
        std::string text = thousands(count) + label(" triángulos", " triangles");
        size_t size = 0;
        for (const auto& [name, data] : g.made) size += data.size();
        text += "  ·  " + thousands(int(size / 1024) + 1) + " KB";
        size_t lost = 0;
        for (size_t i = 0; i < g.skins.size() && i < g.model.materials.size(); i++) if (g.skins[i].image.empty() && !g.model.materials[i].image.empty()) {
            for (const Face& face : g.reduced) if (face.material == int(i)) { lost++; break; }
        }
        if (lost > 0) text += "  ·  " + std::to_string(lost) + label(lost == 1 ? " imagen que falta o no se puede leer" : " imágenes que faltan o no se pueden leer", lost == 1 ? " image missing or unreadable" : " images missing or unreadable");
        else if (count > kAdvised) text += label("  ·  Más de 4.000 puede quitar FPS", "  ·  Over 4,000 can cost FPS");
        return text;
    }
    std::string note() { if (g_tracks) return track_editor::note(); const Lock lock(g_mutex); return note_now(); }

    static std::vector<Row> rows_now(Section section) {
        std::vector<Row> list;
        const auto add = [&](int id, int can, std::string name, std::string value = {}, float at = 0.0f) { list.push_back({ id, section, can, std::move(name), std::move(value), at }); };
        if (!g.open) return list;
        const auto lent = [&](const char* key) { const int driver = driver_of(key, -1); return driver < 0 ? label(std::strcmp(key, "engine") == 0 ? "El de la base" : "La de la base", "From the base") + " (" + proper(base()) + ")" : proper(driver); };
        switch (section) {
            case PLACE:
                add(TURN, PRESS, label("Girar 90°", "Turn 90°"));
                add(TILT, PRESS, label("Tumbar 90°", "Tilt 90°"));
                add(YAW, STEP, label("Giro fino", "Fine turn"));
                add(PITCH, STEP, label("Subir o bajar el morro", "Nose up or down"));
                add(ROLL, STEP, label("Inclinar a un lado", "Lean to a side"));
                add(SIZE, STEP, label("Tamaño", "Size"), percent(float(std::clamp(number_of("scale", 1.0), 0.25, 3.0)), false));
                add(HEIGHT, STEP, label("Altura de la carrocería", "Height of the body"), percent(place_of("move", 1)));
                add(FORWARD, STEP, label("Adelante o atrás", "Forward or back"), percent(place_of("move", 2)));
                break;
            case WHEELS: {
                Axles found;
                const bool ones = g.own_axles || find_axles(found);
                add(WHEEL_MODE, PRESS, label("Lugar", "Place"), g.own_axles ? label("Puestas a mano", "Placed by hand") : ones ? label("Las del modelo", "From the model") : label("Las de la base", "From the base"));
                const Placement placed = place(g.ready.shape, kMeasures[g.ready.info.base]);
                const float length = kMeasures[g.ready.info.base].high.z - kMeasures[g.ready.info.base].low.z;
                add(FRONT_AXLE, STEP, label("Eje delantero", "Front axle"), percent(placed.wheel[0].z / length));
                add(BACK_AXLE, STEP, label("Eje trasero", "Back axle"), percent(placed.wheel[2].z / length));
                add(FRONT_WIDTH, STEP, label("Ancho delante", "Front width"), percent((placed.wheel[1].x - placed.wheel[0].x) / length, false));
                add(BACK_WIDTH, STEP, label("Ancho detrás", "Back width"), percent((placed.wheel[3].x - placed.wheel[2].x) / length, false));
                add(HEIGHT, STEP, label("Altura de la carrocería", "Height of the body"), percent(place_of("move", 1)));
                break;
            }
            case WEAPONS: {
                const bool own = g.extra.count("special.lua") != 0, has_gun = std::find(g.role.begin(), g.role.end(), int(GUN)) != g.role.end();
                add(SPECIAL, own && has_gun ? 0 : STEP, label("Arma especial", "Special weapon"), !own ? lent("special") : has_gun ? label("Es la del modelo", "The one of the model") : label("Con la forma de: ", "With the shape of: ") + proper(driver_of("special", base())));
                add(SECOND_SPECIAL, own && has_gun ? 0 : STEP, label("Arma especial en 2nd Offense", "Special weapon in 2nd Offense"), own && has_gun ? label("Es la del modelo", "The one of the model") : (own ? label("Con la forma de: ", "With the shape of: ") : std::string()) + second_name(mods::SPECIAL));
                add(SCRIPT, OPEN | (g.extra.count("special.lua") != 0 ? PRESS : 0), label("Programa propio (Lua)", "Its own program (Lua)"),
                    g.extra.count("special.lua") != 0 ? label("Puesto. Toca para quitarlo", "Added. Press to remove it") : label("Ninguno. Abre un special.lua", "None. Open a special.lua"));
                add(GUNS_HEIGHT, STEP, label("Armas · Altura", "Weapons · Height"), percent(place_of("weapons", 1)));
                add(GUNS_FORWARD, STEP, label("Armas · Adelante", "Weapons · Forward"), percent(place_of("weapons", 2)));
                add(SPECIAL_HEIGHT, STEP, label("Especial · Altura", "Special · Height"), percent(place_of("special_move", 1)));
                add(SPECIAL_FORWARD, STEP, label("Especial · Adelante", "Special · Forward"), percent(place_of("special_move", 2)));
                add(SPECIAL_SIDE, STEP, label("Especial · A un lado", "Special · Sideways"), percent(place_of("special_move", 0)));
                break;
            }
            case PHYSICS: {
                const char* const es[] = { "Velocidad punta", "Blindaje", "Aceleración", "Giro", "Peso en los choques", "Dureza de la suspensión", "Tracción" };
                const char* const en[] = { "Top speed", "Armor", "Acceleration", "Steering", "Weight in crashes", "Stiffness of the suspension", "Drive" };
                const char* const drives_es[] = { "", "Delantera", "Trasera", "A las cuatro ruedas" };
                const char* const drives_en[] = { "", "Front wheels", "Back wheels", "All the wheels" };
                const std::string same = label("como ", "like ") + proper(base());
                for (int k = 0; k < mods::TRAITS; k++) {
                    const int now = trait_now(k);
                    std::string value = k == mods::DRIVE ? label(drives_es[now], drives_en[now]) : std::to_string(now) + label(" de 20", " of 20");
                    if (k == mods::ACCELERATION && (trait(k) != 0 || trait(mods::DRIVE) != 0) && engine_of(g.ready.info, place(g.ready.shape, kMeasures[g.ready.info.base])).spins) value += label("  ·  Las ruedas patinan", "  ·  The wheels spin");
                    else if (trait(k) == 0) value += "  ·  " + same;
                    add(FIRST_TRAIT + k, STEP, label(es[k], en[k]), value);
                }
                if (g.car.contains("physics")) add(LIKE_BASE, PRESS, label("Dejarlo todo como ", "Leave it all like ") + proper(base()));
                break;
            }
            case POLYGONS: {
                add(TRIANGLES, SLIDE | STEP, label("Máximo", "At most"), thousands(g.wanted) + label(" triángulos", " triangles"), float(g.wanted - kFewest) / float(kMost - kFewest));
                const char* const es[] = { "Las del archivo", "Al revés", "Por los dos lados" };
                const char* const en[] = { "As in the file", "Inside out", "Both sides" };
                add(SIDES, STEP, label("Caras", "Faces"), label(es[g.sides], en[g.sides]));
                break;
            }
            case PARTS:
                for (int i : g.listed) {
                    const Part& part = g.model.parts[i];
                    std::string name = part.object.empty() ? part.material : part.material.empty() || part.material == part.object ? part.object : part.object + " · " + part.material;
                    for (char& c : name) if (uint8_t(c) < 0x20) c = ' ';
                    const int shown = g.role[i] >= GUN && g.extra.count("special.lua") == 0 ? BULLET + 1 : g.role[i];
                    const char* const es[] = { "Carrocería", "Rueda", "Quitada", "Arma especial", "Disparo", "Carrocería. Para ser un arma le falta el programa" };
                    const char* const en[] = { "Body", "Wheel", "Removed", "Special weapon", "Shot", "Body. To be a weapon it needs the program" };
                    add(FIRST_PART + i, PRESS, name.empty() ? label("Parte ", "Part ") + std::to_string(i + 1) : name, label(es[shown], en[shown]));
                }
                break;
            case DATA:
                add(NAME, TYPE, label("Nombre", "Name"), text_of("name"));
                add(DRIVER, TYPE, label("Piloto", "Driver"), text_of("driver").empty() ? label("El de la base", "From the base") + " (" + proper(base()) + ")" : text_of("driver"));
                add(PHOTO, PRESS | OPEN, label("Foto", "Photo"), g.extra.count("photo.png") != 0 ? label("Propia. Toca para quitarla", "Its own. Press to remove it") : label("La de la base. Toca para usar esta vista", "From the base. Press to use this view"));
                add(BASE, STEP, label("Coche base", "Base car"), proper(base()));
                add(SECOND_BASE, STEP, label("Coche base en 2nd Offense", "Base car in 2nd Offense"), second_name(mods::BASE));
                break;
            default: {
                const auto sound = [&](int id, const char* key, const char* file, const std::string& name, bool lend) {
                    const bool own = g.extra.count(file) != 0;
                    add(id, OPEN | (own ? HEAR : 0) | (lend ? STEP : own ? PRESS : 0), name, own ? label("Propio", "Its own") : lend ? lent(key) : label("El del arma", "From the weapon"));
                };
                sound(ENGINE_SOUND, "engine", "engine.wav", label("Motor", "Engine"), true);
                sound(VOICE_SOUND, "voice", "voice.wav", label("Voz", "Voice"), true);
                if (g.extra.count("voice.wav") == 0) add(SECOND_VOICE, STEP, label("Voz en 2nd Offense", "Voice in 2nd Offense"), second_name(mods::VOICE_OF));
                sound(SHOT_SOUND, "shot", "shot.wav", label("Disparo especial", "Special shot"), false);
                break;
            }
        }
        return list;
    }
    std::vector<Row> rows(Section section) { if (g_tracks) return track_editor::rows(section); const Lock lock(g_mutex); return rows_now(section); }

    std::string press(int row) {
        if (g_tracks) return track_editor::press(row);
        const Lock lock(g_mutex);
        if (!g.open) return {};
        if (row >= FIRST_PART && row - FIRST_PART < int(g.role.size())) {
            int& role = g.role[row - FIRST_PART];
            const int before = role;
            const int most = g.extra.count("special.lua") != 0 ? BULLET : HIDDEN;
            role = role < most ? role + 1 : BODY;
            if (std::find(g.role.begin(), g.role.end(), int(BODY)) == g.role.end()) {
                role = before;
                return label("El coche necesita al menos una parte de carrocería.", "The car needs at least one part of the body.");
            }
            return touch(PIECES);
        }
        switch (row) {
            case TURN: rotate(1, 90); break;
            case TILT: rotate(0, 90); break;
            case WHEEL_MODE:
                if (g.own_axles) g.own_axles = false; else take_axles();
                break;
            case PHOTO: {
                // Again, to go back to the one of the base
                if (g.extra.erase("photo.png") != 0) break;
                constexpr int width = 256, height = 192;
                std::vector<uint32_t> picture(size_t(width) * height * 4);
                draw_car(picture.data(), width * 2, height * 2, -1, true);
                std::vector<uint8_t> pixels;
                for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) for (int shift = 16; shift >= 0; shift -= 8) {
                    uint32_t sum = 0;
                    for (int k = 0; k < 4; k++) sum += picture[size_t(y * 2 + k / 2) * width * 2 + x * 2 + k % 2] >> shift & 255;
                    pixels.push_back(uint8_t(sum / 4));
                }
                g.extra["photo.png"] = png(pixels, width, height);
                break;
            }
            case SHOT_SOUND: g.extra.erase("shot.wav"); break;
            case SCRIPT: g.extra.erase("special.lua"); break;
            case LIKE_BASE: g.car.erase("physics"); break;
            default: return {};
        }
        return touch(PLACES);
    }

    std::string step(int row, int amount) {
        if (g_tracks) return track_editor::step(row, amount);
        const Lock lock(g_mutex);
        if (!g.open || amount == 0) return {};
        amount = std::clamp(amount, -20, 20);
        const auto move = [&](const char* key, int axis) { set_place(key, axis, place_of(key, axis) + 0.01f * amount); };
        const float push = 0.01f * amount;
        if (const int kind = row - FIRST_TRAIT; kind >= 0 && kind < mods::TRAITS) {
            set_trait(kind, kind == mods::DRIVE ? ((trait_now(kind) - 1 + amount) % 3 + 3) % 3 + 1 : trait_now(kind) + amount);
            return touch(PLACES);
        }
        if (row == FRONT_AXLE || row == BACK_AXLE || row == FRONT_WIDTH || row == BACK_WIDTH) take_axles();
        switch (row) {
            case YAW: rotate(1, 1.0f * amount); break;
            case PITCH: rotate(0, 1.0f * amount); break;
            case ROLL: rotate(2, 1.0f * amount); break;
            case SIZE: g.car["scale"] = std::round(std::clamp(number_of("scale", 1.0) + 0.02 * amount, 0.25, 3.0) * 100.0) / 100.0; break;
            case HEIGHT: move("move", 1); break;
            case FORWARD: move("move", 2); break;
            case FRONT_AXLE: g.axles.front = std::clamp(g.axles.front + push, 0.05f, 0.6f); break;
            case BACK_AXLE: g.axles.back = std::clamp(g.axles.back + push, -0.6f, -0.05f); break;
            case FRONT_WIDTH: g.axles.front_width = std::clamp(g.axles.front_width + push / 2, 0.02f, 0.5f); break;
            case BACK_WIDTH: g.axles.back_width = std::clamp(g.axles.back_width + push / 2, 0.02f, 0.5f); break;
            case GUNS_HEIGHT: move("weapons", 1); break;
            case GUNS_FORWARD: move("weapons", 2); break;
            case SPECIAL_HEIGHT: move("special_move", 1); break;
            case SPECIAL_FORWARD: move("special_move", 2); break;
            case SPECIAL_SIDE: move("special_move", 0); break;
            case TRIANGLES: g.wanted = std::clamp((g.wanted + 50) / 100 * 100 + 100 * amount, kFewest, kMost); return touch(FEWER);
            case SIDES: g.sides = ((g.sides + amount) % 3 + 3) % 3; return touch(PIECES);
            case BASE: g.car["base"] = kBases[((base() + amount) % kBaseCount + kBaseCount) % kBaseCount]; break;
            case SPECIAL: next_driver("special", nullptr, amount); break;
            case SECOND_BASE: next_second(mods::BASE, amount); break;
            case SECOND_SPECIAL: next_second(mods::SPECIAL, amount); break;
            case SECOND_VOICE: next_second(mods::VOICE_OF, amount); break;
            case ENGINE_SOUND: next_driver("engine", "engine.wav", amount); break;
            case VOICE_SOUND: next_driver("voice", "voice.wav", amount); break;
            default: return {};
        }
        return touch(PLACES);
    }

    std::string slide(int row, float at) {
        if (g_tracks) return track_editor::slide(row, at);
        const Lock lock(g_mutex);
        if (!g.open || row != TRIANGLES || !std::isfinite(at)) return {};
        const int wanted = std::clamp(int(std::lround((kFewest + std::clamp(at, 0.0f, 1.0f) * float(kMost - kFewest)) / 100.0f)) * 100, kFewest, kMost);
        if (wanted == g.wanted) return {};
        g.wanted = wanted;
        return touch(FEWER);
    }

    std::string type(int row, const std::string& text) {
        if (g_tracks) return track_editor::type(row, text);
        const Lock lock(g_mutex);
        if (!g.open || (row != NAME && row != DRIVER)) return {};
        const std::string plain = plain_text(text);
        const char* const key = row == NAME ? "name" : "driver";
        if (!plain.empty()) g.car[key] = plain;
        else if (row == DRIVER) g.car.erase(key);
        return touch(PLACES);
    }

    std::string file(int row, const std::string& name, const std::string& data, const Finder& find) {
        if (g_tracks) return track_editor::file(row, name, data, find);
        const Lock lock(g_mutex);
        if (!g.open) return {};
        if (row == PHOTO) {
            Image image;
            if (!read_image(data, image)) return label("No se puede leer la imagen. Vale PNG, JPG, TGA o BMP, de hasta 4096 píxeles.", "The image can't be read. PNG, JPG, TGA or BMP, up to 4096 pixels.");
            const float part = std::max(1.0f, float(std::max(image.width, image.height)) / 256.0f);
            const int width = std::max(1, int(image.width / part)), height = std::max(1, int(image.height / part));
            g.extra["photo.png"] = png(smaller(image, width, height), width, height);
            return touch(PLACES);
        }
        if (row == SCRIPT) {
            // The explanation of the script says the line, so it stays as it is.
            if (data.find('\0') != std::string::npos) return label("No es un archivo de texto.", "It isn't a text file.");
            if (const std::string problem = script::check(data); !problem.empty()) return problem;
            g.extra["special.lua"] = data;
            return touch(PLACES);
        }
        const int kind = row == ENGINE_SOUND ? mods::ENGINE : row == VOICE_SOUND ? mods::VOICE : row == SHOT_SOUND ? mods::SHOT : -1;
        if (kind < 0) return {};
        std::string sound = data;
        if (const std::string problem = shorten_sound(sound, kind); !problem.empty()) return explain(problem);
        const char* const keys[] = { "engine", "voice", "shot" };
        g.car.erase(keys[kind]);
        g.extra[std::string(keys[kind]) + ".wav"] = std::move(sound);
        return touch(PLACES);
    }

    bool sound(int row, std::vector<int16_t>& samples, int& rate) {
        if (g_tracks) return false;
        const Lock lock(g_mutex);
        const int kind = row == ENGINE_SOUND ? mods::ENGINE : row == VOICE_SOUND ? mods::VOICE : row == SHOT_SOUND ? mods::SHOT : -1;
        if (!g.open || kind < 0 || g.ready.sounds[kind].samples.empty()) return false;
        samples = g.ready.sounds[kind].samples;
        rate = g.ready.sounds[kind].rate;
        return true;
    }

    void draw(uint32_t* pixels, int width, int height, Section section) {
        if (g_tracks) return track_editor::draw(pixels, width, height, section);
        const Lock lock(g_mutex);
        if (width > 0 && height > 0) draw_car(pixels, width, height, section, false);
    }

    void turn(float across, float down) {
        if (g_tracks) return track_editor::turn(across, down);
        const Lock lock(g_mutex);
        g_yaw = std::fmod(g_yaw + across * 220.0f, 360.0f);
        g_pitch = std::clamp(g_pitch + down * 160.0f, -80.0f, 85.0f);
    }
    void zoom(float times) { if (g_tracks) return track_editor::zoom(times); const Lock lock(g_mutex); g_zoom = std::clamp(g_zoom * times, 0.4f, 6.0f); }

    std::string describe(Section section) {
        std::vector<Row> list = rows(section);
        std::string text = title() + "\t" + note() + "\t" + (changed() ? "1" : "0") + "\n";
        for (Row& row : list) {
            for (std::string* part : { &row.name, &row.value }) std::replace_if(part->begin(), part->end(), [](char c) { return c == '\t' || c == '\n'; }, ' ');
            text += std::to_string(row.id) + "\t" + std::to_string(row.can) + "\t" + std::to_string(row.at) + "\t" + row.name + "\t" + row.value + "\n";
        }
        return text;
    }
}
